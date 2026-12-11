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

//! In-memory vault model mirroring the KDBX 4 XML structure as
//! KeePassXC reads and writes it, plus verbatim preservation of XML
//! fragments the model does not understand.

use uuid::Uuid;

use crate::error::{Error, Result};
use crate::kdf::KdfSettings;
use crate::secret::SecretString;
use crate::time::KdbxTime;
use crate::variant::VariantMap;

/// A verbatim slice of XML from the source file that the model does
/// not understand (an element subtree, or a whole empty element).
/// Written back unchanged on save, so newer KeePassXC fields survive
/// a round trip through this crate.
#[derive(Clone, PartialEq, Eq)]
pub struct XmlFragment {
    /// The exact source text, including tags and attributes.
    pub raw: String,
    /// Index of the element among its parent's child elements in the
    /// source document (informational; fragments are emitted at the
    /// end of their parent element).
    pub position: usize,
}

impl XmlFragment {
    /// Create a fragment from verbatim XML text.
    pub fn new(raw: impl Into<String>, position: usize) -> Self {
        Self {
            raw: raw.into(),
            position,
        }
    }
}

impl std::fmt::Debug for XmlFragment {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        write!(f, "XmlFragment(<{} bytes>)", self.raw.len())
    }
}

/// Three-state group option, as stored in `EnableAutoType` /
/// `EnableSearching` (`null` / `true` / `false` in the XML).
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub enum TriState {
    /// Inherit from the parent group.
    #[default]
    Inherit,
    /// Enabled.
    Enable,
    /// Disabled.
    Disable,
}

/// Entry/group timestamps.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct TimeInfo {
    /// Creation time.
    pub creation_time: KdbxTime,
    /// Last modification time.
    pub last_modification_time: KdbxTime,
    /// Last access time.
    pub last_access_time: KdbxTime,
    /// Expiry time.
    pub expiry_time: KdbxTime,
    /// Whether the expiry time applies.
    pub expires: bool,
    /// Usage count.
    pub usage_count: i64,
    /// Last location (parent) change time.
    pub location_changed: KdbxTime,
    /// Unknown child elements of `<Times>`, preserved verbatim.
    pub unknown_elements: Vec<XmlFragment>,
    /// Unknown attributes of the `<Times>` element, preserved verbatim.
    pub unknown_attributes: Vec<(String, String)>,
}

impl Default for TimeInfo {
    fn default() -> Self {
        // Matches KeePassXC: a fresh TimeInfo stamps every field "now".
        let now = KdbxTime::now();
        Self {
            creation_time: now,
            last_modification_time: now,
            last_access_time: now,
            expiry_time: now,
            expires: false,
            usage_count: 0,
            location_changed: now,
            unknown_elements: Vec::new(),
            unknown_attributes: Vec::new(),
        }
    }
}

/// One `CustomData` item.
#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct CustomDataItem {
    /// Item key.
    pub key: String,
    /// Item value (never protected by the KeePassXC writer).
    pub value: String,
    /// Per-item last modification time, when the file carries one.
    pub last_modified: Option<KdbxTime>,
    /// Unknown child elements of the `<Item>` element.
    pub unknown_elements: Vec<XmlFragment>,
    /// Unknown attributes of the `<Item>` element.
    pub unknown_attributes: Vec<(String, String)>,
}

/// A `CustomData` block (meta, group, or entry level).
#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct CustomData {
    /// Items in document order.
    pub items: Vec<CustomDataItem>,
    /// Unknown child elements of `<CustomData>` (not `<Item>`).
    pub unknown_elements: Vec<XmlFragment>,
    /// Unknown attributes of the `<CustomData>` element.
    pub unknown_attributes: Vec<(String, String)>,
}

impl CustomData {
    /// Whether there are no items (unknown fragments do not count,
    /// matching KeePassXC's `isEmpty` on the item map).
    pub fn is_empty(&self) -> bool {
        self.items.is_empty()
    }

    /// Number of items.
    pub fn len(&self) -> usize {
        self.items.len()
    }

    /// Value for a key, if present.
    pub fn get(&self, key: &str) -> Option<&str> {
        self.items
            .iter()
            .find(|item| item.key == key)
            .map(|item| item.value.as_str())
    }

