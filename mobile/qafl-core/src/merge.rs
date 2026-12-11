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

//! Vault merge with KeePassXC's `Merger` semantics.
//!
//! [`Vault::merge_from`] merges a *source* vault into `self` (the
//! *target*), step by step as KeePassXC 2.7's `Merger::merge` does:
//!
//! 1. Groups and entries, recursively from the source root. A
//!    missing entry or group is added; an existing one moves when the
//!    source moved it later (`LocationChanged`); for an entry present
//!    on both sides the newer modification time wins and the two
//!    histories are merged (the losing version becomes a history
//!    item, so nothing is lost); a newer group takes the source name,
//!    notes, icon and expiry.
//! 2. Deletions, only in [`MergeMode::Synchronize`]: an item deleted
//!    on either side is removed unless it changed after the deletion,
//!    and an emptied group goes only when nothing inside it survives.
//! 3. Metadata: missing custom icons are added, and the database
//!    custom data follows the newer side.
//!
//! [`MergeMode::KeepNewer`] is the mode `keepassxc-cli merge` and the
//! desktop "Merge from database" use (a group's merge mode falls back
//! to `KeepNewer` at the root). CI compares this crate's result with
//! `keepassxc-cli merge` on a corpus of paired vaults, by content.
//! [`MergeMode::Synchronize`] is the mode KeePassXC uses to sync a
//! shared copy (KeeShare); the phone's save pipeline uses it so that
//! a deletion on one device is honoured on the other.

use std::collections::{BTreeMap, HashMap, HashSet};

use uuid::Uuid;

use crate::model::{CustomData, DeletedObject, Entry, Group, Vault};
use crate::time::KdbxTime;

/// Database custom data key KeePassXC stamps on every change.
pub const CUSTOM_DATA_LAST_MODIFIED: &str = "_LAST_MODIFIED";
/// Custom data key prefix KeePassXC never removes in a merge.
const CUSTOM_DATA_BROWSER_PREFIX: &str = "KPXC_BROWSER_";
/// Custom data key KeePassXC never removes in a merge.
const CUSTOM_DATA_CREATED: &str = "_CREATED";

/// How deletions are treated. Entry and group changes merge the same
/// way in both modes.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub enum MergeMode {
    /// KeePassXC's default (`keepassxc-cli merge`, desktop merge):
    /// newer changes win, histories are merged, deletions are not
    /// applied, so an item deleted on one side comes back from the
    /// other.
    #[default]
    KeepNewer,
    /// KeePassXC's `Synchronize`: as `KeepNewer`, and deletions
    /// recorded on either side are applied unless the item changed
    /// after it was deleted.
    Synchronize,
}

/// What a merge changed. Counts only; no titles or values, so it is
/// safe to log.
#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct MergeSummary {
    /// Entries and groups added from the source.
    pub added: usize,
    /// Entries and groups whose content or history changed.
    pub modified: usize,
    /// Entries and groups moved to another group.
    pub moved: usize,
    /// Entries and groups removed by a deletion record.
    pub deleted: usize,
    /// Metadata changes (custom icons, custom data, deletion records).
    pub metadata: usize,
}

impl MergeSummary {
    /// Whether the merge changed the target at all.
    pub fn changed(&self) -> bool {
        self.added + self.modified + self.moved + self.deleted + self.metadata > 0
    }
}

impl Vault {
    /// Merge `source` into this vault with KeePassXC's merge rules
    /// (see the module documentation). Returns what changed.
    pub fn merge_from(&mut self, source: &Vault, mode: MergeMode) -> MergeSummary {
        let mut merger = Merger::new(self, mode);
        let source_root = &source.root_group;
        let target_root = merger.target.root_group.uuid;
        merger.merge_group(source_root, target_root);
        if mode == MergeMode::Synchronize {
            merger.merge_deletions(source);
        }
        merger.merge_metadata(source);
        merger.summary
    }
}

struct Merger<'a> {
    target: &'a mut Vault,
    /// Entry UUID to the UUID of the group holding it.
    entry_parent: HashMap<Uuid, Uuid>,
    /// Group UUID to its parent group UUID (`None` for the root).
    group_parent: HashMap<Uuid, Option<Uuid>>,
    /// Items this merge added, so that a deletion applied to one of
    /// them cancels out instead of counting as two changes.
    added_now: HashSet<Uuid>,
    mode: MergeMode,
    summary: MergeSummary,
}

