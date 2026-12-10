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

//! KDBX 4 XML reading. The parser walks the document in order —
//! which matters because protected values consume the inner stream
//! sequentially — and captures every unrecognized element subtree
//! and container attribute verbatim for write-back.

use std::collections::HashMap;
use std::ops::Range;

use quick_xml::events::Event;
use quick_xml::Reader;
use uuid::Uuid;

use crate::error::{corrupt, Result};
use crate::inner::InnerStream;
use crate::key::{decode_base64_lenient, is_base64_pattern, resolve_reference};
use crate::model::{
    Attachment, AutoTypeAssociation, CustomData, CustomDataItem, CustomIcon, DeletedObject, Entry,
    EntryField, Group, Metadata, TimeInfo, TriState, XmlFragment,
};
use crate::secret::SecretString;
use crate::time::KdbxTime;

/// Maximum group nesting depth accepted from a file.
const MAX_GROUP_DEPTH: usize = 128;
/// Maximum unknown-element subtree depth accepted.
const MAX_UNKNOWN_DEPTH: usize = 512;

/// The parts of a parsed XML document.
pub(crate) struct ParsedXml {
    pub metadata: Metadata,
    pub root_group: Group,
    pub deleted_objects: Vec<DeletedObject>,
    pub unknown_file_elements: Vec<XmlFragment>,
    pub unknown_file_attributes: Vec<(String, String)>,
    pub unknown_root_elements: Vec<XmlFragment>,
    pub unknown_root_attributes: Vec<(String, String)>,
}

/// A consumed start (or empty) element tag.
struct ElemStart {
    name: String,
    attrs: Vec<(String, String)>,
    empty: bool,
    range: Range<usize>,
}

impl ElemStart {
    fn get(&self, name: &str) -> Option<&str> {
        self.attrs
            .iter()
            .find(|(k, _)| k == name)
            .map(|(_, v)| v.as_str())
    }

    fn flag_true(&self, name: &str) -> bool {
        // KeePassXC's isTrueValue: case-insensitive "true", or "1".
        self.get(name)
            .is_some_and(|v| v.eq_ignore_ascii_case("true") || v == "1")
    }
}

pub(crate) fn parse_document(
    xml: &str,
    stream: InnerStream,
    binary_pool: Vec<Vec<u8>>,
) -> Result<ParsedXml> {
    let mut parser = Parser::new(xml, stream, binary_pool);
    parser.parse()
}

struct Parser<'a> {
    reader: Reader<&'a [u8]>,
    src: &'a str,
    stream: InnerStream,
    binary_pool: Vec<Vec<u8>>,
    meta_binaries: HashMap<String, Vec<u8>>,
}

impl<'a> Parser<'a> {
    fn new(src: &'a str, stream: InnerStream, binary_pool: Vec<Vec<u8>>) -> Self {
        let mut reader = Reader::from_str(src);
        let config = reader.config_mut();
        config.trim_text_start = false;
        config.trim_text_end = false;
        config.check_end_names = true;
        Self {
            reader,
            src,
            stream,
            binary_pool,
            meta_binaries: HashMap::new(),
        }
    }

    fn next_event(&mut self) -> Result<(Event<'a>, Range<usize>)> {
        let start = self.reader.buffer_position() as usize;
        let event = self
            .reader
            .read_event()
            .map_err(|_| corrupt("malformed XML"))?;
        let end = self.reader.buffer_position() as usize;
        Ok((event, start..end))
    }

    fn elem_start(
        &self,
        e: &quick_xml::events::BytesStart<'_>,
        empty: bool,
        range: Range<usize>,
    ) -> ElemStart {
        ElemStart {
            name: local_name(e.name().as_ref()),
            attrs: collect_attributes(e),
            empty,
            range,
        }
    }

    /// Read the next child element start of the container currently
    /// being parsed. Returns `None` when the container's end tag is
    /// consumed. Text, comments, and processing instructions between
    /// elements are skipped, as KeePassXC's reader does.
    fn next_child(&mut self) -> Result<Option<ElemStart>> {
        loop {
            let (event, range) = self.next_event()?;
            match event {
                Event::Start(e) => return Ok(Some(self.elem_start(&e, false, range))),
                Event::Empty(e) => return Ok(Some(self.elem_start(&e, true, range))),
                Event::End(_) => return Ok(None),
                Event::Eof => return Err(corrupt("truncated XML")),
                _ => {}
            }
        }
    }

    /// Capture the verbatim source text of the element whose start
    /// tag was just consumed, including any subtree.
    fn capture_unknown(&mut self, start: &ElemStart, position: usize) -> Result<XmlFragment> {
        if start.empty {
            let raw = self.src.get(start.range.clone()).unwrap_or("");
            return Ok(XmlFragment::new(raw.to_owned(), position));
        }
        let mut depth: usize = 1;
        loop {
            let (event, range) = self.next_event()?;
            match event {
                Event::Start(_) => {
                    depth += 1;
                    if depth > MAX_UNKNOWN_DEPTH {
                        return Err(corrupt("XML nesting too deep"));
                    }
                }
                Event::End(_) => {
                    depth -= 1;
                    if depth == 0 {
                        let raw = self.src.get(start.range.start..range.end).unwrap_or("");
                        return Ok(XmlFragment::new(raw.to_owned(), position));
                    }
                }
                Event::Eof => return Err(corrupt("truncated XML")),
                _ => {}
            }
        }
    }