    /// Set (replace in place, or append) an item.
    pub fn set(&mut self, key: impl Into<String>, value: impl Into<String>) {
        let key = key.into();
        let value = value.into();
        if let Some(item) = self.items.iter_mut().find(|item| item.key == key) {
            item.value = value;
            item.last_modified = None;
        } else {
            self.items.push(CustomDataItem {
                key,
                value,
                last_modified: None,
                unknown_elements: Vec::new(),
                unknown_attributes: Vec::new(),
            });
        }
    }

    /// Size accounting as in KeePassXC's `CustomData::dataSize`
    /// (sum of UTF-8 key and value lengths).
    pub(crate) fn data_size(&self) -> i64 {
        self.items
            .iter()
            .map(|item| (item.key.len() + item.value.len()) as i64)
            .sum()
    }
}

/// `MemoryProtection` flags from Meta. On write, a flag also marks
/// the matching standard entry field as protected, exactly as
/// KeePassXC's XML writer does.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct MemoryProtection {
    /// Protect Title fields.
    pub protect_title: bool,
    /// Protect UserName fields.
    pub protect_user_name: bool,
    /// Protect Password fields.
    pub protect_password: bool,
    /// Protect URL fields.
    pub protect_url: bool,
    /// Protect Notes fields.
    pub protect_notes: bool,
    /// Unknown child elements of `<MemoryProtection>`.
    pub unknown_elements: Vec<XmlFragment>,
    /// Unknown attributes of the `<MemoryProtection>` element.
    pub unknown_attributes: Vec<(String, String)>,
}

impl Default for MemoryProtection {
    fn default() -> Self {
        Self {
            protect_title: false,
            protect_user_name: false,
            protect_password: true,
            protect_url: false,
            protect_notes: false,
            unknown_elements: Vec::new(),
            unknown_attributes: Vec::new(),
        }
    }
}

/// A custom icon from Meta.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct CustomIcon {
    /// Icon UUID.
    pub uuid: Uuid,
    /// Raw icon bytes (usually PNG).
    pub data: Vec<u8>,
    /// Icon name (KDBX 4.1).
    pub name: String,
    /// Last modification time (KDBX 4.1).
    pub last_modified: Option<KdbxTime>,
    /// Unknown child elements of the `<Icon>` element.
    pub unknown_elements: Vec<XmlFragment>,
    /// Unknown attributes of the `<Icon>` element.
    pub unknown_attributes: Vec<(String, String)>,
}

/// Database metadata (`<Meta>`).
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Metadata {
    /// Generator string.
    pub generator: String,
    /// Database name.
    pub name: String,
    /// When the name last changed.
    pub name_changed: KdbxTime,
    /// Database description.
    pub description: String,
    /// When the description last changed.
    pub description_changed: KdbxTime,
    /// Default user name for new entries.
    pub default_user_name: String,
    /// When the default user name last changed.
    pub default_user_name_changed: KdbxTime,
    /// Maintenance history days.
    pub maintenance_history_days: i64,
    /// Database colour (`#RRGGBB` or empty).
    pub color: String,
    /// Master key changed time.
    pub database_key_changed: KdbxTime,
    /// Master key change recommendation in days (-1 = never).
    pub master_key_change_rec: i64,
    /// Master key change enforcement in days (-1 = never).
    pub master_key_change_force: i64,
    /// Memory protection flags.
    pub memory_protection: MemoryProtection,
    /// Custom icons in document order.
    pub custom_icons: Vec<CustomIcon>,
    /// Whether the recycle bin is enabled.
    pub recycle_bin_enabled: bool,
    /// Recycle bin group UUID (nil when none).
    pub recycle_bin_uuid: Uuid,
    /// When the recycle bin setting last changed.
    pub recycle_bin_changed: KdbxTime,
    /// Entry templates group UUID (nil when none).
    pub entry_templates_group_uuid: Uuid,
    /// When the templates group setting last changed.
    pub entry_templates_group_changed: KdbxTime,
    /// Last selected group UUID (nil when none).
    pub last_selected_group_uuid: Uuid,
    /// Last top visible group UUID (nil when none).
    pub last_top_visible_group_uuid: Uuid,
    /// Maximum history items per entry (-1 = unlimited).
    pub history_max_items: i64,
    /// Maximum total history size in bytes (-1 = unlimited).
    pub history_max_size: i64,
    /// Settings changed time (written since KDBX 4.0).
    pub settings_changed: KdbxTime,
    /// Meta custom data.
    pub custom_data: CustomData,
    /// Unknown child elements of `<Meta>`.
    pub unknown_elements: Vec<XmlFragment>,
    /// Unknown attributes of the `<Meta>` element.
    pub unknown_attributes: Vec<(String, String)>,
}