impl<'a> Merger<'a> {
    fn new(target: &'a mut Vault, mode: MergeMode) -> Self {
        let mut entry_parent = HashMap::new();
        let mut group_parent = HashMap::new();
        index_group(
            &target.root_group,
            None,
            &mut entry_parent,
            &mut group_parent,
        );
        Self {
            target,
            entry_parent,
            group_parent,
            added_now: HashSet::new(),
            mode,
            summary: MergeSummary::default(),
        }
    }

    fn history_limits(&self) -> (i64, i64) {
        (
            self.target.metadata.history_max_items,
            self.target.metadata.history_max_size,
        )
    }

    fn group_mut(&mut self, uuid: &Uuid) -> &mut Group {
        self.target
            .root_group
            .find_group_by_uuid_mut(uuid)
            .expect("merge index out of sync with the group tree")
    }

    fn group(&self, uuid: &Uuid) -> &Group {
        self.target
            .root_group
            .find_group_by_uuid(uuid)
            .expect("merge index out of sync with the group tree")
    }

    fn entry_in<'g>(group: &'g Group, uuid: &Uuid) -> &'g Entry {
        group
            .entries
            .iter()
            .find(|entry| &entry.uuid == uuid)
            .expect("merge index out of sync with the entries")
    }

    fn take_entry(&mut self, group_uuid: &Uuid, uuid: &Uuid) -> Entry {
        let group = self.group_mut(group_uuid);
        let position = group
            .entries
            .iter()
            .position(|entry| &entry.uuid == uuid)
            .expect("merge index out of sync with the entries");
        group.entries.remove(position)
    }

    /// `Merger::mergeGroup`.
    fn merge_group(&mut self, source_group: &Group, target_group: Uuid) {
        for source_entry in &source_group.entries {
            match self.entry_parent.get(&source_entry.uuid).copied() {
                None => {
                    // A clone with history, appended to the target group.
                    self.group_mut(&target_group)
                        .entries
                        .push(source_entry.clone());
                    self.entry_parent.insert(source_entry.uuid, target_group);
                    self.added_now.insert(source_entry.uuid);
                    self.summary.added += 1;
                }
                Some(parent) => {
                    let mut current = parent;
                    let target_location = Self::entry_in(self.group(&parent), &source_entry.uuid)
                        .times
                        .location_changed;
                    if target_location < source_entry.times.location_changed
                        && parent != target_group
                    {
                        // Entry::setGroup with trackPrevious: the old group
                        // becomes the previous parent; LocationChanged is
                        // not stamped (time info updates are off).
                        let mut entry = self.take_entry(&parent, &source_entry.uuid);
                        entry.previous_parent_group = Some(parent);
                        self.group_mut(&target_group).entries.push(entry);
                        self.entry_parent.insert(source_entry.uuid, target_group);
                        self.summary.moved += 1;
                        current = target_group;
                    }
                    self.resolve_entry_conflict(source_entry, current);
                }
            }
        }

        for source_child in &source_group.children {
            if let Some(parent) = self.group_parent.get(&source_child.uuid).copied() {
                let target_location = self.group(&source_child.uuid).times.location_changed;
                if target_location < source_child.times.location_changed
                    && parent != Some(target_group)
                    && !self.is_same_or_descendant(&target_group, &source_child.uuid)
                {
                    self.move_group(&source_child.uuid, parent, target_group);
                    let moved = self.group_mut(&source_child.uuid);
                    moved.times.location_changed = source_child.times.location_changed;
                    self.summary.moved += 1;
                }
                self.resolve_group_conflict(source_child);
            } else {
                let mut clone = shallow_group_clone(source_child);
                clone.times.location_changed = source_child.times.location_changed;
                self.group_mut(&target_group).children.push(clone);
                self.group_parent
                    .insert(source_child.uuid, Some(target_group));
                self.added_now.insert(source_child.uuid);
                self.summary.added += 1;
            }
            self.merge_group(source_child, source_child.uuid);
        }
    }

    /// Whether `group` is `ancestor` or lies below it. Moving a group
    /// into its own subtree would make a cycle; KeePassXC asserts on
    /// it, this merge skips that move instead.
    fn is_same_or_descendant(&self, group: &Uuid, ancestor: &Uuid) -> bool {
        let mut cursor = Some(*group);
        while let Some(uuid) = cursor {
            if &uuid == ancestor {
                return true;
            }
            cursor = self.group_parent.get(&uuid).copied().flatten();
        }
        false
    }

    /// `Group::setParent` within the database, appending at the end
    /// and recording the previous parent.
    fn move_group(&mut self, uuid: &Uuid, from: Option<Uuid>, to: Uuid) {
        let Some(from) = from else {
            return; // The root group never moves.
        };
        let parent = self.group_mut(&from);
        let position = parent
            .children
            .iter()
            .position(|child| &child.uuid == uuid)
            .expect("merge index out of sync with the group tree");
        let mut group = parent.children.remove(position);
        group.previous_parent_group = Some(from);
        self.group_mut(&to).children.push(group);
        self.group_parent.insert(*uuid, Some(to));
    }

    /// `Merger::resolveGroupConflict`.
    fn resolve_group_conflict(&mut self, source: &Group) {
        let target = self.group_mut(&source.uuid);
        if target.times.last_modification_time >= source.times.last_modification_time {
            return;
        }
        target.name = source.name.clone();
        target.notes = source.notes.clone();
        if source.icon_number == 0 {
            // Group::setIcon(QUuid): a null UUID changes nothing.
            if let Some(icon) = source.custom_icon_uuid {
                if target.custom_icon_uuid != Some(icon) {
                    target.custom_icon_uuid = Some(icon);
                    target.icon_number = 0;
                }
            }
        } else if source.icon_number >= 0
            && (target.icon_number != source.icon_number || target.custom_icon_uuid.is_some())
        {
            target.icon_number = source.icon_number;
            target.custom_icon_uuid = None;
        }
        // Only the expiry time is copied, not the "expires" flag.
        target.times.expiry_time = source.times.expiry_time;
        target.times.last_modification_time = source.times.last_modification_time;
        self.summary.modified += 1;
    }

    /// `Merger::resolveEntryConflict_MergeHistories`.
    fn resolve_entry_conflict(&mut self, source: &Entry, group_uuid: Uuid) {
        let (max_items, max_size) = self.history_limits();
        let strict = self.mode == MergeMode::KeepNewer;
        let target_time = Self::entry_in(self.group(&group_uuid), &source.uuid)
            .times
            .last_modification_time;
        if target_time < source.times.last_modification_time {
            // The newer source goes on top; the local version and its
            // history are merged into the clone's history.
            let old = self.take_entry(&group_uuid, &source.uuid);
            let mut clone = source.clone();
            merge_history(&old, &mut clone, max_items, max_size, strict);
            self.group_mut(&group_uuid).entries.push(clone);
            self.summary.modified += 1;
        } else {
            let group = self.group_mut(&group_uuid);
            let target = group
                .entries
                .iter_mut()
                .find(|entry| entry.uuid == source.uuid)
                .expect("merge index out of sync with the entries");
            if merge_history(source, target, max_items, max_size, strict) {
                self.summary.modified += 1;
            }
        }
    }

    /// `Merger::mergeDeletions` (Synchronize only).
    fn merge_deletions(&mut self, source: &Vault) {
        let mut merged: HashMap<Uuid, DeletedObject> = HashMap::new();
        let mut deletions: Vec<DeletedObject> = Vec::new();
        let mut entries: Vec<Uuid> = Vec::new();
        let mut groups: Vec<Uuid> = Vec::new();
        let root = self.target.root_group.uuid;

        let all: Vec<DeletedObject> = self
            .target
            .deleted_objects
            .iter()
            .chain(source.deleted_objects.iter())
            .cloned()
            .collect();
        for object in all {
            if let Some(existing) = merged.get_mut(&object.uuid) {
                // The earliest deletion time wins.
                if existing.deletion_time > object.deletion_time {
                    *existing = object;
                }
                continue;
            }
            merged.insert(object.uuid, object.clone());
            if self.entry_parent.contains_key(&object.uuid) {
                entries.push(object.uuid);
            } else if self.group_parent.contains_key(&object.uuid) && object.uuid != root {
                groups.push(object.uuid);
            } else {
                deletions.push(object);
            }
        }

        for uuid in entries {
            let object = merged[&uuid].clone();
            let parent = self.entry_parent[&uuid];
            let modified = Self::entry_in(self.group(&parent), &uuid)
                .times
                .last_modification_time;
            if modified > object.deletion_time {
                continue; // Changed after it was deleted: keep it.
            }
            self.take_entry(&parent, &uuid);
            self.entry_parent.remove(&uuid);
            deletions.push(object);
            self.count_deletion(&uuid);
        }

        let mut queue: std::collections::VecDeque<Uuid> = groups.into_iter().collect();
        while let Some(uuid) = queue.pop_front() {
            let group = self.group(&uuid);
            if group
                .children
                .iter()
                .any(|child| queue.contains(&child.uuid))
            {
                // Finish the children first.
                queue.push_back(uuid);
                continue;
            }
            let object = merged[&uuid].clone();
            if group.times.last_modification_time > object.deletion_time {
                continue;
            }
            if !group.entries.is_empty() || !group.children.is_empty() {
                continue; // It still holds content that was not deleted.
            }
            let parent = self.group_parent[&uuid].expect("only the root has no parent");
            let parent_group = self.group_mut(&parent);
            parent_group.children.retain(|child| child.uuid != uuid);
            self.group_parent.remove(&uuid);
            deletions.push(object);
            self.count_deletion(&uuid);
        }

        if deletions != self.target.deleted_objects {
            self.target.deleted_objects = deletions;
            self.summary.metadata += 1;
        }
    }

    fn count_deletion(&mut self, uuid: &Uuid) {
        if self.added_now.remove(uuid) {
            self.summary.added -= 1; // Added from one side, deleted by the other.
        } else {
            self.summary.deleted += 1;
        }
    }

    /// `Merger::mergeMetadata`.
    fn merge_metadata(&mut self, source: &Vault) {
        let target_meta = &mut self.target.metadata;
        for icon in &source.metadata.custom_icons {
            if !target_meta.custom_icons.iter().any(|t| t.uuid == icon.uuid) {
                target_meta.custom_icons.push(icon.clone());
                self.summary.metadata += 1;
            }
        }

        let target_data = &mut target_meta.custom_data;
        let source_data = &source.metadata.custom_data;
        let target_time = custom_data_last_modified(target_data);
        let source_time = custom_data_last_modified(source_data);
        let source_is_newer = matches!((target_time, source_time), (Some(t), Some(s)) if t < s);
        if !(target_data.is_empty() || source_is_newer) {
            return;
        }
        let now = KdbxTime::now();
        let mut changed = false;
        let target_keys: Vec<String> = target_data.items.iter().map(|i| i.key.clone()).collect();
        for key in target_keys {
            if key == CUSTOM_DATA_LAST_MODIFIED {
                continue; // Restamped below.
            }
            if source_data.get(&key).is_none() && !is_protected_custom_data(&key) {
                target_data.items.retain(|item| item.key != key);
                changed = true;
            }
        }
        for item in &source_data.items {
            if item.key == CUSTOM_DATA_LAST_MODIFIED {
                continue;
            }
            if target_data.get(&item.key) != Some(item.value.as_str()) {
                target_data.set(item.key.clone(), item.value.clone());
                if let Some(set) = target_data.items.iter_mut().find(|i| i.key == item.key) {
                    set.last_modified = Some(now);
                }
                changed = true;
            }
        }
        if changed {
            stamp_custom_data(target_data, now);
            self.summary.metadata += 1;
        }
    }
}

