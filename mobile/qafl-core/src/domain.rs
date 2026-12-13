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

//! The domain and app index for autofill (MOBILE.md §6.3, §6.4).
//!
//! Built once at unlock from every entry's URL field and its
//! `KP2A_URL*` additional URL fields:
//!
//! - web addresses by exact host, and by registrable domain (eTLD+1)
//!   from the public suffix list bundled at build time (`psl` crate, no
//!   network);
//! - Android apps by package, from `androidapp://<package>` links, the
//!   convention KeePassXC, KeePassDX and Keepass2Android share.
//!
//! A lookup returns exact-host matches first, then same-domain matches.
//! An app is matched only through an explicit link; this index never
//! guesses an app from its name.

use std::collections::HashMap;

use uuid::Uuid;

use crate::model::{Entry, Group, Vault};

/// Prefix of KeePassXC's additional URL fields (`KP2A_URL`,
/// `KP2A_URL_1`, ...).
pub const ADDITIONAL_URL_PREFIX: &str = "KP2A_URL";
/// Scheme of an Android app link.
pub const ANDROID_APP_SCHEME: &str = "androidapp://";

/// The lower-case host of a URL, the way the desktop reads it: a URL
/// without a scheme is read as `//host/...`. IDN hosts come back in
/// their ASCII (punycode) form, and a trailing dot is removed. `None`
/// for an empty URL, an app link, or something with no host.
pub fn url_host(url: &str) -> Option<String> {
    let url = url.trim();
    if url.is_empty() || android_package(url).is_some() {
        return None;
    }
    let with_scheme = if url.contains("://") {
        url.to_owned()
    } else if let Some(rest) = url.strip_prefix("//") {
        format!("https://{rest}")
    } else {
        format!("https://{url}")
    };
    let parsed = url::Url::parse(&with_scheme).ok()?;
    let host = parsed
        .host_str()?
        .trim_end_matches('.')
        .to_ascii_lowercase();
    let host = host
        .trim_start_matches('[')
        .trim_end_matches(']')
        .to_owned();
    (!host.is_empty()).then_some(host)
}

/// The registrable domain (eTLD+1) of a host, or `None` for an IP
/// address, a bare public suffix, or a single-label host.
pub fn registrable_domain(host: &str) -> Option<String> {
    let host = host.trim_end_matches('.').to_ascii_lowercase();
    if host.parse::<std::net::IpAddr>().is_ok() || !host.contains('.') {
        return None;
    }
    let domain = psl::domain_str(&host)?;
    Some(domain.to_owned())
}

/// The package of an `androidapp://<package>` link, lower case.
pub fn android_package(url: &str) -> Option<String> {
    let url = url.trim();
    let head = url.get(..ANDROID_APP_SCHEME.len())?;
    if !head.eq_ignore_ascii_case(ANDROID_APP_SCHEME) {
        return None;
    }
    let package = url[ANDROID_APP_SCHEME.len()..]
        .trim_end_matches('/')
        .to_ascii_lowercase();
    let valid = !package.is_empty()
        && package.contains('.')
        && package.split('.').all(|part| {
            !part.is_empty() && part.chars().all(|c| c.is_ascii_alphanumeric() || c == '_')
        });
    valid.then_some(package)
}

/// Every URL of an entry: the URL field, then the additional URLs.
pub fn entry_urls(entry: &Entry) -> impl Iterator<Item = &str> {
    entry
        .fields
        .iter()
        .filter(|f| f.key == "URL" || f.key.starts_with(ADDITIONAL_URL_PREFIX))
        .map(|f| f.value.as_str())
        .filter(|value| !value.trim().is_empty())
}

/// What a lookup found, best matches first.
#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct Matches {
    /// Entries saved for exactly this host (or this app).
    pub exact: Vec<Uuid>,
    /// Entries saved for another host of the same registrable domain.
    pub same_domain: Vec<Uuid>,
}

