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

//! KDBX 4 XML writing, following KeePassXC's `KdbxXmlWriter`
//! element order and formatting. Protected values are encrypted
//! through the inner stream in document order; unknown fragments
//! captured on read are emitted verbatim.

use std::collections::HashMap;

use base64::engine::general_purpose::STANDARD as BASE64_STANDARD;
use base64::Engine;
use uuid::Uuid;

use crate::inner::InnerStream;
use crate::model::{
    Attachment, CustomData, Entry, Group, Metadata, TimeInfo, TriState, Vault, XmlFragment,
};
use crate::time::KdbxTime;

/// The written XML plus the deduplicated inner-header binary pool
/// its attachment references index into.
pub(crate) struct WrittenXml {
    pub xml: String,
    pub binary_pool: Vec<Vec<u8>>,
}

/// Serialize the vault. `version` is the KDBX version word being
/// written (4.0 or 4.1 features are gated on it).
pub(crate) fn write_document(vault: &Vault, stream: InnerStream, version: u32) -> WrittenXml {
    let mut pool: Vec<Vec<u8>> = Vec::new();
    let mut pool_map: HashMap<Vec<u8>, usize> = HashMap::new();
    collect_pool_group(&vault.root_group, &mut pool, &mut pool_map);
    let mut writer = Writer {
        out: String::from("<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>\n"),
        stream,
        version,
        meta: &vault.metadata,
        pool_map,
    };
    writer.write_document(vault);
    WrittenXml {
        xml: writer.out,
        binary_pool: pool,
    }
}

fn collect_pool_group(group: &Group, pool: &mut Vec<Vec<u8>>, map: &mut HashMap<Vec<u8>, usize>) {
    for entry in &group.entries {
        collect_pool_entry(entry, pool, map);
    }
    for child in &group.children {
        collect_pool_group(child, pool, map);
    }
}

fn collect_pool_entry(entry: &Entry, pool: &mut Vec<Vec<u8>>, map: &mut HashMap<Vec<u8>, usize>) {
    for attachment in &entry.attachments {
        register(pool, map, &attachment.data);
    }
    for item in &entry.history {
        collect_pool_entry(item, pool, map);
    }
}

fn register(pool: &mut Vec<Vec<u8>>, map: &mut HashMap<Vec<u8>, usize>, data: &[u8]) {
    if !map.contains_key(data) {
        map.insert(data.to_vec(), pool.len());
        pool.push(data.to_vec());
    }
}

struct Writer<'v> {
    out: String,
    stream: InnerStream,
    version: u32,
    meta: &'v Metadata,
    pool_map: HashMap<Vec<u8>, usize>,
}

impl<'v> Writer<'v> {
    fn indent(&mut self, depth: usize) {
        for _ in 0..depth {
            self.out.push('\t');
        }
    }

    fn start_tag(&mut self, depth: usize, name: &str, attrs: &[(String, String)]) {
        self.indent(depth);
        self.out.push('<');
        self.out.push_str(name);
        self.out.push_str(&attrs_str(attrs));
        self.out.push_str(">\n");
    }

    fn end_tag(&mut self, depth: usize, name: &str) {
        self.indent(depth);
        self.out.push_str("</");
        self.out.push_str(name);
        self.out.push_str(">\n");
    }

    fn empty_tag(&mut self, depth: usize, name: &str, attrs: &[(String, String)]) {
        self.indent(depth);
        self.out.push('<');
        self.out.push_str(name);
        self.out.push_str(&attrs_str(attrs));
        self.out.push_str("/>\n");
    }

    /// An element whose content is plain text (invalid XML 1.0
    /// characters stripped, as KeePassXC's writer does).
    fn text_elem(&mut self, depth: usize, name: &str, text: &str) {
        self.text_elem_attrs(depth, name, &[], &strip_invalid_xml(text));
    }