impl Default for Metadata {
    fn default() -> Self {
        // Defaults mirror KeePassXC's Metadata::init().
        let now = KdbxTime::now();
        Self {
            generator: "KeePassXC".to_owned(),
            name: String::new(),
            name_changed: now,
            description: String::new(),
            description_changed: now,
            default_user_name: String::new(),
            default_user_name_changed: now,
            maintenance_history_days: 365,
            color: String::new(),
            database_key_changed: now,
            master_key_change_rec: -1,
            master_key_change_force: -1,
            memory_protection: MemoryProtection::default(),
            custom_icons: Vec::new(),
            recycle_bin_enabled: true,
            recycle_bin_uuid: Uuid::nil(),
            recycle_bin_changed: now,
            entry_templates_group_uuid: Uuid::nil(),
            entry_templates_group_changed: now,
            last_selected_group_uuid: Uuid::nil(),
            last_top_visible_group_uuid: Uuid::nil(),
            history_max_items: 10,
            history_max_size: 6 * 1024 * 1024,
            settings_changed: now,
            custom_data: CustomData::default(),
            unknown_elements: Vec::new(),
            unknown_attributes: Vec::new(),
        }
    }
}

/// A deleted object record.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct DeletedObject {
    /// UUID of the deleted group/entry/custom icon.
    pub uuid: Uuid,
    /// Deletion time.
    pub deletion_time: KdbxTime,
    /// Unknown child elements of `<DeletedObject>`.
    pub unknown_elements: Vec<XmlFragment>,
    /// Unknown attributes of the `<DeletedObject>` element.
    pub unknown_attributes: Vec<(String, String)>,
}

/// One Auto-Type window/sequence association.
#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct AutoTypeAssociation {
    /// Window title pattern.
    pub window: String,
    /// Keystroke sequence.
    pub sequence: String,
    /// Unknown child elements of the `<Association>` element.
    pub unknown_elements: Vec<XmlFragment>,
    /// Unknown attributes of the `<Association>` element.
    pub unknown_attributes: Vec<(String, String)>,
}

/// Auto-Type settings of an entry.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct AutoTypeSettings {
    /// Whether Auto-Type is enabled for this entry.
    pub enabled: bool,
    /// Data transfer obfuscation (0 = none).
    pub obfuscation: i64,
    /// Default keystroke sequence.
    pub default_sequence: String,
    /// Window associations.
    pub associations: Vec<AutoTypeAssociation>,
    /// Unknown child elements of `<AutoType>`.
    pub unknown_elements: Vec<XmlFragment>,
    /// Unknown attributes of the `<AutoType>` element.
    pub unknown_attributes: Vec<(String, String)>,
}

impl Default for AutoTypeSettings {
    fn default() -> Self {
        Self {
            enabled: true,
            obfuscation: 0,
            default_sequence: String::new(),
            associations: Vec::new(),
            unknown_elements: Vec::new(),
            unknown_attributes: Vec::new(),
        }
    }
}

/// One entry string field (`<String><Key>..</Key><Value>..</Value>`).
/// The value is always held scrubbed; `protected` records whether it
/// is protected by the inner stream (its own flag, before Meta's
/// MemoryProtection flags are considered on write).
#[derive(Clone, PartialEq, Eq)]
pub struct EntryField {
    /// Field key (Title, UserName, Password, URL, Notes, or custom).
    pub key: String,
    /// Field value.
    pub value: SecretString,
    /// Whether this field carries its own protection flag.
    pub protected: bool,
    /// Unknown attributes of the `<String>`/`<Value>` elements
    /// (written back on `<Value>`).
    pub unknown_attributes: Vec<(String, String)>,
    /// Unknown child elements of the `<String>` element.
    pub unknown_elements: Vec<XmlFragment>,
}