    /// Skip the element whose start tag was just consumed.
    fn skip_subtree(&mut self, start: &ElemStart) -> Result<()> {
        if start.empty {
            return Ok(());
        }
        let mut depth: usize = 1;
        loop {
            let (event, _) = self.next_event()?;
            match event {
                Event::Start(_) => {
                    depth += 1;
                    if depth > MAX_UNKNOWN_DEPTH {
                        return Err(corrupt("XML nesting too deep"));
                    }
                }
                Event::End(_) => {
                    depth -= 1;
                    if depth == 0 {
                        return Ok(());
                    }
                }
                Event::Eof => return Err(corrupt("truncated XML")),
                _ => {}
            }
        }
    }

    /// Read the character content of a leaf element whose start tag
    /// was just consumed (entity references resolved, CDATA kept).
    fn read_leaf_text(&mut self, start: &ElemStart) -> Result<String> {
        if start.empty {
            return Ok(String::new());
        }
        let mut text = String::new();
        loop {
            let (event, _) = self.next_event()?;
            match event {
                Event::Text(e) => {
                    let raw = e.xml10_content();
                    match quick_xml::escape::unescape(&raw) {
                        Ok(unescaped) => text.push_str(&unescaped),
                        Err(_) => text.push_str(&raw),
                    }
                }
                Event::CData(e) => text.push_str(&e.xml10_content()),
                Event::GeneralRef(e) => {
                    let ch = resolve_reference(&e)
                        .ok_or_else(|| corrupt("unknown XML entity reference"))?;
                    text.push(ch);
                }
                Event::End(_) => return Ok(text),
                Event::Eof => return Err(corrupt("truncated XML")),
                Event::Start(_) | Event::Empty(_) => {
                    return Err(corrupt("unexpected nested element in text value"));
                }
                _ => {}
            }
        }
    }

    /// Read a string leaf, decrypting it through the inner stream
    /// when it carries `Protected="True"`. Also reports the
    /// effective protection flag (`Protected` or `ProtectInMemory`).
    fn leaf_string(&mut self, start: &ElemStart) -> Result<(String, bool)> {
        let text = self.read_leaf_text(start)?;
        let protected_attr = start.flag_true("Protected");
        let protect_in_memory = start.flag_true("ProtectInMemory");
        let effective = protected_attr || protect_in_memory;
        if protected_attr && !text.is_empty() {
            let mut bytes = decode_base64_lenient(&text)
                .map_err(|_| corrupt("protected value is not valid base64"))?;
            self.stream.process(&mut bytes);
            Ok((String::from_utf8_lossy(&bytes).into_owned(), effective))
        } else {
            Ok((text, effective))
        }
    }

    /// Read a base64 binary leaf, decrypting when protected.
    fn leaf_binary(&mut self, start: &ElemStart) -> Result<Vec<u8>> {
        let text = self.read_leaf_text(start)?;
        if text.trim().is_empty() {
            return Ok(Vec::new());
        }
        let mut bytes = decode_base64_lenient(&text)
            .map_err(|_| corrupt("binary value is not valid base64"))?;
        if start.flag_true("Protected") && !bytes.is_empty() {
            self.stream.process(&mut bytes);
        }
        Ok(bytes)
    }

    fn leaf_uuid(&mut self, start: &ElemStart) -> Result<Uuid> {
        let bytes = self.leaf_binary(start)?;
        if bytes.len() == 16 {
            let mut arr = [0u8; 16];
            arr.copy_from_slice(&bytes);
            Ok(Uuid::from_bytes(arr))
        } else {
            // KeePassXC (non-strict) treats a malformed UUID as null.
            Ok(Uuid::nil())
        }
    }

    fn leaf_bool(&mut self, start: &ElemStart) -> Result<bool> {
        let (text, _) = self.leaf_string(start)?;
        if text.eq_ignore_ascii_case("true") {
            Ok(true)
        } else if text.eq_ignore_ascii_case("false") || text.is_empty() {
            Ok(false)
        } else {
            Err(corrupt("invalid boolean value"))
        }
    }

    fn leaf_number(&mut self, start: &ElemStart) -> Result<i64> {
        let (text, _) = self.leaf_string(start)?;
        text.trim()
            .parse::<i64>()
            .map_err(|_| corrupt("invalid number value"))
    }

    fn leaf_datetime(&mut self, start: &ElemStart) -> Result<KdbxTime> {
        let (text, _) = self.leaf_string(start)?;
        parse_kdbx_datetime(&text)
    }