    fn text_elem_attrs(
        &mut self,
        depth: usize,
        name: &str,
        attrs: &[(String, String)],
        content: &str,
    ) {
        if content.is_empty() {
            self.empty_tag(depth, name, attrs);
        } else {
            self.indent(depth);
            self.out.push('<');
            self.out.push_str(name);
            self.out.push_str(&attrs_str(attrs));
            self.out.push('>');
            self.out.push_str(&escape_text(content));
            self.out.push_str("</");
            self.out.push_str(name);
            self.out.push_str(">\n");
        }
    }

    fn bool_elem(&mut self, depth: usize, name: &str, value: bool) {
        self.text_elem(depth, name, if value { "True" } else { "False" });
    }

    fn number_elem(&mut self, depth: usize, name: &str, value: i64) {
        self.text_elem(depth, name, &value.to_string());
    }

    fn datetime_elem(&mut self, depth: usize, name: &str, time: KdbxTime) {
        let encoded = BASE64_STANDARD.encode(time.seconds().to_le_bytes());
        self.text_elem(depth, name, &encoded);
    }

    fn uuid_elem(&mut self, depth: usize, name: &str, uuid: &Uuid) {
        let encoded = BASE64_STANDARD.encode(uuid.as_bytes());
        self.text_elem(depth, name, &encoded);
    }

    fn binary_elem(&mut self, depth: usize, name: &str, data: &[u8]) {
        let encoded = BASE64_STANDARD.encode(data);
        self.text_elem(depth, name, &encoded);
    }

    fn fragments(&mut self, depth: usize, fragments: &[XmlFragment]) {
        for fragment in fragments {
            self.indent(depth);
            self.out.push_str(&fragment.raw);
            self.out.push('\n');
        }
    }

    fn write_document(&mut self, vault: &Vault) {
        self.start_tag(0, "KeePassFile", &vault.unknown_file_attributes);
        self.write_metadata(&vault.metadata);
        self.start_tag(1, "Root", &vault.unknown_root_attributes);
        self.write_group(2, &vault.root_group);
        if vault.deleted_objects.is_empty() {
            self.empty_tag(2, "DeletedObjects", &[]);
        } else {
            self.start_tag(2, "DeletedObjects", &[]);
            for object in &vault.deleted_objects {
                self.start_tag(3, "DeletedObject", &object.unknown_attributes);
                self.uuid_elem(4, "UUID", &object.uuid);
                self.datetime_elem(4, "DeletionTime", object.deletion_time);
                self.fragments(4, &object.unknown_elements);
                self.end_tag(3, "DeletedObject");
            }
            self.end_tag(2, "DeletedObjects");
        }
        self.fragments(2, &vault.unknown_root_elements);
        self.end_tag(1, "Root");
        self.fragments(1, &vault.unknown_file_elements);
        self.end_tag(0, "KeePassFile");
    }

