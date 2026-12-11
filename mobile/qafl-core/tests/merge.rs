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

//! Merge behaviour. The byte-level KeePassXC comparison runs in CI
//! (`scripts/merge-compat.sh`); these tests pin the rules themselves,
//! including `Synchronize`, which `keepassxc-cli` cannot run.

mod common;

use common::merge_corpus::{self as corpus, at, cases, delete_entry, delete_group, edit, id};
use qafl_core::compat::canonical_dump;
use qafl_core::{CompositeKey, Entry, MergeMode, Vault};

fn all_entries(vault: &Vault) -> Vec<&Entry> {
    fn walk<'a>(group: &'a qafl_core::Group, out: &mut Vec<&'a Entry>) {
        out.extend(group.entries.iter());
        for child in &group.children {
            walk(child, out);
        }
    }
    let mut out = Vec::new();
    walk(&vault.root_group, &mut out);
    out
}

fn case(name: &str) -> corpus::Case {
    cases().into_iter().find(|c| c.name == name).unwrap()
}

fn parent_of(vault: &Vault, entry: u64) -> uuid::Uuid {
    fn find(group: &qafl_core::Group, uuid: &uuid::Uuid) -> Option<uuid::Uuid> {
        if group.entries.iter().any(|e| &e.uuid == uuid) {
            return Some(group.uuid);
        }
        group.children.iter().find_map(|c| find(c, uuid))
    }
    find(&vault.root_group, &id(entry)).unwrap()
}

#[test]
fn synchronize_never_loses_an_entry_or_a_version() {
    for mut c in cases() {
        let mut expected_versions: Vec<(uuid::Uuid, qafl_core::KdbxTime)> = Vec::new();
        for vault in [&c.target, &c.source] {
            for entry in all_entries(vault) {
                expected_versions.push((entry.uuid, entry.times.last_modification_time));
            }
        }
        // Deletions are applied in Synchronize; only deleted-entry cases
        // remove anything, and none of them delete an edited entry.
        let deleted: Vec<uuid::Uuid> = c
            .target
            .deleted_objects
            .iter()
            .chain(c.source.deleted_objects.iter())
            .map(|d| d.uuid)
            .collect();
        expected_versions.retain(|(uuid, _)| !deleted.contains(uuid));
        c.target.merge_from(&c.source, MergeMode::Synchronize);
        let limited = c.target.metadata.history_max_items >= 0;
        for (uuid, time) in expected_versions {
            let entry = c.target.find_entry_by_uuid(&uuid);
            let entry = entry.unwrap_or_else(|| panic!("{}: entry {uuid} lost", c.name));
            let kept = entry.times.last_modification_time == time
                || entry
                    .history
                    .iter()
                    .any(|h| h.times.last_modification_time == time);
            assert!(kept || limited, "{}: version {time} of {uuid} lost", c.name);
        }
    }
}

#[test]
fn keep_newer_matches_keepassxc_with_unlimited_history() {
    // KeePassXC never updates an unlimited history in a merge, so the
    // older local version is dropped; KeepNewer reproduces that, and
    // Synchronize keeps it.
    let mut c = case("history-unlimited");
    let local_top = c
        .target
        .find_entry_by_uuid(&id(105))
        .unwrap()
        .password()
        .to_owned();
    let mut sync = c.target.clone();
    c.target.merge_from(&c.source, MergeMode::KeepNewer);
    let entry = c.target.find_entry_by_uuid(&id(105)).unwrap();
    assert!(!entry.history.iter().any(|h| h.password() == local_top));
    sync.merge_from(&c.source, MergeMode::Synchronize);
    let entry = sync.find_entry_by_uuid(&id(105)).unwrap();
    assert!(entry.history.iter().any(|h| h.password() == local_top));
}