    fn leaf_tristate(&mut self, start: &ElemStart) -> Result<TriState> {
        let (text, _) = self.leaf_string(start)?;
        if text.eq_ignore_ascii_case("null") {
            Ok(TriState::Inherit)
        } else if text.eq_ignore_ascii_case("true") {
            Ok(TriState::Enable)
        } else if text.eq_ignore_ascii_case("false") {
            Ok(TriState::Disable)
        } else {
            Err(corrupt("invalid tri-state value"))
        }
    }

    fn parse(&mut self) -> Result<ParsedXml> {
        // Advance to the KeePassFile start tag.
        let root_start = loop {
            let (event, range) = self.next_event()?;
            match event {
                Event::Start(e) => break self.elem_start(&e, false, range),
                Event::Empty(_) => return Err(corrupt("no root group")),
                Event::Eof => return Err(corrupt("no root group")),
                _ => {}
            }
        };
        if root_start.name != "KeePassFile" {
            return Err(corrupt("no root group"));
        }
        let mut metadata = Metadata::default();
        let mut root_group: Option<Group> = None;
        let mut deleted_objects: Vec<DeletedObject> = Vec::new();
        let mut unknown_file_elements: Vec<XmlFragment> = Vec::new();
        let mut unknown_root_elements: Vec<XmlFragment> = Vec::new();
        let unknown_file_attributes = root_start.attrs.clone();
        let mut unknown_root_attributes: Vec<(String, String)> = Vec::new();

        let mut index = 0usize;
        while let Some(child) = self.next_child()? {
            let position = index;
            index += 1;
            match child.name.as_str() {
                "Meta" => self.parse_meta(&mut metadata, &child)?,
                "Root" => {
                    if root_group.is_some() {
                        return Err(corrupt("multiple root elements"));
                    }
                    let parsed = self.parse_root(&child)?;
                    root_group = parsed.group;
                    deleted_objects = parsed.deleted_objects;
                    unknown_root_elements = parsed.unknown_elements;
                    unknown_root_attributes = parsed.unknown_attributes;
                }
                _ => {
                    let fragment = self.capture_unknown(&child, position)?;
                    unknown_file_elements.push(fragment);
                }
            }
        }
        let root_group = root_group.ok_or_else(|| corrupt("no root group"))?;
        Ok(ParsedXml {
            metadata,
            root_group,
            deleted_objects,
            unknown_file_elements,
            unknown_file_attributes,
            unknown_root_elements,
            unknown_root_attributes,
        })
    }

    fn parse_root(&mut self, start: &ElemStart) -> Result<ParsedRoot> {
        let mut parsed = ParsedRoot {
            group: None,
            deleted_objects: Vec::new(),
            unknown_elements: Vec::new(),
            unknown_attributes: start.attrs.clone(),
        };
        if start.empty {
            return Err(corrupt("no root group"));
        }
        let mut index = 0usize;
        while let Some(child) = self.next_child()? {
            let position = index;
            index += 1;
            match child.name.as_str() {
                "Group" => {
                    if parsed.group.is_some() {
                        return Err(corrupt("multiple root groups"));
                    }
                    parsed.group = Some(self.parse_group(&child, 0)?);
                }
                "DeletedObjects" => {
                    self.parse_deleted_objects(
                        &child,
                        &mut parsed.deleted_objects,
                        &mut parsed.unknown_elements,
                    )?;
                }
                _ => {
                    let fragment = self.capture_unknown(&child, position)?;
                    parsed.unknown_elements.push(fragment);
                }
            }
        }
        if parsed.group.is_none() {
            return Err(corrupt("no root group"));
        }
        Ok(parsed)
    }