    fn write_metadata(&mut self, meta: &Metadata) {
        self.start_tag(1, "Meta", &meta.unknown_attributes);
        let d = 2;
        self.text_elem(d, "Generator", &meta.generator);
        self.text_elem(d, "DatabaseName", &meta.name);
        self.datetime_elem(d, "DatabaseNameChanged", meta.name_changed);
        self.text_elem(d, "DatabaseDescription", &meta.description);
        self.datetime_elem(d, "DatabaseDescriptionChanged", meta.description_changed);
        self.text_elem(d, "DefaultUserName", &meta.default_user_name);
        self.datetime_elem(d, "DefaultUserNameChanged", meta.default_user_name_changed);
        self.number_elem(d, "MaintenanceHistoryDays", meta.maintenance_history_days);
        self.text_elem(d, "Color", &meta.color);
        self.datetime_elem(d, "MasterKeyChanged", meta.database_key_changed);
        self.number_elem(d, "MasterKeyChangeRec", meta.master_key_change_rec);
        self.number_elem(d, "MasterKeyChangeForce", meta.master_key_change_force);
        // MemoryProtection
        self.start_tag(
            d,
            "MemoryProtection",
            &meta.memory_protection.unknown_attributes,
        );
        let pd = d + 1;
        self.bool_elem(pd, "ProtectTitle", meta.memory_protection.protect_title);
        self.bool_elem(
            pd,
            "ProtectUserName",
            meta.memory_protection.protect_user_name,
        );
        self.bool_elem(
            pd,
            "ProtectPassword",
            meta.memory_protection.protect_password,
        );
        self.bool_elem(pd, "ProtectURL", meta.memory_protection.protect_url);
        self.bool_elem(pd, "ProtectNotes", meta.memory_protection.protect_notes);
        self.fragments(pd, &meta.memory_protection.unknown_elements);
        self.end_tag(d, "MemoryProtection");
        // CustomIcons
        if meta.custom_icons.is_empty() {
            self.empty_tag(d, "CustomIcons", &[]);
        } else {
            self.start_tag(d, "CustomIcons", &[]);
            for icon in &meta.custom_icons {
                self.start_tag(d + 1, "Icon", &icon.unknown_attributes);
                self.uuid_elem(d + 2, "UUID", &icon.uuid);
                if self.version >= 0x0004_0001 {
                    if !icon.name.is_empty() {
                        self.text_elem(d + 2, "Name", &icon.name);
                    }
                    if let Some(last) = icon.last_modified {
                        self.datetime_elem(d + 2, "LastModificationTime", last);
                    }
                }
                self.binary_elem(d + 2, "Data", &icon.data);
                self.fragments(d + 2, &icon.unknown_elements);
                self.end_tag(d + 1, "Icon");
            }
            self.end_tag(d, "CustomIcons");
        }
        self.bool_elem(d, "RecycleBinEnabled", meta.recycle_bin_enabled);
        self.uuid_elem(d, "RecycleBinUUID", &meta.recycle_bin_uuid);
        self.datetime_elem(d, "RecycleBinChanged", meta.recycle_bin_changed);
        self.uuid_elem(d, "EntryTemplatesGroup", &meta.entry_templates_group_uuid);
        self.datetime_elem(
            d,
            "EntryTemplatesGroupChanged",
            meta.entry_templates_group_changed,
        );
        self.uuid_elem(d, "LastSelectedGroup", &meta.last_selected_group_uuid);
        self.uuid_elem(d, "LastTopVisibleGroup", &meta.last_top_visible_group_uuid);
        self.number_elem(d, "HistoryMaxItems", meta.history_max_items);
        self.number_elem(d, "HistoryMaxSize", meta.history_max_size);
        self.datetime_elem(d, "SettingsChanged", meta.settings_changed);
        self.write_custom_data(d, &meta.custom_data);
        self.fragments(d, &meta.unknown_elements);
        self.end_tag(1, "Meta");
    }

    fn write_custom_data(&mut self, depth: usize, data: &CustomData) {
        if data.items.is_empty() && data.unknown_elements.is_empty() {
            return;
        }
        self.start_tag(depth, "CustomData", &data.unknown_attributes);
        let d = depth + 1;
        for item in &data.items {
            self.start_tag(d, "Item", &item.unknown_attributes);
            self.text_elem(d + 1, "Key", &item.key);
            self.text_elem(d + 1, "Value", &item.value);
            if let Some(last) = item.last_modified {
                self.datetime_elem(d + 1, "LastModificationTime", last);
            }
            self.fragments(d + 1, &item.unknown_elements);
            self.end_tag(d, "Item");
        }
        self.fragments(d, &data.unknown_elements);
        self.end_tag(depth, "CustomData");
    }

    fn write_times(&mut self, depth: usize, times: &TimeInfo) {
        self.start_tag(depth, "Times", &times.unknown_attributes);
        let d = depth + 1;
        self.datetime_elem(d, "LastModificationTime", times.last_modification_time);
        self.datetime_elem(d, "CreationTime", times.creation_time);
        self.datetime_elem(d, "LastAccessTime", times.last_access_time);
        self.datetime_elem(d, "ExpiryTime", times.expiry_time);
        self.bool_elem(d, "Expires", times.expires);
        self.number_elem(d, "UsageCount", times.usage_count);
        self.datetime_elem(d, "LocationChanged", times.location_changed);
        self.fragments(d, &times.unknown_elements);
        self.end_tag(depth, "Times");
    }