impl Matches {
    /// Whether nothing matched.
    pub fn is_empty(&self) -> bool {
        self.exact.is_empty() && self.same_domain.is_empty()
    }

    /// All matches, exact first, without duplicates.
    pub fn all(&self) -> Vec<Uuid> {
        let mut all = self.exact.clone();
        for uuid in &self.same_domain {
            if !all.contains(uuid) {
                all.push(*uuid);
            }
        }
        all
    }
}

/// Host, domain and app index over a vault's entries (history and the
/// recycle bin excluded).
#[derive(Clone, Debug, Default)]
pub struct DomainIndex {
    by_host: HashMap<String, Vec<Uuid>>,
    by_domain: HashMap<String, Vec<Uuid>>,
    by_package: HashMap<String, Vec<Uuid>>,
}

fn push_unique(map: &mut HashMap<String, Vec<Uuid>>, key: String, uuid: Uuid) {
    let list = map.entry(key).or_default();
    if !list.contains(&uuid) {
        list.push(uuid);
    }
}

impl DomainIndex {
    /// Build the index for `vault`.
    pub fn build(vault: &Vault) -> Self {
        let recycle_bin = vault
            .metadata
            .recycle_bin_enabled
            .then_some(vault.metadata.recycle_bin_uuid)
            .filter(|uuid| !uuid.is_nil());
        let mut index = Self::default();
        fn walk(group: &Group, recycle_bin: Option<Uuid>, index: &mut DomainIndex) {
            if Some(group.uuid) == recycle_bin {
                return;
            }
            for entry in &group.entries {
                index.add(entry);
            }
            for child in &group.children {
                walk(child, recycle_bin, index);
            }
        }
        walk(&vault.root_group, recycle_bin, &mut index);
        index
    }

    fn add(&mut self, entry: &Entry) {
        for url in entry_urls(entry) {
            if let Some(package) = android_package(url) {
                push_unique(&mut self.by_package, package, entry.uuid);
            } else if let Some(host) = url_host(url) {
                if let Some(domain) = registrable_domain(&host) {
                    push_unique(&mut self.by_domain, domain, entry.uuid);
                }
                push_unique(&mut self.by_host, host, entry.uuid);
            }
        }
    }

    /// Entries for a web page on `host` (as a browser reports it).
    pub fn lookup_web(&self, host: &str) -> Matches {
        let host = host.trim_end_matches('.').to_ascii_lowercase();
        let exact = self.by_host.get(&host).cloned().unwrap_or_default();
        let same_domain = registrable_domain(&host)
            .and_then(|domain| self.by_domain.get(&domain))
            .map(|list| {
                list.iter()
                    .filter(|uuid| !exact.contains(uuid))
                    .copied()
                    .collect()
            })
            .unwrap_or_default();
        Matches { exact, same_domain }
    }

    /// Entries linked to the Android app `package`.
    pub fn lookup_app(&self, package: &str) -> Matches {
        Matches {
            exact: self
                .by_package
                .get(&package.to_ascii_lowercase())
                .cloned()
                .unwrap_or_default(),
            same_domain: Vec::new(),
        }
    }

    /// Number of distinct hosts, domains and app packages indexed.
    pub fn counts(&self) -> (usize, usize, usize) {
        (
            self.by_host.len(),
            self.by_domain.len(),
            self.by_package.len(),
        )
    }
}

/// Link an app to an entry: adds `androidapp://<package>` as the next
/// free `KP2A_URL` field, unless the entry already has that link.
/// Returns whether the entry changed.
pub fn link_app(entry: &mut Entry, package: &str) -> bool {
    let package = package.trim().to_ascii_lowercase();
    if android_package(&format!("{ANDROID_APP_SCHEME}{package}")).is_none() {
        return false;
    }
    if entry_urls(entry).any(|url| android_package(url).as_deref() == Some(package.as_str())) {
        return false;
    }
    let mut key = ADDITIONAL_URL_PREFIX.to_owned();
    let mut n = 1;
    while entry.fields.iter().any(|f| f.key == key) {
        key = format!("{ADDITIONAL_URL_PREFIX}_{n}");
        n += 1;
    }
    entry.set_field(&key, format!("{ANDROID_APP_SCHEME}{package}"));
    true
}

