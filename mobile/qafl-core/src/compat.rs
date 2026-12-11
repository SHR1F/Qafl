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

//! A canonical, secret-free description of a vault's content, used to
//! compare two vaults *by content* (for example this crate's merge
//! result with `keepassxc-cli merge`), not by bytes.
//!
//! Every field value, attachment and icon appears only as a short
//! SHA-256 prefix, so the text is safe to print in CI logs. Values
//! that KeePassXC itself rewrites on every load or save are left out:
//! last access times, the `_LAST_MODIFIED` custom data stamp and
//! per-item custom data times, the generator name, and header data.

use std::fmt::Write as _;

use sha2::{Digest, Sha256};

use crate::merge::CUSTOM_DATA_LAST_MODIFIED;
use crate::model::{CustomData, Entry, Group, TimeInfo, Vault};

/// The canonical content description of `vault`, one item per line.
pub fn canonical_dump(vault: &Vault) -> String {
    let mut out = String::new();
    let meta = &vault.metadata;
    let _ = writeln!(out, "meta name={}", digest(meta.name.as_bytes()));
    let _ = writeln!(
        out,
        "meta history max_items={} max_size={}",
        meta.history_max_items, meta.history_max_size
    );
    for icon in &meta.custom_icons {
        let _ = writeln!(out, "meta icon {} data={}", icon.uuid, digest(&icon.data));
    }
    write_custom_data(&mut out, "meta", &meta.custom_data);
    let mut deleted: Vec<String> = vault
        .deleted_objects
        .iter()
        .map(|d| format!("deleted {} at={}", d.uuid, d.deletion_time))
        .collect();
    deleted.sort();
    for line in deleted {
        let _ = writeln!(out, "{line}");
    }
    write_group(&mut out, &vault.root_group, 0, vault);
    out
}

/// Tags as a set: KeePassXC rewrites the separators (`;` to `,`) and
/// drops empty tags when it saves, which is not a content change.
fn tags_digest(tags: &str) -> String {
    let mut list: Vec<&str> = tags
        .split([',', ';', ':'])
        .map(str::trim)
        .filter(|tag| !tag.is_empty())
        .collect();
    list.sort_unstable();
    list.dedup();
    digest(list.join(",").as_bytes())
}

fn digest(bytes: &[u8]) -> String {
    let hash = Sha256::digest(bytes);
    hex::encode(&hash[..6])
}

fn write_custom_data(out: &mut String, owner: &str, data: &CustomData) {
    let mut items: Vec<(&str, &str)> = data
        .items
        .iter()
        .filter(|item| item.key != CUSTOM_DATA_LAST_MODIFIED)
        .map(|item| (item.key.as_str(), item.value.as_str()))
        .collect();
    items.sort_unstable();
    for (key, value) in items {
        let _ = writeln!(
            out,
            "{owner} custom {}={}",
            digest(key.as_bytes()),
            digest(value.as_bytes())
        );
    }
}

fn times(times: &TimeInfo) -> String {
    format!(
        "created={} modified={} expires={} expiry={} usage={} moved={}",
        times.creation_time,
        times.last_modification_time,
        times.expires,
        times.expiry_time,
        times.usage_count,
        times.location_changed
    )
}

fn write_group(out: &mut String, group: &Group, depth: usize, vault: &Vault) {
    let pad = "  ".repeat(depth);
    let _ = writeln!(
        out,
        "{pad}group {} name={} notes={} tags={} icon={} custom_icon={:?} {} previous={:?}",
        group.uuid,
        digest(group.name.as_bytes()),
        digest(group.notes.as_bytes()),
        tags_digest(&group.tags),
        group.icon_number,
        group.custom_icon_uuid,
        times(&group.times),
        group.previous_parent_group,
    );
    write_custom_data(out, &format!("{pad}  group"), &group.custom_data);
    for entry in &group.entries {
        write_entry(out, entry, depth + 1, vault, "entry");
    }
    for child in &group.children {
        write_group(out, child, depth + 1, vault);
    }
}

fn write_entry(out: &mut String, entry: &Entry, depth: usize, vault: &Vault, kind: &str) {
    let pad = "  ".repeat(depth);
    let _ = writeln!(
        out,
        "{pad}{kind} {} icon={} custom_icon={:?} tags={} override={} colors={}/{} {} exclude={} previous={:?}",
        entry.uuid,
        entry.icon_number,
        entry.custom_icon_uuid,
        tags_digest(&entry.tags),
        digest(entry.override_url.as_bytes()),
        digest(entry.foreground_color.as_bytes()),
        digest(entry.background_color.as_bytes()),
        times(&entry.times),
        entry.exclude_from_reports,
        entry.previous_parent_group,
    );
    let protection = &vault.metadata.memory_protection;
    let mut fields: Vec<String> = entry
        .fields
        .iter()
        .map(|field| {
            let implied = match field.key.as_str() {
                "Title" => protection.protect_title,
                "UserName" => protection.protect_user_name,
                "Password" => protection.protect_password,
                "URL" => protection.protect_url,
                "Notes" => protection.protect_notes,
                _ => false,
            };
            format!(
                "{pad}  field {}={} protected={}",
                digest(field.key.as_bytes()),
                digest(field.value.as_bytes()),
                field.protected || implied
            )
        })
        .collect();
    fields.sort();
    for line in fields {
        let _ = writeln!(out, "{line}");
    }
    let mut attachments: Vec<String> = entry
        .attachments
        .iter()
        .map(|a| {
            format!(
                "{pad}  attachment {}={}",
                digest(a.key.as_bytes()),
                digest(&a.data)
            )
        })
        .collect();
    attachments.sort();
    for line in attachments {
        let _ = writeln!(out, "{line}");
    }
    let auto_type = &entry.auto_type;
    let _ = writeln!(
        out,
        "{pad}  autotype enabled={} obfuscation={} sequence={}",
        auto_type.enabled,
        auto_type.obfuscation,
        digest(auto_type.default_sequence.as_bytes())
    );
    for association in &auto_type.associations {
        let _ = writeln!(
            out,
            "{pad}  association {}={}",
            digest(association.window.as_bytes()),
            digest(association.sequence.as_bytes())
        );
    }
    write_custom_data(out, &format!("{pad}  entry"), &entry.custom_data);
    for item in &entry.history {
        write_entry(out, item, depth + 1, vault, "history");
    }
}