    fn write_group(&mut self, depth: usize, group: &Group) {
        self.start_tag(depth, "Group", &group.unknown_attributes);
        let d = depth + 1;
        self.uuid_elem(d, "UUID", &group.uuid);
        self.text_elem(d, "Name", &group.name);
        self.text_elem(d, "Notes", &group.notes);
        if !group.tags.is_empty() {
            self.text_elem(d, "Tags", &group.tags);
        }
        let icon_number = if group.custom_icon_uuid.is_some() {
            0
        } else {
            i64::from(group.icon_number)
        };
        self.number_elem(d, "IconID", icon_number);
        if let Some(uuid) = &group.custom_icon_uuid {
            self.uuid_elem(d, "CustomIconUUID", uuid);
        }
        self.write_times(d, &group.times);
        self.bool_elem(d, "IsExpanded", group.is_expanded);
        self.text_elem(
            d,
            "DefaultAutoTypeSequence",
            &group.default_auto_type_sequence,
        );
        self.text_elem(d, "EnableAutoType", tri_state_text(group.auto_type_enabled));
        self.text_elem(
            d,
            "EnableSearching",
            tri_state_text(group.searching_enabled),
        );
        self.uuid_elem(d, "LastTopVisibleEntry", &group.last_top_visible_entry);
        self.write_custom_data(d, &group.custom_data);
        if self.version >= 0x0004_0001 {
            if let Some(previous) = &group.previous_parent_group {
                self.uuid_elem(d, "PreviousParentGroup", previous);
            }
        }
        for entry in &group.entries {
            self.write_entry(d, entry, false);
        }
        for child in &group.children {
            self.write_group(d, child);
        }
        self.fragments(d, &group.unknown_elements);
        self.end_tag(depth, "Group");
    }

    fn write_entry(&mut self, depth: usize, entry: &Entry, in_history: bool) {
        self.start_tag(depth, "Entry", &entry.unknown_attributes);
        let d = depth + 1;
        self.uuid_elem(d, "UUID", &entry.uuid);
        let icon_number = if entry.custom_icon_uuid.is_some() {
            0
        } else {
            i64::from(entry.icon_number)
        };
        self.number_elem(d, "IconID", icon_number);
        if let Some(uuid) = &entry.custom_icon_uuid {
            self.uuid_elem(d, "CustomIconUUID", uuid);
        }
        self.text_elem(d, "ForegroundColor", &entry.foreground_color);
        self.text_elem(d, "BackgroundColor", &entry.background_color);
        self.text_elem(d, "OverrideURL", &entry.override_url);
        self.text_elem(d, "Tags", &entry.tags);
        self.write_times(d, &entry.times);
        if self.version >= 0x0004_0001 {
            if entry.exclude_from_reports {
                self.bool_elem(d, "QualityCheck", false);
            }
            if let Some(previous) = &entry.previous_parent_group {
                self.uuid_elem(d, "PreviousParentGroup", previous);
            }
        }
        for field in &entry.fields {
            self.start_tag(d, "String", &[]);
            self.text_elem(d + 1, "Key", &field.key);
            let effective =
                field.protected || meta_implied(&self.meta.memory_protection, &field.key);
            let mut value_attrs = field.unknown_attributes.clone();
            let content = if effective {
                value_attrs.push(("Protected".to_owned(), "True".to_owned()));
                if field.value.is_empty() {
                    String::new()
                } else {
                    let mut bytes = field.value.as_bytes().to_vec();
                    self.stream.process(&mut bytes);
                    BASE64_STANDARD.encode(&bytes)
                }
            } else {
                strip_invalid_xml(field.value.as_str())
            };
            self.text_elem_attrs(d + 1, "Value", &value_attrs, &content);
            self.fragments(d + 1, &field.unknown_elements);
            self.end_tag(d, "String");
        }
        for attachment in &entry.attachments {
            self.write_attachment(d, attachment);
        }
        // AutoType
        self.start_tag(d, "AutoType", &entry.auto_type.unknown_attributes);
        let ad = d + 1;
        self.bool_elem(ad, "Enabled", entry.auto_type.enabled);
        self.number_elem(ad, "DataTransferObfuscation", entry.auto_type.obfuscation);
        self.text_elem(ad, "DefaultSequence", &entry.auto_type.default_sequence);
        for association in &entry.auto_type.associations {
            self.start_tag(ad, "Association", &association.unknown_attributes);
            self.text_elem(ad + 1, "Window", &association.window);
            self.text_elem(ad + 1, "KeystrokeSequence", &association.sequence);
            self.fragments(ad + 1, &association.unknown_elements);
            self.end_tag(ad, "Association");
        }
        self.fragments(ad, &entry.auto_type.unknown_elements);
        self.end_tag(d, "AutoType");
        self.write_custom_data(d, &entry.custom_data);
        if !in_history {
            if entry.history.is_empty() {
                self.empty_tag(d, "History", &[]);
            } else {
                self.start_tag(d, "History", &[]);
                for item in &entry.history {
                    self.write_entry(d + 1, item, true);
                }
                self.end_tag(d, "History");
            }
        }
        self.fragments(d, &entry.unknown_elements);
        self.end_tag(depth, "Entry");
    }