fn index_group(
    group: &Group,
    parent: Option<Uuid>,
    entry_parent: &mut HashMap<Uuid, Uuid>,
    group_parent: &mut HashMap<Uuid, Option<Uuid>>,
) {
    group_parent.insert(group.uuid, parent);
    for entry in &group.entries {
        entry_parent.insert(entry.uuid, group.uuid);
    }
    for child in &group.children {
        index_group(child, Some(group.uuid), entry_parent, group_parent);
    }
}

/// `Group::clone(CloneNoFlags, CloneNoFlags)`: the group's own data
/// and custom data, no entries, no child groups, and no last visible
/// entry (KeePassXC keeps that as a pointer, outside the copied data).
fn shallow_group_clone(group: &Group) -> Group {
    let mut clone = group.clone();
    clone.entries = Vec::new();
    clone.children = Vec::new();
    clone.last_top_visible_entry = Uuid::nil();
    clone
}

fn is_protected_custom_data(key: &str) -> bool {
    key.starts_with(CUSTOM_DATA_BROWSER_PREFIX) || key.starts_with(CUSTOM_DATA_CREATED)
}

/// `CustomData::lastModified`: the `_LAST_MODIFIED` value when present
/// and readable, otherwise the newest per-item time.
pub(crate) fn custom_data_last_modified(data: &CustomData) -> Option<KdbxTime> {
    if let Some(text) = data.get(CUSTOM_DATA_LAST_MODIFIED) {
        return parse_qt_text_date(text);
    }
    data.items
        .iter()
        .filter_map(|item| item.last_modified)
        .max()
}

