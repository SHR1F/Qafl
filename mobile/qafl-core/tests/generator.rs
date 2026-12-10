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

//! Regenerates the committed fixtures in `tests/data/qafl-core/`.
//! This test is ignored by default because it writes into the
//! source tree; run it explicitly:
//!
//! `cargo test --test generator -- --ignored --nocapture`
//!
//! Both fixtures use password `qafl-core`, ChaCha20, gzip, and
//! Argon2id at low cost (1 iteration, 1 MiB, parallelism 1), so
//! they open quickly everywhere.

use qafl_core::{
    Argon2Settings, Cipher, CompositeKey, Compression, Entry, Group, KdbxTime, KdfSettings,
    TimeInfo, Vault, XmlFragment,
};

fn cheap_argon2id() -> KdfSettings {
    KdfSettings::Argon2id(Argon2Settings {
        salt: None,
        version: 0x13,
        iterations: 1,
        memory_kib: 1024,
        parallelism: 1,
    })
}

fn fixed_times(day: u32) -> TimeInfo {
    let created = KdbxTime::from_iso8601(&format!("2026-01-{day:02}T10:00:00Z")).unwrap();
    let modified = KdbxTime::from_iso8601(&format!("2026-01-{day:02}T11:30:00Z")).unwrap();
    let expiry = KdbxTime::from_iso8601("2027-01-01T10:00:00Z").unwrap();
    TimeInfo {
        creation_time: created,
        last_modification_time: modified,
        last_access_time: modified,
        expiry_time: expiry,
        expires: false,
        usage_count: 0,
        location_changed: created,
        unknown_elements: Vec::new(),
        unknown_attributes: Vec::new(),
    }
}

fn entry(uuid: &str, day: u32) -> Entry {
    let mut entry = Entry::new();
    entry.uuid = uuid.parse().unwrap();
    entry.times = fixed_times(day);
    entry
}

fn write_fixture(vault: &Vault, name: &str) {
    let dir = std::path::Path::new(env!("CARGO_MANIFEST_DIR")).join("../../tests/data/qafl-core");
    std::fs::create_dir_all(&dir).unwrap();
    let key = CompositeKey::password("qafl-core");
    let bytes = vault.save(&key).unwrap();
    let path = dir.join(name);
    std::fs::write(&path, &bytes).unwrap();
    println!("wrote {} ({} bytes)", path.display(), bytes.len());
}