    fn write_attachment(&mut self, depth: usize, attachment: &Attachment) {
        self.start_tag(depth, "Binary", &attachment.unknown_attributes);
        let d = depth + 1;
        self.text_elem(d, "Key", &attachment.key);
        let index = self
            .pool_map
            .get(attachment.data.as_slice())
            .copied()
            .unwrap_or(0);
        let attrs = vec![("Ref".to_owned(), index.to_string())];
        self.empty_tag(d, "Value", &attrs);
        self.fragments(d, &attachment.unknown_elements);
        self.end_tag(depth, "Binary");
    }
}

fn tri_state_text(state: TriState) -> &'static str {
    match state {
        TriState::Inherit => "null",
        TriState::Enable => "true",
        TriState::Disable => "false",
    }
}

fn meta_implied(protection: &crate::model::MemoryProtection, key: &str) -> bool {
    match key {
        "Title" => protection.protect_title,
        "UserName" => protection.protect_user_name,
        "Password" => protection.protect_password,
        "URL" => protection.protect_url,
        "Notes" => protection.protect_notes,
        _ => false,
    }
}

fn attrs_str(attrs: &[(String, String)]) -> String {
    let mut out = String::new();
    for (name, value) in attrs {
        out.push(' ');
        out.push_str(name);
        out.push_str("=\"");
        out.push_str(&escape_attr(value));
        out.push('"');
    }
    out
}

fn escape_text(text: &str) -> String {
    let mut out = String::with_capacity(text.len());
    for ch in text.chars() {
        match ch {
            '&' => out.push_str("&amp;"),
            '<' => out.push_str("&lt;"),
            '>' => out.push_str("&gt;"),
            '\r' => out.push_str("&#13;"),
            other => out.push(other),
        }
    }
    out
}

fn escape_attr(text: &str) -> String {
    let mut out = String::with_capacity(text.len());
    for ch in text.chars() {
        match ch {
            '&' => out.push_str("&amp;"),
            '<' => out.push_str("&lt;"),
            '"' => out.push_str("&quot;"),
            '\t' => out.push_str("&#9;"),
            '\n' => out.push_str("&#10;"),
            '\r' => out.push_str("&#13;"),
            other => out.push(other),
        }
    }
    out
}

/// Strip characters that are invalid in XML 1.0, mirroring
/// KeePassXC's `stripInvalidXml10Chars` (surrogate handling is a
/// no-op for Rust `String`, which is always valid Unicode).
fn strip_invalid_xml(text: &str) -> String {
    text.chars()
        .filter(|&ch| {
            let cp = ch as u32;
            !((cp < 0x20 && !matches!(ch, '\t' | '\n' | '\r'))
                || (0x7F..=0x84).contains(&cp)
                || (0x86..=0x9F).contains(&cp)
                || cp == 0xFFFE
                || cp == 0xFFFF)
        })
        .collect()
}