    fn parse_meta(&mut self, meta: &mut Metadata, start: &ElemStart) -> Result<()> {
        meta.unknown_attributes.extend(start.attrs.iter().cloned());
        if start.empty {
            return Ok(());
        }
        let mut index = 0usize;
        while let Some(child) = self.next_child()? {
            let position = index;
            index += 1;
            match child.name.as_str() {
                "Generator" => meta.generator = self.leaf_string(&child)?.0,
                "HeaderHash" => {
                    // KDBX3-only field; consumed (and decrypted when
                    // protected) but otherwise ignored, as in KDBX4.
                    self.leaf_binary(&child)?;
                }
                "DatabaseName" => meta.name = self.leaf_string(&child)?.0,
                "DatabaseNameChanged" => meta.name_changed = self.leaf_datetime(&child)?,
                "DatabaseDescription" => meta.description = self.leaf_string(&child)?.0,
                "DatabaseDescriptionChanged" => {
                    meta.description_changed = self.leaf_datetime(&child)?;
                }
                "DefaultUserName" => meta.default_user_name = self.leaf_string(&child)?.0,
                "DefaultUserNameChanged" => {
                    meta.default_user_name_changed = self.leaf_datetime(&child)?;
                }
                "MaintenanceHistoryDays" => {
                    meta.maintenance_history_days = self.leaf_number(&child)?;
                }
                "Color" => meta.color = self.leaf_string(&child)?.0,
                "MasterKeyChanged" => meta.database_key_changed = self.leaf_datetime(&child)?,
                "MasterKeyChangeRec" => meta.master_key_change_rec = self.leaf_number(&child)?,
                "MasterKeyChangeForce" => {
                    meta.master_key_change_force = self.leaf_number(&child)?
                }
                "MemoryProtection" => self.parse_memory_protection(meta, &child)?,
                "CustomIcons" => self.parse_custom_icons(meta, &child)?,
                "RecycleBinEnabled" => meta.recycle_bin_enabled = self.leaf_bool(&child)?,
                "RecycleBinUUID" => meta.recycle_bin_uuid = self.leaf_uuid(&child)?,
                "RecycleBinChanged" => meta.recycle_bin_changed = self.leaf_datetime(&child)?,
                "EntryTemplatesGroup" => {
                    meta.entry_templates_group_uuid = self.leaf_uuid(&child)?;
                }
                "EntryTemplatesGroupChanged" => {
                    meta.entry_templates_group_changed = self.leaf_datetime(&child)?;
                }
                "LastSelectedGroup" => meta.last_selected_group_uuid = self.leaf_uuid(&child)?,
                "LastTopVisibleGroup" => {
                    meta.last_top_visible_group_uuid = self.leaf_uuid(&child)?;
                }
                "HistoryMaxItems" => {
                    let value = self.leaf_number(&child)?;
                    if value >= -1 {
                        meta.history_max_items = value;
                    }
                }
                "HistoryMaxSize" => {
                    let value = self.leaf_number(&child)?;
                    if value >= -1 {
                        meta.history_max_size = value;
                    }
                }
                "Binaries" => self.parse_meta_binaries(&child)?,
                "CustomData" => self.parse_custom_data(&mut meta.custom_data, &child)?,
                "SettingsChanged" => meta.settings_changed = self.leaf_datetime(&child)?,
                _ => {
                    let fragment = self.capture_unknown(&child, position)?;
                    meta.unknown_elements.push(fragment);
                }
            }
        }
        Ok(())
    }

    fn parse_memory_protection(&mut self, meta: &mut Metadata, start: &ElemStart) -> Result<()> {
        meta.memory_protection
            .unknown_attributes
            .extend(start.attrs.iter().cloned());
        if start.empty {
            return Ok(());
        }
        let protection = &mut meta.memory_protection;
        let mut index = 0usize;
        while let Some(child) = self.next_child()? {
            let position = index;
            index += 1;
            match child.name.as_str() {
                "ProtectTitle" => protection.protect_title = self.leaf_bool(&child)?,
                "ProtectUserName" => protection.protect_user_name = self.leaf_bool(&child)?,
                "ProtectPassword" => protection.protect_password = self.leaf_bool(&child)?,
                "ProtectURL" => protection.protect_url = self.leaf_bool(&child)?,
                "ProtectNotes" => protection.protect_notes = self.leaf_bool(&child)?,
                _ => {
                    let fragment = self.capture_unknown(&child, position)?;
                    protection.unknown_elements.push(fragment);
                }
            }
        }
        Ok(())
    }

    fn parse_custom_icons(&mut self, meta: &mut Metadata, start: &ElemStart) -> Result<()> {
        if start.empty {
            return Ok(());
        }
        let mut index = 0usize;
        while let Some(child) = self.next_child()? {
            let position = index;
            index += 1;
            if child.name == "Icon" {
                let icon = self.parse_icon(&child)?;
                meta.custom_icons.push(icon);
            } else {
                let fragment = self.capture_unknown(&child, position)?;
                meta.unknown_elements.push(fragment);
            }
        }
        Ok(())
    }

    fn parse_icon(&mut self, start: &ElemStart) -> Result<CustomIcon> {
        let mut icon = CustomIcon {
            uuid: Uuid::nil(),
            data: Vec::new(),
            name: String::new(),
            last_modified: None,
            unknown_elements: Vec::new(),
            unknown_attributes: start.attrs.clone(),
        };
        let mut uuid_set = false;
        let mut data_set = false;
        if !start.empty {
            let mut index = 0usize;
            while let Some(child) = self.next_child()? {
                let position = index;
                index += 1;
                match child.name.as_str() {
                    "UUID" => {
                        icon.uuid = self.leaf_uuid(&child)?;
                        uuid_set = !icon.uuid.is_nil();
                    }
                    "Data" => {
                        icon.data = self.leaf_binary(&child)?;
                        data_set = true;
                    }
                    "Name" => icon.name = self.leaf_string(&child)?.0,
                    "LastModificationTime" => {
                        icon.last_modified = Some(self.leaf_datetime(&child)?);
                    }
                    _ => {
                        let fragment = self.capture_unknown(&child, position)?;
                        icon.unknown_elements.push(fragment);
                    }
                }
            }
        }
        if !uuid_set || !data_set {
            return Err(corrupt("custom icon without UUID or data"));
        }
        Ok(icon)
    }

