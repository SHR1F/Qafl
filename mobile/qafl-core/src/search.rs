/*
 *  Copyright (C) 2026 Qafl contributors
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 2 or (at your option)
 *  version 3 of the License.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

//! Vault search with the desktop's matching rules (MOBILE.md §5.2).
//!
//! - Searched: titles, usernames, URLs (host and full URL), tags and
//!   notes. Never a password, a protected field, or a standard field
//!   the vault's memory protection marks as protected.
//! - Case- and accent-insensitive: Unicode NFD, lower case, combining
//!   marks removed.
//! - Arabic normalised as on the desktop: alef forms (أ إ آ ٱ) match ا,
//!   taa marbuta ة matches ه, alef maksura ى matches ي, and tashkeel and
//!   tatweel are ignored. Arabic-Indic digits also match ASCII digits.
//! - The query is split on spaces; every word must match. A word can be
//!   limited to one field with `title:`, `user:`/`username:`, `url:` or
//!   `tag:`/`tags:`, as in desktop Quick Access.
//!
//! The index is built once at unlock and holds only display text, so a
//! search never touches a secret.

use unicode_normalization::char::is_combining_mark;
use unicode_normalization::UnicodeNormalization;
use uuid::Uuid;

use crate::domain::url_host;
use crate::model::{Entry, Group, Vault};
use crate::time::KdbxTime;

/// Normalise text for matching: NFD, lower case, combining marks
/// dropped, and the Arabic folds listed in the module documentation.
pub fn normalize(text: &str) -> String {
    let mut out = String::with_capacity(text.len());
    for c in text.chars() {
        if c.is_ascii() {
            out.push(c.to_ascii_lowercase());
            continue;
        }
        for d in std::iter::once(c).nfd() {
            if is_combining_mark(d) {
                continue; // Accents, tashkeel, and the hamza/madda of alef forms.
            }
            match d {
                '\u{0629}' => out.push('\u{0647}'), // taa marbuta -> haa
                '\u{0649}' => out.push('\u{064A}'), // alef maksura -> yaa
                '\u{0671}' => out.push('\u{0627}'), // alef wasla -> alef
                '\u{0640}' => {}                    // tatweel is decorative
                '\u{0660}'..='\u{0669}' => {
                    out.push(char::from(b'0' + (d as u32 - 0x0660) as u8));
                }
                '\u{06F0}'..='\u{06F9}' => {
                    out.push(char::from(b'0' + (d as u32 - 0x06F0) as u8));
                }
                'ß' => out.push_str("ss"),
                other => out.extend(other.to_lowercase()),
            }
        }
    }
    out
}

/// Which field a query word is limited to.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
enum Field {
    Any,
    Title,
    Username,
    Url,
    Tag,
}

#[derive(Debug)]
struct Term {
    field: Field,
    text: String,
}

fn parse_query(query: &str) -> Vec<Term> {
    let mut terms = Vec::new();
    for word in query.split_whitespace() {
        let lower = word.to_lowercase();
        let mut field = Field::Any;
        let mut rest = word;
        for (prefix, f) in [
            ("title:", Field::Title),
            ("username:", Field::Username),
            ("user:", Field::Username),
            ("url:", Field::Url),
            ("tags:", Field::Tag),
            ("tag:", Field::Tag),
        ] {
            if lower.starts_with(prefix) {
                field = f;
                rest = &word[prefix.len()..];
                break;
            }
        }
        let text: String = normalize(rest).replace('*', "");
        if !text.is_empty() {
            terms.push(Term { field, text });
        }
    }
    terms
}

/// Display data of one entry, normalised for matching.
#[derive(Clone, Debug)]
struct Item {
    uuid: Uuid,
    title: String,
    username: String,
    host: String,
    url: String,
    tags: Vec<String>,
    notes: String,
    modified: KdbxTime,
    title_sort: String,
}

/// A search index over a vault's entries (history and the recycle bin
/// excluded), built at unlock.
#[derive(Clone, Debug, Default)]
pub struct SearchIndex {
    items: Vec<Item>,
}

/// Public value of a standard field: empty when the field or the
/// vault's memory protection marks it protected.
fn public_field<'a>(entry: &'a Entry, key: &str, vault_protected: bool) -> &'a str {
    if vault_protected {
        return "";
    }
    match entry.fields.iter().find(|f| f.key == key) {
        Some(field) if !field.protected => field.value.as_str(),
        _ => "",
    }
}

/// Split an entry's tags the way KeePassXC does (`,` `;` `:`).
pub fn split_tags(tags: &str) -> impl Iterator<Item = &str> {
    tags.split([',', ';', ':'])
        .map(str::trim)
        .filter(|tag| !tag.is_empty())
}

impl SearchIndex {
    /// Index every entry of `vault` outside the recycle bin.
    pub fn build(vault: &Vault) -> Self {
        let recycle_bin = vault
            .metadata
            .recycle_bin_enabled
            .then_some(vault.metadata.recycle_bin_uuid)
            .filter(|uuid| !uuid.is_nil());
        let protection = &vault.metadata.memory_protection;
        let mut items = Vec::with_capacity(vault.root_group.entry_count());
        fn walk(
            group: &Group,
            recycle_bin: Option<Uuid>,
            protection: &crate::model::MemoryProtection,
            items: &mut Vec<Item>,
        ) {
            if Some(group.uuid) == recycle_bin {
                return;
            }
            for entry in &group.entries {
                let title = public_field(entry, "Title", protection.protect_title);
                let url = public_field(entry, "URL", protection.protect_url);
                items.push(Item {
                    uuid: entry.uuid,
                    title: normalize(title),
                    username: normalize(public_field(
                        entry,
                        "UserName",
                        protection.protect_user_name,
                    )),
                    host: normalize(&url_host(url).unwrap_or_default()),
                    url: normalize(url),
                    tags: split_tags(&entry.tags).map(normalize).collect(),
                    notes: normalize(public_field(entry, "Notes", protection.protect_notes)),
                    modified: entry.times.last_modification_time,
                    title_sort: title.to_lowercase(),
                });
            }
            for child in &group.children {
                walk(child, recycle_bin, protection, items);
            }
        }
        walk(&vault.root_group, recycle_bin, protection, &mut items);
        Self { items }
    }

    /// Number of indexed entries.
    pub fn len(&self) -> usize {
        self.items.len()
    }

    /// Whether the index holds no entries.
    pub fn is_empty(&self) -> bool {
        self.items.is_empty()
    }

    /// Entries matching `query`, best first, at most `limit`. An empty
    /// query matches nothing (the Vault tab shows its sections then).
    pub fn search(&self, query: &str, limit: usize) -> Vec<Uuid> {
        let terms = parse_query(query);
        if terms.is_empty() || limit == 0 {
            return Vec::new();
        }
        let mut scored: Vec<(u32, &Item)> = self
            .items
            .iter()
            .filter_map(|item| {
                let mut total = 0u32;
                for term in &terms {
                    total += score(item, term)?;
                }
                Some((total, item))
            })
            .collect();
        scored.sort_by(|(sa, a), (sb, b)| {
            sb.cmp(sa)
                .then_with(|| b.modified.cmp(&a.modified))
                .then_with(|| a.title_sort.cmp(&b.title_sort))
                .then_with(|| a.uuid.cmp(&b.uuid))
        });
        scored
            .into_iter()
            .take(limit)
            .map(|(_, item)| item.uuid)
            .collect()
    }
}

/// How well `text` matches `needle`: a prefix beats the start of a
/// word, which beats a match inside a word.
fn text_score(text: &str, needle: &str, prefix: u32, word: u32, inside: u32) -> Option<u32> {
    if text.starts_with(needle) {
        return Some(prefix);
    }
    let mut best = None;
    for (index, _) in text.match_indices(needle) {
        let before = text[..index].chars().next_back();
        if before.is_some_and(|c| !c.is_alphanumeric()) {
            return Some(word);
        }
        best = Some(inside);
    }
    best
}

fn score(item: &Item, term: &Term) -> Option<u32> {
    let needle = term.text.as_str();
    let title = || text_score(&item.title, needle, 100, 80, 60);
    let username = || text_score(&item.username, needle, 50, 45, 40);
    let url = || {
        text_score(&item.host, needle, 45, 40, 35)
            .or_else(|| text_score(&item.url, needle, 30, 30, 30))
    };
    let tag = || {
        item.tags
            .iter()
            .filter_map(|tag| text_score(tag, needle, 28, 26, 25))
            .max()
    };
    let notes = || text_score(&item.notes, needle, 10, 10, 10);
    match term.field {
        Field::Title => title(),
        Field::Username => username(),
        Field::Url => url(),
        Field::Tag => tag(),
        Field::Any => [title(), username(), url(), tag(), notes()]
            .into_iter()
            .flatten()
            .max(),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn folds_case_accents_and_arabic() {
        assert_eq!(normalize("Café ÉCOLE"), "cafe ecole");
        assert_eq!(normalize("أحمد"), normalize("احمد"));
        assert_eq!(normalize("إسلام"), normalize("اسلام"));
        assert_eq!(normalize("آمنة"), normalize("امنه"));
        assert_eq!(normalize("ٱلبنك"), normalize("البنك"));
        assert_eq!(normalize("مَكْتَبَةٌ"), normalize("مكتبه"));
        assert_eq!(normalize("مصطفى"), normalize("مصطفي"));
        assert_eq!(normalize("بنـــك"), normalize("بنك"));
        assert_eq!(normalize("٠١٢٣٤٥٦٧٨٩ ۴"), "0123456789 4");
        assert_eq!(normalize("Straße"), "strasse");
    }

    #[test]
    fn parses_field_prefixes() {
        let terms = parse_query("Title:Bank user:sara  url:example tag:Work notes");
        let fields: Vec<Field> = terms.iter().map(|t| t.field).collect();
        assert_eq!(
            fields,
            vec![
                Field::Title,
                Field::Username,
                Field::Url,
                Field::Tag,
                Field::Any
            ]
        );
        assert_eq!(terms[0].text, "bank");
    }
}