/// `CustomData::updateLastModified`: stamp `_LAST_MODIFIED`, or drop
/// it when it would be the only item.
pub(crate) fn stamp_custom_data(data: &mut CustomData, now: KdbxTime) {
    let only_stamp = data
        .items
        .iter()
        .all(|item| item.key == CUSTOM_DATA_LAST_MODIFIED);
    if only_stamp {
        data.items
            .retain(|item| item.key != CUSTOM_DATA_LAST_MODIFIED);
        return;
    }
    data.set(CUSTOM_DATA_LAST_MODIFIED, format_qt_text_date(now));
}

const WEEKDAYS: [&str; 7] = ["Mon", "Tue", "Wed", "Thu", "Fri", "Sat", "Sun"];
const MONTHS: [&str; 12] = [
    "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec",
];

/// Qt's `QDateTime::toString()` (`Qt::TextDate`) for a UTC time, the
/// form KeePassXC stores in `_LAST_MODIFIED`:
/// `Thu Dec 11 11:54:14 2026 GMT`.
pub(crate) fn format_qt_text_date(time: KdbxTime) -> String {
    let iso = time.to_iso8601(); // YYYY-MM-DDTHH:MM:SSZ
    let year: i64 = iso[0..4].parse().unwrap_or(1);
    let month: usize = iso[5..7].parse().unwrap_or(1);
    let day: u32 = iso[8..10].parse().unwrap_or(1);
    // 0001-01-01 was a Monday.
    let weekday = (time.seconds().div_euclid(86_400)).rem_euclid(7) as usize;
    format!(
        "{} {} {} {} {} GMT",
        WEEKDAYS[weekday],
        MONTHS[month.clamp(1, 12) - 1],
        day,
        &iso[11..19],
        year
    )
}