impl std::fmt::Debug for EntryField {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        f.debug_struct("EntryField")
            .field("key", &self.key)
            .field(
                "value",
                &format_args!("SecretString(<{} bytes>)", self.value.len()),
            )
            .field("protected", &self.protected)
            .finish_non_exhaustive()
    }
}

/// One entry attachment (binary), resolved to its bytes.
#[derive(Clone, PartialEq, Eq)]
pub struct Attachment {
    /// Attachment name.
    pub key: String,
    /// Attachment bytes.
    pub data: Vec<u8>,
    /// Unknown attributes of the `<Binary>`/`<Value>` elements
    /// (written back on `<Binary>`).
    pub unknown_attributes: Vec<(String, String)>,
    /// Unknown child elements of the `<Binary>` element.
    pub unknown_elements: Vec<XmlFragment>,
}

impl std::fmt::Debug for Attachment {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        f.debug_struct("Attachment")
            .field("key", &self.key)
            .field("data", &format_args!("<{} bytes>", self.data.len()))
            .finish_non_exhaustive()
    }
}

/// A vault entry. History items are entries with an empty `history`.
#[derive(Clone, PartialEq, Eq)]
pub struct Entry {
    /// Entry UUID.
    pub uuid: Uuid,
    /// Standard icon number.
    pub icon_number: i32,
    /// Custom icon UUID, when a custom icon is used.
    pub custom_icon_uuid: Option<Uuid>,
    /// Foreground colour.
    pub foreground_color: String,
    /// Background colour.
    pub background_color: String,
    /// Override URL.
    pub override_url: String,
    /// Tags string exactly as written in the file.
    pub tags: String,
    /// Timestamps.
    pub times: TimeInfo,
    /// KDBX 4.1 `QualityCheck` negation (exclude from reports).
    pub exclude_from_reports: bool,
    /// KDBX 4.1 previous parent group, when the entry was moved.
    pub previous_parent_group: Option<Uuid>,
    /// String fields in document order.
    pub fields: Vec<EntryField>,
    /// Attachments.
    pub attachments: Vec<Attachment>,
    /// Auto-Type settings.
    pub auto_type: AutoTypeSettings,
    /// Entry custom data.
    pub custom_data: CustomData,
    /// History items, oldest first.
    pub history: Vec<Entry>,
    /// Unknown child elements of the `<Entry>` element.
    pub unknown_elements: Vec<XmlFragment>,
    /// Unknown attributes of the `<Entry>` element.
    pub unknown_attributes: Vec<(String, String)>,
}

impl Default for Entry {
    fn default() -> Self {
        Self {
            uuid: Uuid::nil(),
            icon_number: 0,
            custom_icon_uuid: None,
            foreground_color: String::new(),
            background_color: String::new(),
            override_url: String::new(),
            tags: String::new(),
            times: TimeInfo::default(),
            exclude_from_reports: false,
            previous_parent_group: None,
            fields: Vec::new(),
            attachments: Vec::new(),
            auto_type: AutoTypeSettings::default(),
            custom_data: CustomData::default(),
            history: Vec::new(),
            unknown_elements: Vec::new(),
            unknown_attributes: Vec::new(),
        }
    }
}

impl Entry {
    /// A new entry with a fresh UUID and the five standard empty
    /// fields (Password unprotected by its own flag; Meta's
    /// MemoryProtection decides on write, as in KeePassXC).
    pub fn new() -> Self {
        let mut entry = Self {
            uuid: Uuid::new_v4(),
            ..Self::default()
        };
        for key in ["Title", "UserName", "Password", "URL", "Notes"] {
            entry.fields.push(EntryField {
                key: key.to_owned(),
                value: SecretString::default(),
                protected: false,
                unknown_attributes: Vec::new(),
                unknown_elements: Vec::new(),
            });
        }
        entry
    }

    /// Value of a field by key, or `None` when absent.
    pub fn field_value(&self, key: &str) -> Option<&str> {
        self.fields
            .iter()
            .find(|field| field.key == key)
            .map(|field| field.value.as_str())
    }

    /// Value of a field by key, or `""` when absent.
    fn field_or_empty(&self, key: &str) -> &str {
        self.field_value(key).unwrap_or("")
    }