    fn parse_meta_binaries(&mut self, start: &ElemStart) -> Result<()> {
        if start.empty {
            return Ok(());
        }
        let mut index = 0usize;
        while let Some(child) = self.next_child()? {
            let position = index;
            index += 1;
            if child.name != "Binary" {
                self.capture_unknown(&child, position)?;
                continue;
            }
            let id = child.get("ID").unwrap_or("").to_owned();
            let compressed = child.flag_true("Compressed");
            let mut data = self.leaf_binary(&child)?;
            if compressed && !data.is_empty() {
                data = crate::format::decompress_gzip(&data)?;
            }
            self.meta_binaries.insert(id, data);
        }
        Ok(())
    }

    fn parse_custom_data(&mut self, target: &mut CustomData, start: &ElemStart) -> Result<()> {
        target
            .unknown_attributes
            .extend(start.attrs.iter().cloned());
        if start.empty {
            return Ok(());
        }
        let mut index = 0usize;
        while let Some(child) = self.next_child()? {
            let position = index;
            index += 1;
            if child.name == "Item" {
                let item = self.parse_custom_data_item(&child)?;
                if let Some(existing) = target.items.iter_mut().find(|i| i.key == item.key) {
                    *existing = item;
                } else {
                    target.items.push(item);
                }
            } else {
                let fragment = self.capture_unknown(&child, position)?;
                target.unknown_elements.push(fragment);
            }
        }
        Ok(())
    }

    fn parse_custom_data_item(&mut self, start: &ElemStart) -> Result<CustomDataItem> {
        let mut item = CustomDataItem {
            key: String::new(),
            value: String::new(),
            last_modified: None,
            unknown_elements: Vec::new(),
            unknown_attributes: start.attrs.clone(),
        };
        let mut key_set = false;
        let mut value_set = false;
        if !start.empty {
            let mut index = 0usize;
            while let Some(child) = self.next_child()? {
                let position = index;
                index += 1;
                match child.name.as_str() {
                    "Key" => {
                        item.key = self.leaf_string(&child)?.0;
                        key_set = true;
                    }
                    "Value" => {
                        item.value = self.leaf_string(&child)?.0;
                        value_set = true;
                    }
                    "LastModificationTime" => {
                        item.last_modified = Some(self.leaf_datetime(&child)?);
                    }
                    _ => {
                        let fragment = self.capture_unknown(&child, position)?;
                        item.unknown_elements.push(fragment);
                    }
                }
            }
        }
        if !key_set || !value_set {
            return Err(corrupt("custom data item without key or value"));
        }
        Ok(item)
    }

    fn parse_deleted_objects(
        &mut self,
        start: &ElemStart,
        objects: &mut Vec<DeletedObject>,
        root_unknowns: &mut Vec<XmlFragment>,
    ) -> Result<()> {
        if start.empty {
            return Ok(());
        }
        let mut index = 0usize;
        while let Some(child) = self.next_child()? {
            let position = index;
            index += 1;
            if child.name == "DeletedObject" {
                if let Some(object) = self.parse_deleted_object(&child)? {
                    objects.push(object);
                }
            } else {
                let fragment = self.capture_unknown(&child, position)?;
                root_unknowns.push(fragment);
            }
        }
        Ok(())
    }

    fn parse_deleted_object(&mut self, start: &ElemStart) -> Result<Option<DeletedObject>> {
        let mut object = DeletedObject {
            uuid: Uuid::nil(),
            deletion_time: KdbxTime::ZERO,
            unknown_elements: Vec::new(),
            unknown_attributes: start.attrs.clone(),
        };
        let mut uuid_set = false;
        let mut time_set = false;
        if !start.empty {
            let mut index = 0usize;
            while let Some(child) = self.next_child()? {
                let position = index;
                index += 1;
                match child.name.as_str() {
                    "UUID" => {
                        object.uuid = self.leaf_uuid(&child)?;
                        uuid_set = !object.uuid.is_nil();
                    }
                    "DeletionTime" => {
                        object.deletion_time = self.leaf_datetime(&child)?;
                        time_set = true;
                    }
                    _ => {
                        let fragment = self.capture_unknown(&child, position)?;
                        object.unknown_elements.push(fragment);
                    }
                }
            }
        }
        if uuid_set && time_set {
            Ok(Some(object))
        } else {
            Ok(None)
        }
    }