/// Parse `Qt::TextDate` as written by [`format_qt_text_date`] (the
/// weekday is ignored; a trailing zone other than GMT/UTC is treated
/// as UTC, which only affects ordering by at most a day).
pub(crate) fn parse_qt_text_date(text: &str) -> Option<KdbxTime> {
    let parts: Vec<&str> = text.split_whitespace().collect();
    if parts.len() < 5 {
        return None;
    }
    let month = MONTHS.iter().position(|m| *m == parts[1])? + 1;
    let day: u32 = parts[2].parse().ok()?;
    let time = parts[3];
    let year: i64 = parts[4].parse().ok()?;
    if !(1..=9999).contains(&year) || time.len() != 8 {
        return None;
    }
    KdbxTime::from_iso8601(&format!("{year:04}-{month:02}-{day:02}T{time}Z"))
}

/// `Merger::mergeHistory`: merge `source`'s versions into `target`'s
/// history. Returns whether the target's history changed.
///
/// With `strict`, KeePassXC's change check is kept exactly, including
/// its quirk that an unlimited history (`-1`) is never updated, which
/// drops the losing version. Without it (the `Synchronize` mode the
/// phone saves with), every version is compared, so no version is
/// lost when the history is unlimited.
fn merge_history(
    source: &Entry,
    target: &mut Entry,
    max_items: i64,
    max_size: i64,
    strict: bool,
) -> bool {
    let source_time = source.times.last_modification_time;
    let target_time = target.times.last_modification_time;
    let prefer_local = source_time < target_time;
    let prefer_remote = source_time > target_time;

    let mut merged: BTreeMap<KdbxTime, Entry> = BTreeMap::new();
    for item in &target.history {
        merged.insert(item.times.last_modification_time, item.without_history());
    }
    for item in &source.history {
        let time = item.times.last_modification_time;
        if prefer_remote {
            merged.remove(&time);
        }
        merged.entry(time).or_insert_with(|| item.without_history());
    }
    if target_time < source_time {
        if prefer_local {
            merged.remove(&target_time);
        }
        merged
            .entry(target_time)
            .or_insert_with(|| target.without_history());
    } else if target_time > source_time {
        merged
            .entry(source_time)
            .or_insert_with(|| source.without_history());
    }

    let updated: Vec<Entry> = merged.into_values().collect();
    // KeePassXC compares the newest `max_items - 1` versions (its loop
    // starts one past the end), and never when the limit is 0 or -1.
    let mut changed = false;
    let compared = if strict {
        max_items.max(0) as usize
    } else if max_items < 0 {
        // Unlimited: compare every version (one past the end, as below).
        target.history.len().max(updated.len()) + 1
    } else {
        max_items as usize
    };
    if compared > 0 {
        let old = &target.history;
        for i in 0..compared {
            let old_item = (i >= 1 && i <= old.len()).then(|| &old[old.len() - i]);
            let new_item = (i >= 1 && i <= updated.len()).then(|| &updated[updated.len() - i]);
            match (old_item, new_item) {
                (None, None) => continue,
                (Some(a), Some(b)) if entries_equal(a, b, false) => continue,
                _ => {
                    changed = true;
                    break;
                }
            }
        }
    }
    if !changed {
        return false;
    }
    target.history = updated
        .into_iter()
        .map(|mut item| {
            item.uuid = target.uuid;
            item
        })
        .collect();
    crate::model::truncate_history(target, max_items, max_size);
    true
}