    /// Title field.
    pub fn title(&self) -> &str {
        self.field_or_empty("Title")
    }

    /// UserName field.
    pub fn username(&self) -> &str {
        self.field_or_empty("UserName")
    }

    /// Password field.
    pub fn password(&self) -> &str {
        self.field_or_empty("Password")
    }

    /// URL field.
    pub fn url(&self) -> &str {
        self.field_or_empty("URL")
    }

    /// Notes field.
    pub fn notes(&self) -> &str {
        self.field_or_empty("Notes")
    }

    /// Set a field (replacing in place, or appending when absent),
    /// keeping its existing protection flag.
    pub fn set_field(&mut self, key: &str, value: impl Into<String>) {
        let value = value.into();
        if let Some(field) = self.fields.iter_mut().find(|field| field.key == key) {
            field.value = SecretString::new(value);
        } else {
            self.fields.push(EntryField {
                key: key.to_owned(),
                value: SecretString::new(value),
                protected: false,
                unknown_attributes: Vec::new(),
                unknown_elements: Vec::new(),
            });
        }
    }

    /// Set a field with an explicit protection flag.
    pub fn set_field_protected(&mut self, key: &str, value: impl Into<String>, protected: bool) {
        let value = value.into();
        if let Some(field) = self.fields.iter_mut().find(|field| field.key == key) {
            field.value = SecretString::new(value);
            field.protected = protected;
        } else {
            self.fields.push(EntryField {
                key: key.to_owned(),
                value: SecretString::new(value),
                protected,
                unknown_attributes: Vec::new(),
                unknown_elements: Vec::new(),
            });
        }
    }

    /// Set the Title field.
    pub fn set_title(&mut self, value: impl Into<String>) {
        self.set_field("Title", value);
    }

    /// Set the UserName field.
    pub fn set_username(&mut self, value: impl Into<String>) {
        self.set_field("UserName", value);
    }

    /// Set the Password field.
    pub fn set_password(&mut self, value: impl Into<String>) {
        self.set_field("Password", value);
    }

    /// Set the URL field.
    pub fn set_url(&mut self, value: impl Into<String>) {
        self.set_field("URL", value);
    }

    /// Set the Notes field.
    pub fn set_notes(&mut self, value: impl Into<String>) {
        self.set_field("Notes", value);
    }

    /// Attachment bytes by name.
    pub fn attachment(&self, key: &str) -> Option<&[u8]> {
        self.attachments
            .iter()
            .find(|attachment| attachment.key == key)
            .map(|attachment| attachment.data.as_slice())
    }

    /// Add or replace an attachment.
    pub fn add_attachment(&mut self, key: impl Into<String>, data: impl Into<Vec<u8>>) {
        let key = key.into();
        let data = data.into();
        if let Some(attachment) = self.attachments.iter_mut().find(|a| a.key == key) {
            attachment.data = data;
        } else {
            self.attachments.push(Attachment {
                key,
                data,
                unknown_attributes: Vec::new(),
                unknown_elements: Vec::new(),
            });
        }
    }

    /// A copy of this entry without its history (a history item).
    pub(crate) fn without_history(&self) -> Self {
        let mut clone = self.clone();
        clone.history = Vec::new();
        clone
    }

    /// Size accounting as in KeePassXC's `Entry::size`, used by the
    /// history truncation rules.
    pub(crate) fn history_size(&self) -> i64 {
        let mut size: i64 = 0;
        for field in &self.fields {
            size += (field.key.len() + field.value.len()) as i64;
        }
        for attachment in &self.attachments {
            size += (attachment.key.len() + attachment.data.len()) as i64;
        }
        for association in &self.auto_type.associations {
            size += (association.window.len() + association.sequence.len()) as i64;
        }
        size += self.custom_data.data_size();
        for tag in self.tags.split([',', ';', '\t']) {
            if !tag.is_empty() {
                size += tag.len() as i64;
            }
        }
        size
    }
}

impl std::fmt::Debug for Entry {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        let keys: Vec<&str> = self.fields.iter().map(|field| field.key.as_str()).collect();
        f.debug_struct("Entry")
            .field("uuid", &self.uuid)
            .field("field_keys", &keys)
            .field("attachments", &self.attachments.len())
            .field("history_len", &self.history.len())
            .finish_non_exhaustive()
    }
}