    fn parse_group(&mut self, start: &ElemStart, depth: usize) -> Result<Group> {
        if depth > MAX_GROUP_DEPTH {
            return Err(corrupt("group nesting too deep"));
        }
        let mut group = Group {
            unknown_attributes: start.attrs.clone(),
            ..Group::default()
        };
        if start.empty {
            group.uuid = Uuid::new_v4();
            return Ok(group);
        }
        let mut index = 0usize;
        while let Some(child) = self.next_child()? {
            let position = index;
            index += 1;
            match child.name.as_str() {
                "UUID" => group.uuid = self.leaf_uuid(&child)?,
                "Name" => group.name = self.leaf_string(&child)?.0,
                "Notes" => group.notes = self.leaf_string(&child)?.0,
                "Tags" => group.tags = self.leaf_string(&child)?.0,
                "IconID" => {
                    let value = self.leaf_number(&child)?;
                    group.icon_number = if value < 0 {
                        0
                    } else {
                        value.min(i64::from(i32::MAX)) as i32
                    };
                }
                "CustomIconUUID" => {
                    let uuid = self.leaf_uuid(&child)?;
                    if !uuid.is_nil() {
                        group.custom_icon_uuid = Some(uuid);
                        group.icon_number = 0;
                    }
                }
                "Times" => group.times = self.parse_times(&child)?,
                "IsExpanded" => group.is_expanded = self.leaf_bool(&child)?,
                "DefaultAutoTypeSequence" => {
                    group.default_auto_type_sequence = self.leaf_string(&child)?.0;
                }
                "EnableAutoType" => group.auto_type_enabled = self.leaf_tristate(&child)?,
                "EnableSearching" => group.searching_enabled = self.leaf_tristate(&child)?,
                "LastTopVisibleEntry" => {
                    group.last_top_visible_entry = self.leaf_uuid(&child)?;
                }
                "Group" => {
                    let child_group = self.parse_group(&child, depth + 1)?;
                    group.children.push(child_group);
                }
                "Entry" => {
                    let entry = self.parse_entry(&child, false)?;
                    group.entries.push(entry);
                }
                "CustomData" => self.parse_custom_data(&mut group.custom_data, &child)?,
                "PreviousParentGroup" => {
                    let uuid = self.leaf_uuid(&child)?;
                    group.previous_parent_group = if uuid.is_nil() { None } else { Some(uuid) };
                }
                _ => {
                    let fragment = self.capture_unknown(&child, position)?;
                    group.unknown_elements.push(fragment);
                }
            }
        }
        if group.uuid.is_nil() {
            group.uuid = Uuid::new_v4();
        }
        Ok(group)
    }

    fn parse_times(&mut self, start: &ElemStart) -> Result<TimeInfo> {
        let mut times = TimeInfo {
            unknown_attributes: start.attrs.clone(),
            ..TimeInfo::default()
        };
        if start.empty {
            return Ok(times);
        }
        let mut index = 0usize;
        while let Some(child) = self.next_child()? {
            let position = index;
            index += 1;
            match child.name.as_str() {
                "LastModificationTime" => {
                    times.last_modification_time = self.leaf_datetime(&child)?;
                }
                "CreationTime" => times.creation_time = self.leaf_datetime(&child)?,
                "LastAccessTime" => times.last_access_time = self.leaf_datetime(&child)?,
                "ExpiryTime" => times.expiry_time = self.leaf_datetime(&child)?,
                "Expires" => times.expires = self.leaf_bool(&child)?,
                "UsageCount" => times.usage_count = self.leaf_number(&child)?,
                "LocationChanged" => times.location_changed = self.leaf_datetime(&child)?,
                _ => {
                    let fragment = self.capture_unknown(&child, position)?;
                    times.unknown_elements.push(fragment);
                }
            }
        }
        Ok(times)
    }

    fn parse_entry(&mut self, start: &ElemStart, history: bool) -> Result<Entry> {
        let mut entry = Entry {
            unknown_attributes: start.attrs.clone(),
            ..Entry::default()
        };
        let mut history_items: Vec<Entry> = Vec::new();
        if !start.empty {
            let mut index = 0usize;
            while let Some(child) = self.next_child()? {
                let position = index;
                index += 1;
                match child.name.as_str() {
                    "UUID" => entry.uuid = self.leaf_uuid(&child)?,
                    "IconID" => {
                        let value = self.leaf_number(&child)?;
                        entry.icon_number = if value < 0 {
                            0
                        } else {
                            value.min(i64::from(i32::MAX)) as i32
                        };
                    }
                    "CustomIconUUID" => {
                        let uuid = self.leaf_uuid(&child)?;
                        if !uuid.is_nil() {
                            entry.custom_icon_uuid = Some(uuid);
                            entry.icon_number = 0;
                        }
                    }
                    "ForegroundColor" => entry.foreground_color = self.leaf_string(&child)?.0,
                    "BackgroundColor" => entry.background_color = self.leaf_string(&child)?.0,
                    "OverrideURL" => entry.override_url = self.leaf_string(&child)?.0,
                    "Tags" => entry.tags = self.leaf_string(&child)?.0,
                    "Times" => entry.times = self.parse_times(&child)?,
                    "String" => self.parse_entry_string(&mut entry, &child)?,
                    "QualityCheck" => {
                        entry.exclude_from_reports = !self.leaf_bool(&child)?;
                    }
                    "Binary" => self.parse_entry_binary(&mut entry, &child)?,
                    "AutoType" => self.parse_auto_type(&mut entry, &child)?,
                    "History" => {
                        if history {
                            return Err(corrupt("history element inside history entry"));
                        }
                        self.parse_history(&mut entry, &child, &mut history_items)?;
                    }
                    "CustomData" => {
                        self.parse_custom_data(&mut entry.custom_data, &child)?;
                        // KeePassXC upgrades the pre-4.1 legacy flag.
                        if let Some(pos) = entry
                            .custom_data
                            .items
                            .iter()
                            .position(|item| item.key == "KnownBad")
                        {
                            let item = entry.custom_data.items.remove(pos);
                            entry.exclude_from_reports = item.value == "true";
                        }
                    }
                    "PreviousParentGroup" => {
                        let uuid = self.leaf_uuid(&child)?;
                        entry.previous_parent_group = if uuid.is_nil() { None } else { Some(uuid) };
                    }
                    _ => {
                        let fragment = self.capture_unknown(&child, position)?;
                        entry.unknown_elements.push(fragment);
                    }
                }
            }
        }
        if entry.uuid.is_nil() {
            entry.uuid = Uuid::new_v4();
        }
        for item in &mut history_items {
            if item.uuid != entry.uuid {
                item.uuid = entry.uuid;
            }
        }
        entry.history = history_items;
        Ok(entry)
    }