/// The main generator fixture: 3 groups (root + Banking + Personal),
/// 5 entries, one with a custom protected field, one with an
/// attachment, one with history and tags, an Arabic title, an emoji
/// in the notes, and an unknown XML element on an entry.
#[test]
#[ignore = "writes fixture files into tests/data/qafl-core"]
fn generate_rust_written_fixture() {
    let mut vault = Vault::create(Cipher::ChaCha20, Compression::GZip, cheap_argon2id()).unwrap();
    vault.metadata.name = "Rust Core Vault".to_owned();
    vault.metadata.description = "Written by the qafl-core Rust spike".to_owned();
    vault.public_custom_data.push((
        "RustCoreFixture".to_owned(),
        qafl_core::VariantValue::String("written-by-qafl-core".to_owned()),
    ));

    let root_uuid = "10000000-0000-4000-8000-000000000001";
    let banking_uuid = "10000000-0000-4000-8000-000000000002";
    let personal_uuid = "10000000-0000-4000-8000-000000000003";

    vault.root_group.uuid = root_uuid.parse().unwrap();
    vault.root_group.name = "RustVault".to_owned();
    vault.root_group.times = fixed_times(1);

    // Entry in the root group.
    let mut root_entry = entry("10000000-0000-4000-8000-000000000015", 2);
    root_entry.set_title("Root Entry");
    root_entry.set_username("rootuser");
    root_entry.set_password("root-pass-1");
    root_entry.set_url("https://example.com/root");
    root_entry.set_notes("entry in root group");

    // Banking group: Arabic-titled entry with an emoji in the notes.
    let mut banking = Group::new();
    banking.uuid = banking_uuid.parse().unwrap();
    banking.name = "Banking".to_owned();
    banking.times = fixed_times(3);

    let mut arabic = entry("10000000-0000-4000-8000-000000000011", 4);
    arabic.set_title("حساب البنك");
    arabic.set_username("bank.user");
    arabic.set_password("bank-pass-123");
    arabic.set_url("https://bank.example.com");
    arabic.set_notes("رصيد الحساب 💰");

    // Banking entry with a custom protected field.
    let mut custom = entry("10000000-0000-4000-8000-000000000012", 5);
    custom.set_title("Email");
    custom.set_username("me@example.com");
    custom.set_password("mail-pass-456");
    custom.set_url("https://mail.example.com");
    custom.set_notes("Main inbox");
    custom.set_field_protected("RecoveryCode", "recovery-7890", true);

    banking.entries.push(arabic);
    banking.entries.push(custom);

    // Personal group: attachment entry + history/tags entry.
    let mut personal = Group::new();
    personal.uuid = personal_uuid.parse().unwrap();
    personal.name = "Personal".to_owned();
    personal.times = fixed_times(6);

    let mut attach = entry("10000000-0000-4000-8000-000000000013", 7);
    attach.set_title("Document");
    attach.set_username("docuser");
    attach.set_password("doc-pass-1");
    attach.set_url("");
    attach.set_notes("see attachment");
    attach.add_attachment("note.txt", b"rust-core attachment payload\n".to_vec());

    let mut history = entry("10000000-0000-4000-8000-000000000014", 8);
    history.set_title("Old Login");
    history.set_username("legacy");
    history.set_password("old-password-1");
    history.set_url("https://legacy.example.com");
    history.set_notes("migrated account");
    history.tags = "legacy archived".to_owned();
    history.unknown_elements.push(XmlFragment::new(
        "<FutureField origin=\"rust-spike\">preserved-bytes</FutureField>",
        0,
    ));

    personal.entries.push(attach);
    personal.entries.push(history);

    vault.root_group.entries.push(root_entry);
    vault.root_group.children.push(banking);
    vault.root_group.children.push(personal);

    // Push the pre-edit version of the history entry into its
    // history through the editing API (password change).
    let history_uuid = "10000000-0000-4000-8000-000000000014".parse().unwrap();
    let changed = vault
        .edit_entry(&history_uuid, |e| e.set_password("new-password-2"))
        .unwrap();
    assert!(changed);

    write_fixture(&vault, "rust-written.kdbx");
}

/// Second fixture proving unknown-element preservation on both a
/// group and an entry through a save/reopen round trip.
#[test]
#[ignore = "writes fixture files into tests/data/qafl-core"]
fn generate_unknown_elements_fixture() {
    let mut vault = Vault::create(Cipher::ChaCha20, Compression::GZip, cheap_argon2id()).unwrap();
    vault.metadata.name = "Unknown Vault".to_owned();
    vault.root_group.uuid = "20000000-0000-4000-8000-000000000001".parse().unwrap();
    vault.root_group.name = "UnknownVault".to_owned();
    vault.root_group.times = fixed_times(1);
    vault.root_group.unknown_elements.push(XmlFragment::new(
        "<FutureGroupData version=\"9\">group-unknown</FutureGroupData>",
        0,
    ));

    let mut subgroup = Group::new();
    subgroup.uuid = "20000000-0000-4000-8000-000000000002".parse().unwrap();
    subgroup.name = "Sub".to_owned();
    subgroup.times = fixed_times(2);

    let mut target = entry("20000000-0000-4000-8000-000000000011", 3);
    target.set_title("Target");
    target.set_username("targetuser");
    target.set_password("target-pass-1");
    target.set_notes("unknown element carrier");
    target.unknown_elements.push(XmlFragment::new(
        "<FutureEntryData version=\"9\">entry-unknown</FutureEntryData>",
        0,
    ));
    subgroup.entries.push(target);
    vault.root_group.children.push(subgroup);

    write_fixture(&vault, "unknown-elements.kdbx");
}