/// A vault group.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Group {
    /// Group UUID.
    pub uuid: Uuid,
    /// Group name.
    pub name: String,
    /// Group notes.
    pub notes: String,
    /// Group tags (KDBX 4.1).
    pub tags: String,
    /// Standard icon number.
    pub icon_number: i32,
    /// Custom icon UUID, when a custom icon is used.
    pub custom_icon_uuid: Option<Uuid>,
    /// Timestamps.
    pub times: TimeInfo,
    /// Whether the group is expanded in the UI.
    pub is_expanded: bool,
    /// Default Auto-Type sequence for entries in this group.
    pub default_auto_type_sequence: String,
    /// Auto-Type enabled state.
    pub auto_type_enabled: TriState,
    /// Searching enabled state.
    pub searching_enabled: TriState,
    /// Last top visible entry UUID (nil when none).
    pub last_top_visible_entry: Uuid,
    /// Group custom data.
    pub custom_data: CustomData,
    /// KDBX 4.1 previous parent group, when the group was moved.
    pub previous_parent_group: Option<Uuid>,
    /// Entries in this group, in document order.
    pub entries: Vec<Entry>,
    /// Child groups in document order.
    pub children: Vec<Group>,
    /// Unknown child elements of the `<Group>` element.
    pub unknown_elements: Vec<XmlFragment>,
    /// Unknown attributes of the `<Group>` element.
    pub unknown_attributes: Vec<(String, String)>,
}

impl Default for Group {
    fn default() -> Self {
        Self {
            uuid: Uuid::nil(),
            name: String::new(),
            notes: String::new(),
            tags: String::new(),
            // Group::DefaultIconNumber in KeePassXC.
            icon_number: 48,
            custom_icon_uuid: None,
            times: TimeInfo::default(),
            is_expanded: true,
            default_auto_type_sequence: String::new(),
            auto_type_enabled: TriState::Inherit,
            searching_enabled: TriState::Inherit,
            last_top_visible_entry: Uuid::nil(),
            custom_data: CustomData::default(),
            previous_parent_group: None,
            entries: Vec::new(),
            children: Vec::new(),
            unknown_elements: Vec::new(),
            unknown_attributes: Vec::new(),
        }
    }
}

impl Group {
    /// A new group with a fresh UUID and default icon.
    pub fn new() -> Self {
        Self {
            uuid: Uuid::new_v4(),
            ..Self::default()
        }
    }

    /// Find a group by UUID, searching this group and descendants.
    pub fn find_group_by_uuid(&self, uuid: &Uuid) -> Option<&Group> {
        if &self.uuid == uuid {
            return Some(self);
        }
        for child in &self.children {
            if let Some(found) = child.find_group_by_uuid(uuid) {
                return Some(found);
            }
        }
        None
    }

    /// Mutable variant of [`Group::find_group_by_uuid`].
    pub fn find_group_by_uuid_mut(&mut self, uuid: &Uuid) -> Option<&mut Group> {
        if &self.uuid == uuid {
            return Some(self);
        }
        for child in &mut self.children {
            if let Some(found) = child.find_group_by_uuid_mut(uuid) {
                return Some(found);
            }
        }
        None
    }

    /// Find an entry by UUID in this group subtree (history items
    /// are not searched, matching KeePassXC).
    pub fn find_entry_by_uuid(&self, uuid: &Uuid) -> Option<&Entry> {
        for entry in &self.entries {
            if &entry.uuid == uuid {
                return Some(entry);
            }
        }
        for child in &self.children {
            if let Some(found) = child.find_entry_by_uuid(uuid) {
                return Some(found);
            }
        }
        None
    }

    /// Mutable variant of [`Group::find_entry_by_uuid`].
    pub fn find_entry_by_uuid_mut(&mut self, uuid: &Uuid) -> Option<&mut Entry> {
        for entry in &mut self.entries {
            if &entry.uuid == uuid {
                return Some(entry);
            }
        }
        for child in &mut self.children {
            if let Some(found) = child.find_entry_by_uuid_mut(uuid) {
                return Some(found);
            }
        }
        None
    }