/// Link a web site to an entry (the user filled it there and asked Qafl to
/// remember): adds `https://<host>` as the next free `KP2A_URL` field,
/// unless the entry's addresses already cover that exact host. Returns
/// whether the entry changed.
pub fn link_web(entry: &mut Entry, host: &str) -> bool {
    let host = host.trim().trim_end_matches('.').to_ascii_lowercase();
    if host.is_empty()
        || host.contains(['/', ' ', ':', '@', '?', '#'])
        || url_host(&format!("https://{host}")).as_deref() != Some(host.as_str())
    {
        return false;
    }
    if entry_urls(entry).any(|url| url_host(url).as_deref() == Some(host.as_str())) {
        return false;
    }
    let mut key = ADDITIONAL_URL_PREFIX.to_owned();
    let mut n = 1;
    while entry.fields.iter().any(|f| f.key == key) {
        key = format!("{ADDITIONAL_URL_PREFIX}_{n}");
        n += 1;
    }
    entry.set_field(&key, format!("https://{host}"));
    true
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn link_web_adds_the_host_once() {
        let mut entry = Entry::new();
        entry.set_url("https://lumen.example/login");
        assert!(!link_web(&mut entry, "lumen.example"));
        assert!(link_web(&mut entry, "Accounts.Lumen.example"));
        assert_eq!(
            entry.field_value("KP2A_URL"),
            Some("https://accounts.lumen.example")
        );
        assert!(!link_web(&mut entry, "accounts.lumen.example"));
        assert!(link_web(&mut entry, "other.example"));
        assert_eq!(
            entry.field_value("KP2A_URL_1"),
            Some("https://other.example")
        );
        assert!(!link_web(&mut entry, "bad host/path"));
        assert!(!link_web(&mut entry, ""));
    }

    #[test]
    fn hosts_like_the_desktop() {
        assert_eq!(
            url_host("https://Login.Example.COM/a?b"),
            Some("login.example.com".into())
        );
        assert_eq!(url_host("example.com/path"), Some("example.com".into()));
        assert_eq!(
            url_host("//mail.example.org"),
            Some("mail.example.org".into())
        );
        assert_eq!(
            url_host("http://192.168.1.1:8080"),
            Some("192.168.1.1".into())
        );
        assert_eq!(
            url_host("https://bücher.example/"),
            Some("xn--bcher-kva.example".into())
        );
        assert_eq!(url_host("androidapp://com.example.app"), None);
        assert_eq!(url_host(""), None);
    }

    #[test]
    fn registrable_domains_from_the_bundled_list() {
        assert_eq!(
            registrable_domain("login.example.com"),
            Some("example.com".into())
        );
        assert_eq!(
            registrable_domain("a.b.example.co.uk"),
            Some("example.co.uk".into())
        );
        assert_eq!(
            registrable_domain("user.github.io"),
            Some("user.github.io".into())
        );
        assert_eq!(registrable_domain("co.uk"), None);
        assert_eq!(registrable_domain("192.168.1.1"), None);
        assert_eq!(registrable_domain("localhost"), None);
    }

    #[test]
    fn android_links() {
        assert_eq!(
            android_package("androidapp://com.lumen.bank"),
            Some("com.lumen.bank".into())
        );
        assert_eq!(
            android_package("AndroidApp://Com.Lumen.Bank/"),
            Some("com.lumen.bank".into())
        );
        assert_eq!(android_package("androidapp://bank"), None);
        assert_eq!(android_package("androidapp://com.evil/../x"), None);
        assert_eq!(android_package("https://com.lumen.bank"), None);
    }
}