#[test]
fn newer_side_wins_and_older_goes_to_history() {
    let mut c = case("source-newer-edit");
    c.target.merge_from(&c.source, MergeMode::KeepNewer);
    let entry = c.target.find_entry_by_uuid(&id(101)).unwrap();
    assert_eq!(entry.password(), "m-source");
    assert!(entry.history.iter().any(|h| h.password() == "m-target"));
    assert!(entry.history.iter().any(|h| h.password() == "m-1"));

    let mut c = case("target-newer-edit");
    c.target.merge_from(&c.source, MergeMode::KeepNewer);
    let entry = c.target.find_entry_by_uuid(&id(101)).unwrap();
    assert_eq!(entry.password(), "m-target");
    assert!(entry.history.iter().any(|h| h.password() == "m-source"));
}

#[test]
fn moves_follow_the_later_location_change() {
    let mut c = case("entry-moved-in-source");
    c.target.merge_from(&c.source, MergeMode::KeepNewer);
    assert_eq!(parent_of(&c.target, 105), id(5));
    let entry = c.target.find_entry_by_uuid(&id(105)).unwrap();
    assert_eq!(entry.previous_parent_group, Some(id(1)));

    let mut c = case("entry-moved-both-sides");
    c.target.merge_from(&c.source, MergeMode::KeepNewer);
    assert_eq!(parent_of(&c.target, 101), id(5), "the later move wins");

    let mut c = case("group-moved");
    c.target.merge_from(&c.source, MergeMode::KeepNewer);
    let work = c.target.find_group_by_uuid(&id(5)).unwrap();
    assert!(work.children.iter().any(|g| g.uuid == id(4)));
}

#[test]
fn keep_newer_does_not_apply_deletions() {
    let mut c = case("deleted-in-source");
    let summary = c.target.merge_from(&c.source, MergeMode::KeepNewer);
    assert!(c.target.find_entry_by_uuid(&id(102)).is_some());
    assert!(!summary.changed());

    let mut c = case("deleted-in-target");
    c.target.merge_from(&c.source, MergeMode::KeepNewer);
    assert!(
        c.target.find_entry_by_uuid(&id(104)).is_some(),
        "comes back from the source"
    );
}

#[test]
fn synchronize_honours_deletions_from_either_side() {
    let mut c = case("deleted-in-source");
    let summary = c.target.merge_from(&c.source, MergeMode::Synchronize);
    assert!(c.target.find_entry_by_uuid(&id(102)).is_none());
    assert_eq!(summary.deleted, 1);
    assert!(c.target.deleted_objects.iter().any(|d| d.uuid == id(102)));

    let mut c = case("deleted-in-target");
    c.target.merge_from(&c.source, MergeMode::Synchronize);
    assert!(
        c.target.find_entry_by_uuid(&id(104)).is_none(),
        "is not re-added"
    );

    // The phone's pipeline merges both ways; the deletion wins either way.
    let c = case("deleted-in-source");
    let mut source = c.source.clone();
    source.merge_from(&c.target, MergeMode::Synchronize);
    assert!(source.find_entry_by_uuid(&id(102)).is_none());
}

#[test]
fn synchronize_keeps_an_entry_changed_after_its_deletion() {
    let mut target = corpus::base();
    let mut source = corpus::base();
    delete_entry(&mut source, 101, 500);
    edit(&mut target, 101, 600, |e| e.set_password("changed later"));
    target.merge_from(&source, MergeMode::Synchronize);
    let entry = target.find_entry_by_uuid(&id(101)).unwrap();
    assert_eq!(entry.password(), "changed later");
    assert!(!target.deleted_objects.iter().any(|d| d.uuid == id(101)));
}

#[test]
fn synchronize_keeps_a_deleted_group_that_still_holds_content() {
    let mut target = corpus::base();
    let mut source = corpus::base();
    // Banking (3) holds Cards (4) and an entry; the source deletes all
    // of it, but the target edited the card after the deletion.
    delete_group(&mut source, 3, 500);
    edit(&mut target, 104, 600, |e| e.set_notes("still needed"));
    target.merge_from(&source, MergeMode::Synchronize);
    assert!(target.find_entry_by_uuid(&id(103)).is_none());
    assert!(target.find_entry_by_uuid(&id(104)).is_some());
    assert!(target.find_group_by_uuid(&id(4)).is_some());
    assert!(
        target.find_group_by_uuid(&id(3)).is_some(),
        "parent of surviving content"
    );

    // Without the later edit, the whole subtree goes.
    let mut target = corpus::base();
    target.merge_from(&source, MergeMode::Synchronize);
    assert!(target.find_group_by_uuid(&id(3)).is_none());
    assert!(target.find_group_by_uuid(&id(4)).is_none());
}