/// `Entry::equals` with `CompareItemIgnoreMilliseconds` (KDBX 4 times
/// are whole seconds already), optionally ignoring the location time.
pub(crate) fn entries_equal(a: &Entry, b: &Entry, ignore_location: bool) -> bool {
    if a.uuid != b.uuid
        || a.icon_number != b.icon_number
        || a.custom_icon_uuid != b.custom_icon_uuid
        || a.foreground_color != b.foreground_color
        || a.background_color != b.background_color
        || a.override_url != b.override_url
        || a.tags != b.tags
        || a.auto_type.enabled != b.auto_type.enabled
        || a.auto_type.obfuscation != b.auto_type.obfuscation
        || a.auto_type.default_sequence != b.auto_type.default_sequence
        || a.exclude_from_reports != b.exclude_from_reports
        || a.previous_parent_group != b.previous_parent_group
    {
        return false;
    }
    let (ta, tb) = (&a.times, &b.times);
    if ta.last_modification_time != tb.last_modification_time
        || ta.creation_time != tb.creation_time
        || ta.last_access_time != tb.last_access_time
        || ta.expires != tb.expires
        || (ta.expires && ta.expiry_time != tb.expiry_time)
        || ta.usage_count != tb.usage_count
        || (!ignore_location && ta.location_changed != tb.location_changed)
    {
        return false;
    }
    if !custom_data_equal(&a.custom_data, &b.custom_data) {
        return false;
    }
    let mut fields_a: Vec<(&str, &str, bool)> = a
        .fields
        .iter()
        .map(|f| (f.key.as_str(), f.value.as_str(), f.protected))
        .collect();
    let mut fields_b: Vec<(&str, &str, bool)> = b
        .fields
        .iter()
        .map(|f| (f.key.as_str(), f.value.as_str(), f.protected))
        .collect();
    fields_a.sort_unstable();
    fields_b.sort_unstable();
    if fields_a != fields_b {
        return false;
    }
    let mut attachments_a: Vec<(&str, &[u8])> = a
        .attachments
        .iter()
        .map(|x| (x.key.as_str(), x.data.as_slice()))
        .collect();
    let mut attachments_b: Vec<(&str, &[u8])> = b
        .attachments
        .iter()
        .map(|x| (x.key.as_str(), x.data.as_slice()))
        .collect();
    attachments_a.sort_unstable();
    attachments_b.sort_unstable();
    if attachments_a != attachments_b {
        return false;
    }
    let assoc = |e: &Entry| -> Vec<(String, String)> {
        e.auto_type
            .associations
            .iter()
            .map(|x| (x.window.clone(), x.sequence.clone()))
            .collect()
    };
    if assoc(a) != assoc(b) {
        return false;
    }
    a.history.len() == b.history.len()
        && a.history
            .iter()
            .zip(&b.history)
            .all(|(x, y)| entries_equal(x, y, ignore_location))
}

/// `CustomData::operator==`: keys and values, not item times.
fn custom_data_equal(a: &CustomData, b: &CustomData) -> bool {
    let mut items_a: Vec<(&str, &str)> = a
        .items
        .iter()
        .map(|i| (i.key.as_str(), i.value.as_str()))
        .collect();
    let mut items_b: Vec<(&str, &str)> = b
        .items
        .iter()
        .map(|i| (i.key.as_str(), i.value.as_str()))
        .collect();
    items_a.sort_unstable();
    items_b.sort_unstable();
    items_a == items_b
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn qt_text_date_round_trips() {
        let time = KdbxTime::from_iso8601("2026-12-11T11:54:14Z").unwrap();
        let text = format_qt_text_date(time);
        assert_eq!(text, "Fri Dec 11 11:54:14 2026 GMT");
        assert_eq!(parse_qt_text_date(&text), Some(time));
        assert_eq!(parse_qt_text_date("not a date"), None);
    }
}