    fn parse_history(
        &mut self,
        entry: &mut Entry,
        start: &ElemStart,
        history_items: &mut Vec<Entry>,
    ) -> Result<()> {
        if start.empty {
            return Ok(());
        }
        let mut index = 0usize;
        while let Some(child) = self.next_child()? {
            let position = index;
            index += 1;
            if child.name == "Entry" {
                let item = self.parse_entry(&child, true)?;
                history_items.push(item);
            } else {
                let fragment = self.capture_unknown(&child, position)?;
                entry.unknown_elements.push(fragment);
            }
        }
        Ok(())
    }

    fn parse_entry_string(&mut self, entry: &mut Entry, start: &ElemStart) -> Result<()> {
        let mut field = EntryField {
            key: String::new(),
            value: SecretString::default(),
            protected: false,
            unknown_attributes: start.attrs.clone(),
            unknown_elements: Vec::new(),
        };
        let mut key_set = false;
        let mut value_set = false;
        if !start.empty {
            let mut index = 0usize;
            while let Some(child) = self.next_child()? {
                let position = index;
                index += 1;
                match child.name.as_str() {
                    "Key" => {
                        field.key = self.leaf_string(&child)?.0;
                        key_set = true;
                    }
                    "Value" => {
                        for (name, value) in &child.attrs {
                            if name != "Protected" && name != "ProtectInMemory" {
                                field.unknown_attributes.push((name.clone(), value.clone()));
                            }
                        }
                        let (value, effective) = self.leaf_string(&child)?;
                        field.value = SecretString::new(value);
                        field.protected = effective;
                        value_set = true;
                    }
                    _ => {
                        let fragment = self.capture_unknown(&child, position)?;
                        field.unknown_elements.push(fragment);
                    }
                }
            }
        }
        if !key_set || !value_set {
            return Err(corrupt("entry string without key or value"));
        }
        if let Some(existing) = entry.fields.iter().find(|f| f.key == field.key) {
            if !existing.value.is_empty() {
                return Err(corrupt("duplicate entry attribute"));
            }
            let slot = entry
                .fields
                .iter_mut()
                .find(|f| f.key == field.key)
                .ok_or_else(|| corrupt("duplicate entry attribute"))?;
            *slot = field;
        } else {
            entry.fields.push(field);
        }
        Ok(())
    }

    fn parse_entry_binary(&mut self, entry: &mut Entry, start: &ElemStart) -> Result<()> {
        let mut attachment = Attachment {
            key: String::new(),
            data: Vec::new(),
            unknown_attributes: start.attrs.clone(),
            unknown_elements: Vec::new(),
        };
        let mut key_set = false;
        let mut value_set = false;
        let mut pool_ref: Option<String> = None;
        let mut inline_data: Vec<u8> = Vec::new();
        if !start.empty {
            let mut index = 0usize;
            while let Some(child) = self.next_child()? {
                let position = index;
                index += 1;
                match child.name.as_str() {
                    "Key" => {
                        attachment.key = self.leaf_string(&child)?.0;
                        key_set = true;
                    }
                    "Value" => {
                        for (name, value) in &child.attrs {
                            if name != "Ref" && name != "Protected" {
                                attachment
                                    .unknown_attributes
                                    .push((name.clone(), value.clone()));
                            }
                        }
                        if let Some(reference) = child.get("Ref") {
                            pool_ref = Some(reference.to_owned());
                            self.skip_subtree(&child)?;
                        } else {
                            inline_data = self.leaf_binary(&child)?;
                        }
                        value_set = true;
                    }
                    _ => {
                        let fragment = self.capture_unknown(&child, position)?;
                        attachment.unknown_elements.push(fragment);
                    }
                }
            }
        }
        if !key_set || !value_set {
            return Err(corrupt("entry binary without key or value"));
        }
        attachment.data = match &pool_ref {
            Some(reference) => {
                if let Some(data) = self.meta_binaries.get(reference) {
                    data.clone()
                } else if let Ok(idx) = reference.parse::<usize>() {
                    self.binary_pool.get(idx).cloned().unwrap_or_default()
                } else {
                    Vec::new()
                }
            }
            None => inline_data,
        };
        // KeePassXC renames a duplicate attachment whose bytes differ
        // from the existing one rather than losing either.
        if let Some(existing) = entry.attachments.iter().find(|a| a.key == attachment.key) {
            if existing.data != attachment.data {
                let prefix: String = Uuid::new_v4()
                    .simple()
                    .to_string()
                    .chars()
                    .take(8)
                    .collect();
                attachment.key = format!("{prefix}_{}", attachment.key);
            } else {
                return Ok(());
            }
        }
        entry.attachments.push(attachment);
        Ok(())
    }