    /// Total number of entries in this subtree, excluding history.
    pub fn entry_count(&self) -> usize {
        self.entries.len() + self.children.iter().map(Group::entry_count).sum::<usize>()
    }

    /// Total number of groups in this subtree, including self.
    pub fn group_count(&self) -> usize {
        1 + self.children.iter().map(Group::group_count).sum::<usize>()
    }
}

/// Outer cipher.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Cipher {
    /// AES-256-CBC with PKCS#7 padding.
    Aes256Cbc,
    /// ChaCha20 stream cipher with a 12-byte nonce.
    ChaCha20,
}

impl Cipher {
    /// Header IV length in bytes for this cipher.
    pub(crate) fn iv_len(self) -> usize {
        match self {
            Cipher::Aes256Cbc => 16,
            Cipher::ChaCha20 => 12,
        }
    }
}

/// Outer stream compression.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Compression {
    /// No compression.
    None,
    /// GZip.
    GZip,
}

/// A KDBX 4 vault.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct Vault {
    /// Database metadata.
    pub metadata: Metadata,
    /// Root group.
    pub root_group: Group,
    /// Deleted objects, in document order.
    pub deleted_objects: Vec<DeletedObject>,
    /// Outer cipher used when saving.
    pub cipher: Cipher,
    /// Compression used when saving.
    pub compression: Compression,
    /// Public custom data from the (unencrypted) header.
    pub public_custom_data: VariantMap,
    /// Unknown child elements of `<KeePassFile>`.
    pub unknown_file_elements: Vec<XmlFragment>,
    /// Unknown attributes of the `<KeePassFile>` element.
    pub unknown_file_attributes: Vec<(String, String)>,
    /// Unknown child elements of `<Root>`.
    pub unknown_root_elements: Vec<XmlFragment>,
    /// Unknown attributes of the `<Root>` element.
    pub unknown_root_attributes: Vec<(String, String)>,

    pub(crate) format_version: u32,
    pub(crate) kdf: KdfSettings,
    pub(crate) kdf_params: VariantMap,
    pub(crate) unknown_header_fields: Vec<(u8, Vec<u8>)>,
}

impl Vault {
    /// Create an empty vault with the given cipher, compression, and
    /// KDF settings. Random KDF salt/seed are generated when the
    /// settings leave them unset.
    pub fn create(cipher: Cipher, compression: Compression, mut kdf: KdfSettings) -> Result<Self> {
        kdf.fill_random()?;
        let kdf_params = kdf.to_variant_map()?;
        let root_group = Group {
            uuid: Uuid::new_v4(),
            ..Group::default()
        };
        Ok(Self {
            metadata: Metadata::default(),
            root_group,
            deleted_objects: Vec::new(),
            cipher,
            compression,
            public_custom_data: Vec::new(),
            unknown_file_elements: Vec::new(),
            unknown_file_attributes: Vec::new(),
            unknown_root_elements: Vec::new(),
            unknown_root_attributes: Vec::new(),
            format_version: 0x0004_0000,
            kdf,
            kdf_params,
            unknown_header_fields: Vec::new(),
        })
    }

    /// The KDBX format version word this vault will be written with
    /// (before any 4.1 feature upgrade applied on save).
    pub fn format_version(&self) -> u32 {
        self.format_version
    }

    /// The parsed KDF settings.
    pub fn kdf_settings(&self) -> &KdfSettings {
        &self.kdf
    }

    /// The root group.
    pub fn root_group(&self) -> &Group {
        &self.root_group
    }

    /// The root group, mutably.
    pub fn root_group_mut(&mut self) -> &mut Group {
        &mut self.root_group
    }

    /// Find an entry by UUID anywhere in the vault.
    pub fn find_entry_by_uuid(&self, uuid: &Uuid) -> Option<&Entry> {
        self.root_group.find_entry_by_uuid(uuid)
    }

    /// Find a group by UUID anywhere in the vault.
    pub fn find_group_by_uuid(&self, uuid: &Uuid) -> Option<&Group> {
        self.root_group.find_group_by_uuid(uuid)
    }