#[test]
fn synchronize_keeps_the_earliest_deletion_time() {
    let mut target = corpus::base();
    let mut source = corpus::base();
    delete_entry(&mut target, 101, 700);
    delete_entry(&mut source, 101, 500);
    target.merge_from(&source, MergeMode::Synchronize);
    let record = target
        .deleted_objects
        .iter()
        .find(|d| d.uuid == id(101))
        .unwrap();
    // An unmatched record keeps the first one seen (KeePassXC's order).
    assert_eq!(record.deletion_time, at(700));
}

#[test]
fn merging_again_changes_nothing() {
    for mode in [MergeMode::KeepNewer, MergeMode::Synchronize] {
        for mut c in cases() {
            c.target.merge_from(&c.source, mode);
            let once = canonical_dump(&c.target);
            let summary = c.target.merge_from(&c.source, mode);
            assert_eq!(once, canonical_dump(&c.target), "{} {mode:?}", c.name);
            assert!(!summary.changed(), "{} {mode:?}: {summary:?}", c.name);
        }
    }
}

#[test]
fn both_directions_agree_on_the_current_versions() {
    for c in cases() {
        if c.name == "same-time-conflict" {
            continue; // Equal times keep each side's own version, as in KeePassXC.
        }
        let mut forward = c.target.clone();
        forward.merge_from(&c.source, MergeMode::Synchronize);
        let mut backward = c.source.clone();
        backward.merge_from(&c.target, MergeMode::Synchronize);
        let current = |vault: &Vault| {
            let mut list: Vec<(uuid::Uuid, String, String)> = all_entries(vault)
                .iter()
                .map(|e| (e.uuid, e.title().to_owned(), e.password().to_owned()))
                .collect();
            list.sort();
            list
        };
        assert_eq!(current(&forward), current(&backward), "{}", c.name);
    }
}

#[test]
fn merged_vault_survives_a_save_and_reopen() {
    let key = CompositeKey::password(corpus::PASSWORD);
    for mut c in cases() {
        c.target.merge_from(&c.source, MergeMode::Synchronize);
        let bytes = c.target.save(&key).unwrap();
        let reopened = Vault::open(&bytes, &key).unwrap();
        assert_eq!(
            canonical_dump(&reopened),
            canonical_dump(&c.target),
            "{}",
            c.name
        );
    }
}

#[test]
fn group_rename_takes_the_newer_side() {
    let mut c = case("group-renamed");
    c.target.merge_from(&c.source, MergeMode::KeepNewer);
    assert_eq!(
        c.target.find_group_by_uuid(&id(2)).unwrap().name,
        "Mail (local)"
    );
    let banking = c.target.find_group_by_uuid(&id(3)).unwrap();
    assert_eq!(banking.name, "البنوك");
    assert_eq!(banking.icon_number, 37);
}

#[test]
fn custom_icons_and_meta_custom_data_are_carried_over() {
    let mut c = case("custom-icon");
    c.target.merge_from(&c.source, MergeMode::KeepNewer);
    assert!(c
        .target
        .metadata
        .custom_icons
        .iter()
        .any(|i| i.uuid == id(900)));

    let mut c = case("meta-custom-data");
    c.target.merge_from(&c.source, MergeMode::KeepNewer);
    assert_eq!(c.target.metadata.custom_data.get("QaflSetting"), Some("on"));
    assert!(c
        .target
        .metadata
        .custom_data
        .get("_LAST_MODIFIED")
        .is_some());
}

#[test]
fn summary_never_mentions_titles_or_values() {
    let mut c = case("source-newer-edit");
    let summary = c.target.merge_from(&c.source, MergeMode::KeepNewer);
    let text = format!("{summary:?}");
    assert!(!text.contains("Mail") && !text.contains("m-source"));
}