    fn parse_auto_type(&mut self, entry: &mut Entry, start: &ElemStart) -> Result<()> {
        entry
            .auto_type
            .unknown_attributes
            .extend(start.attrs.iter().cloned());
        if start.empty {
            return Ok(());
        }
        let mut index = 0usize;
        while let Some(child) = self.next_child()? {
            let position = index;
            index += 1;
            match child.name.as_str() {
                "Enabled" => entry.auto_type.enabled = self.leaf_bool(&child)?,
                "DataTransferObfuscation" => {
                    entry.auto_type.obfuscation = self.leaf_number(&child)?;
                }
                "DefaultSequence" => {
                    entry.auto_type.default_sequence = self.leaf_string(&child)?.0;
                }
                "Association" => {
                    let association = self.parse_association(&child)?;
                    entry.auto_type.associations.push(association);
                }
                _ => {
                    let fragment = self.capture_unknown(&child, position)?;
                    entry.auto_type.unknown_elements.push(fragment);
                }
            }
        }
        Ok(())
    }

    fn parse_association(&mut self, start: &ElemStart) -> Result<AutoTypeAssociation> {
        let mut association = AutoTypeAssociation {
            window: String::new(),
            sequence: String::new(),
            unknown_elements: Vec::new(),
            unknown_attributes: start.attrs.clone(),
        };
        let mut window_set = false;
        let mut sequence_set = false;
        if !start.empty {
            let mut index = 0usize;
            while let Some(child) = self.next_child()? {
                let position = index;
                index += 1;
                match child.name.as_str() {
                    "Window" => {
                        association.window = self.leaf_string(&child)?.0;
                        window_set = true;
                    }
                    "KeystrokeSequence" => {
                        association.sequence = self.leaf_string(&child)?.0;
                        sequence_set = true;
                    }
                    _ => {
                        let fragment = self.capture_unknown(&child, position)?;
                        association.unknown_elements.push(fragment);
                    }
                }
            }
        }
        if !window_set || !sequence_set {
            return Err(corrupt("auto-type association without window or sequence"));
        }
        Ok(association)
    }
}

struct ParsedRoot {
    group: Option<Group>,
    deleted_objects: Vec<DeletedObject>,
    unknown_elements: Vec<XmlFragment>,
    unknown_attributes: Vec<(String, String)>,
}

fn local_name(qname: &str) -> String {
    match qname.split_once(':') {
        Some((_, tail)) => tail.to_owned(),
        None => qname.to_owned(),
    }
}

fn collect_attributes(e: &quick_xml::events::BytesStart<'_>) -> Vec<(String, String)> {
    let mut attrs = Vec::new();
    for attr in e.attributes() {
        match attr {
            Ok(attr) => {
                let name = local_name(attr.key.as_ref());
                let value = match attr.normalized_value(quick_xml::XmlVersion::Implicit1_0) {
                    Ok(value) => value.into_owned(),
                    Err(_) => attr.value.into_owned(),
                };
                attrs.push((name, value));
            }
            Err(_) => {
                // collect_attributes is infallible by signature; a
                // malformed attribute list surfaces as an XML error
                // at the next read. Keep what we have.
            }
        }
    }
    attrs
}

/// Parse a KDBX4 base64 datetime, falling back to ISO-8601 (the
/// KDBX3 form and KeePassXC's non-base64 path).
fn parse_kdbx_datetime(text: &str) -> Result<KdbxTime> {
    if text.is_empty() {
        return Ok(KdbxTime::ZERO);
    }
    if is_base64_pattern(text) {
        if let Ok(decoded) = decode_base64_lenient(text) {
            let mut bytes = [0u8; 8];
            let take = decoded.len().min(8);
            bytes[..take].copy_from_slice(&decoded[..take]);
            let secs = u64::from_le_bytes(bytes);
            return i64::try_from(secs)
                .map(KdbxTime::new)
                .map_err(|_| corrupt("datetime out of range"));
        }
    }
    KdbxTime::from_iso8601(text).ok_or_else(|| corrupt("invalid datetime value"))
}