    /// Add an entry to the group identified by `group_uuid`.
    pub fn add_entry(&mut self, group_uuid: &Uuid, mut entry: Entry) -> Result<()> {
        if entry.uuid.is_nil() {
            entry.uuid = Uuid::new_v4();
        }
        if self.find_entry_by_uuid(&entry.uuid).is_some() {
            return Err(Error::Corrupt("duplicate entry UUID".to_owned()));
        }
        let group = self
            .root_group
            .find_group_by_uuid_mut(group_uuid)
            .ok_or(Error::GroupNotFound(*group_uuid))?;
        group.entries.push(entry);
        Ok(())
    }

    /// Remove an entry by UUID, recording a deleted object as
    /// KeePassXC does. Returns the removed entry.
    pub fn delete_entry(&mut self, uuid: &Uuid) -> Result<Entry> {
        fn remove_from(group: &mut Group, uuid: &Uuid) -> Option<Entry> {
            if let Some(pos) = group.entries.iter().position(|e| &e.uuid == uuid) {
                return Some(group.entries.remove(pos));
            }
            for child in &mut group.children {
                if let Some(found) = remove_from(child, uuid) {
                    return Some(found);
                }
            }
            None
        }
        let removed = remove_from(&mut self.root_group, uuid).ok_or(Error::EntryNotFound(*uuid))?;
        if !self.deleted_objects.iter().any(|d| &d.uuid == uuid) {
            self.deleted_objects.push(DeletedObject {
                uuid: *uuid,
                deletion_time: KdbxTime::now(),
                unknown_elements: Vec::new(),
                unknown_attributes: Vec::new(),
            });
        }
        Ok(removed)
    }

    /// Edit an entry in place. When the closure changes anything,
    /// the previous version is pushed to history (and history is
    /// truncated by Meta's max-items / max-size rules, exactly as
    /// KeePassXC's `beginUpdate`/`endUpdate`).
    ///
    /// Returns whether a history item was added.
    pub fn edit_entry(&mut self, uuid: &Uuid, edit: impl FnOnce(&mut Entry)) -> Result<bool> {
        let max_items = self.metadata.history_max_items;
        let max_size = self.metadata.history_max_size;
        let entry = self
            .root_group
            .find_entry_by_uuid_mut(uuid)
            .ok_or(Error::EntryNotFound(*uuid))?;
        let snapshot = entry.without_history();
        edit(entry);
        // History itself is not part of the change comparison, and
        // KeePassXC stamps new modification/access times on change,
        // so compare everything else.
        let changed = entry_without_history_differs(&snapshot, entry);
        if !changed {
            return Ok(false);
        }
        let now = KdbxTime::now();
        entry.times.last_modification_time = now;
        entry.times.last_access_time = now;
        entry.history.push(snapshot);
        truncate_history(entry, max_items, max_size);
        Ok(true)
    }
}

fn same_except_history(a: &Entry, b: &Entry) -> bool {
    let mut a = a.clone();
    let mut b = b.clone();
    a.history = Vec::new();
    b.history = Vec::new();
    a == b
}

fn entry_without_history_differs(before: &Entry, after: &Entry) -> bool {
    if same_except_history(before, after) {
        return false;
    }
    // A change to nothing but the modification/access stamps (which
    // the closure may have touched directly) still counts as a change
    // in KeePassXC only when a field was modified; stamps alone are
    // set by the modification itself. Treat stamp-only differences
    // as unchanged so a no-op edit closure does not add history.
    let mut a = before.clone();
    let mut b = after.clone();
    a.history = Vec::new();
    b.history = Vec::new();
    a.times.last_modification_time = b.times.last_modification_time;
    a.times.last_access_time = b.times.last_access_time;
    a != b
}

/// KeePassXC `Entry::truncateHistory`: keep the newest items within
/// both limits. `-1` means unlimited for each limit.
pub(crate) fn truncate_history(entry: &mut Entry, max_items: i64, max_size: i64) {
    if max_items >= 0 {
        let keep = max_items as usize;
        if entry.history.len() > keep {
            let excess = entry.history.len() - keep;
            entry.history.drain(0..excess);
        }
    }
    if max_size >= 0 {
        let mut size: i64 = 0;
        let mut index = entry.history.len();
        while index > 0 {
            index -= 1;
            if size <= max_size {
                size += entry.history[index].history_size();
            }
            if size > max_size {
                entry.history.remove(index);
            }
        }
    }
}
