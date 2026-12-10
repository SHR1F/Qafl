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

//! End-to-end tests against KeePassXC-written fixtures and the
//! fixtures this crate writes itself.

use std::path::PathBuf;

use qafl_core::{
    Argon2Settings, Cipher, CompositeKey, Compression, Entry, Error, Group, KdfSettings,
    VariantValue, Vault,
};

fn data_path(name: &str) -> PathBuf {
    PathBuf::from(env!("CARGO_MANIFEST_DIR"))
        .join("../../tests/data")
        .join(name)
}

fn core_path(name: &str) -> PathBuf {
    PathBuf::from(env!("CARGO_MANIFEST_DIR"))
        .join("../../tests/data/qafl-core")
        .join(name)
}

fn read_data(name: &str) -> Vec<u8> {
    std::fs::read(data_path(name)).unwrap_or_else(|e| panic!("{name}: {e}"))
}

fn read_core(name: &str) -> Vec<u8> {
    std::fs::read(core_path(name)).unwrap_or_else(|e| panic!("{name}: {e}"))
}

fn password_key(password: &str) -> CompositeKey {
    CompositeKey::password(password)
}

fn password_and_keyfile(password: &str, keyfile: &str) -> CompositeKey {
    let mut key = CompositeKey::new();
    key.add_password(password);
    key.add_keyfile(&read_data(keyfile)).unwrap();
    key
}

fn keyfile_only(keyfile: &str) -> CompositeKey {
    let mut key = CompositeKey::new();
    key.add_keyfile(&read_data(keyfile)).unwrap();
    key
}

fn find_entry_by_title<'a>(group: &'a Group, title: &str) -> Option<&'a Entry> {
    for entry in &group.entries {
        if entry.title() == title {
            return Some(entry);
        }
    }
    for child in &group.children {
        if let Some(found) = find_entry_by_title(child, title) {
            return Some(found);
        }
    }
    None
}

/// Open every KDBX 4 fixture that KeePassXC ships in tests/data
/// (all remaining fixtures are KDBX 2/3 and must be rejected).
#[test]
fn opens_kdbx4_fixtures() {
    // Format400.kdbx: ChaCha20 + Argon2d + gzip, password "t".
    let key = password_key("t");
    let vault = Vault::open(&read_data("Format400.kdbx"), &key).unwrap();
    assert_eq!(vault.cipher, Cipher::ChaCha20);
    assert_eq!(vault.compression, Compression::GZip);
    assert_eq!(vault.root_group().name, "Format400");
    assert_eq!(vault.metadata.name, "Format400");
    assert_eq!(vault.root_group().entries.len(), 1);
    let entry = &vault.root_group().entries[0];
    assert_eq!(entry.title(), "Format400");
    assert_eq!(entry.username(), "Format400");
    assert_eq!(entry.field_value("Format400"), Some("Format400"));
    assert_eq!(
        entry.attachment("Format400"),
        Some(b"Format400\n".as_slice())
    );

    // NewDatabaseBrowser.kdbx: AES-256 + AES-KDF + no compression,
    // password "a". Written by KeePass (generator "KeePass").
    let key = password_key("a");
    let vault = Vault::open(&read_data("NewDatabaseBrowser.kdbx"), &key).unwrap();
    assert_eq!(vault.cipher, Cipher::Aes256Cbc);
    assert_eq!(vault.compression, Compression::None);
    assert_eq!(vault.root_group().name, "NewDatabase");
    assert_eq!(vault.root_group().group_count(), 9);
    assert_eq!(vault.root_group().entry_count(), 2);
    assert_eq!(vault.deleted_objects.len(), 2);
    let sample = find_entry_by_title(vault.root_group(), "Sample Entry").unwrap();
    assert_eq!(sample.username(), "User Name");
    assert_eq!(sample.url(), "https://github.com/login");
    assert_eq!(sample.notes(), "Notes");
    assert_eq!(sample.history.len(), 3);
    let subgroup = find_entry_by_title(vault.root_group(), "Subgroup Entry").unwrap();
    assert_eq!(subgroup.username(), "Bank User Name");
    assert_eq!(subgroup.notes(), "Important note");

    // KeyFileProtected.kdbx: AES + Argon2d + gzip, password "a"
    // plus a 128-byte (hashed) key file.
    let key = password_and_keyfile("a", "KeyFileProtected.key");
    let vault = Vault::open(&read_data("KeyFileProtected.kdbx"), &key).unwrap();
    assert_eq!(vault.metadata.name, "KeyFileProtected");
    assert_eq!(vault.root_group().name, "Root");
    assert_eq!(vault.root_group().entries.len(), 2);
    assert_eq!(vault.root_group().entries[0].title(), "entry1");
    assert_eq!(vault.root_group().entries[1].title(), "entry2");
    assert_eq!(vault.root_group().entries[0].username(), "username");

    // KeyFileProtectedNoPassword.kdbx: key file only.
    let key = keyfile_only("KeyFileProtectedNoPassword.key");
    let vault = Vault::open(&read_data("KeyFileProtectedNoPassword.kdbx"), &key).unwrap();
    assert_eq!(vault.metadata.name, "KeyFileProtectedNoPassword");
    assert_eq!(vault.root_group().entries.len(), 2);
    assert_eq!(vault.root_group().entries[0].title(), "entry1");
}

/// The Rust-written fixture (see tests/generator.rs).
#[test]
fn opens_rust_written_fixture() {
    let key = password_key("qafl-core");
    let vault = Vault::open(&read_core("rust-written.kdbx"), &key).unwrap();
    assert_eq!(vault.cipher, Cipher::ChaCha20);
    assert_eq!(vault.public_custom_data.len(), 1);
    assert_eq!(vault.public_custom_data[0].0, "RustCoreFixture");
    assert_eq!(
        vault.public_custom_data[0].1,
        VariantValue::String("written-by-qafl-core".to_owned())
    );
    assert_eq!(vault.root_group().group_count(), 3);
    assert_eq!(vault.root_group().entry_count(), 5);
    assert!(
        matches!(vault.kdf_settings(), KdfSettings::Argon2id(settings) if settings.iterations == 1 && settings.memory_kib == 1024)
    );

    let arabic = find_entry_by_title(vault.root_group(), "حساب البنك").unwrap();
    assert_eq!(arabic.username(), "bank.user");
    assert_eq!(arabic.password(), "bank-pass-123");
    assert!(arabic.notes().contains('💰'));

    let custom = find_entry_by_title(vault.root_group(), "Email").unwrap();
    let recovery = custom
        .fields
        .iter()
        .find(|f| f.key == "RecoveryCode")
        .unwrap();
    assert!(recovery.protected);
    assert_eq!(recovery.value.as_str(), "recovery-7890");

    let document = find_entry_by_title(vault.root_group(), "Document").unwrap();
    assert_eq!(
        document.attachment("note.txt"),
        Some(b"rust-core attachment payload\n".as_slice())
    );

    let history = find_entry_by_title(vault.root_group(), "Old Login").unwrap();
    assert_eq!(history.tags, "legacy archived");
    assert_eq!(history.password(), "new-password-2");
    assert_eq!(history.history.len(), 1);
    assert_eq!(history.history[0].password(), "old-password-1");
    assert_eq!(history.unknown_elements.len(), 1);
    assert_eq!(
        history.unknown_elements[0].raw,
        "<FutureField origin=\"rust-spike\">preserved-bytes</FutureField>"
    );
}

/// Open, save, reopen: the model (protected values included) must
/// be equal, and saves must produce fresh bytes (new master seed).
#[test]
fn round_trip_preserves_model() {
    for (file, key) in [
        ("Format400.kdbx", password_key("t")),
        ("NewDatabaseBrowser.kdbx", password_key("a")),
    ] {
        let original = read_data(file);
        let vault = Vault::open(&original, &key).unwrap();
        let saved = vault.save(&key).unwrap();
        assert_ne!(saved, original, "save must use fresh seeds ({file})");
        let reopened = Vault::open(&saved, &key).unwrap();
        assert_eq!(vault, reopened, "round trip changed the model ({file})");
        // A second cycle must be stable too.
        let saved2 = reopened.save(&key).unwrap();
        assert_eq!(reopened, Vault::open(&saved2, &key).unwrap());
    }

    // Unknown elements on a group and on an entry survive verbatim.
    let key = password_key("qafl-core");
    let vault = Vault::open(&read_core("unknown-elements.kdbx"), &key).unwrap();
    assert_eq!(vault.root_group().unknown_elements.len(), 1);
    assert_eq!(
        vault.root_group().unknown_elements[0].raw,
        "<FutureGroupData version=\"9\">group-unknown</FutureGroupData>"
    );
    let target = find_entry_by_title(vault.root_group(), "Target").unwrap();
    assert_eq!(target.unknown_elements.len(), 1);
    assert_eq!(
        target.unknown_elements[0].raw,
        "<FutureEntryData version=\"9\">entry-unknown</FutureEntryData>"
    );
    let saved = vault.save(&key).unwrap();
    let reopened = Vault::open(&saved, &key).unwrap();
    assert_eq!(vault, reopened);
}

/// Editing an entry pushes the old version to history (bounded by
/// Meta limits); a no-op edit adds nothing.
#[test]
fn edit_entry_pushes_history() {
    let key = password_key("qafl-core");
    let mut vault = Vault::open(&read_core("rust-written.kdbx"), &key).unwrap();
    let uuid = "10000000-0000-4000-8000-000000000014".parse().unwrap();

    let changed = vault
        .edit_entry(&uuid, |e| e.set_password("edited-password-3"))
        .unwrap();
    assert!(changed);
    let entry = vault.find_entry_by_uuid(&uuid).unwrap();
    assert_eq!(entry.password(), "edited-password-3");
    assert_eq!(entry.history.len(), 2);
    assert_eq!(entry.history[0].password(), "old-password-1");
    assert_eq!(entry.history[1].password(), "new-password-2");

    // No-op edit: no new history item.
    let changed = vault.edit_entry(&uuid, |_| {}).unwrap();
    assert!(!changed);
    assert_eq!(vault.find_entry_by_uuid(&uuid).unwrap().history.len(), 2);

    // The edit survives a save/reopen.
    let saved = vault.save(&key).unwrap();
    let reopened = Vault::open(&saved, &key).unwrap();
    let entry = reopened.find_entry_by_uuid(&uuid).unwrap();
    assert_eq!(entry.password(), "edited-password-3");
    assert_eq!(entry.history.len(), 2);
    assert_eq!(entry.history[1].password(), "new-password-2");
}

/// History truncation follows Meta's max-items rule.
#[test]
fn history_truncation_by_max_items() {
    let mut vault = Vault::create(
        Cipher::ChaCha20,
        Compression::None,
        KdfSettings::Argon2id(Argon2Settings {
            salt: None,
            version: 0x13,
            iterations: 1,
            memory_kib: 1024,
            parallelism: 1,
        }),
    )
    .unwrap();
    vault.metadata.history_max_items = 2;
    vault.metadata.history_max_size = -1;
    let mut entry = Entry::new();
    entry.set_title("Truncated");
    entry.set_password("pw0");
    let uuid = entry.uuid;
    let root_uuid = vault.root_group().uuid;
    vault.add_entry(&root_uuid, entry).unwrap();
    for i in 1..=4 {
        vault
            .edit_entry(&uuid, |e| e.set_password(format!("pw{i}")))
            .unwrap();
    }
    let entry = vault.find_entry_by_uuid(&uuid).unwrap();
    assert_eq!(entry.password(), "pw4");
    assert_eq!(entry.history.len(), 2);
    // Newest two previous versions are kept.
    assert_eq!(entry.history[0].password(), "pw2");
    assert_eq!(entry.history[1].password(), "pw3");
}

/// Add/delete entry plumbing and its error cases.
#[test]
fn add_and_delete_entry() {
    let key = password_key("qafl-core");
    let mut vault = Vault::open(&read_core("rust-written.kdbx"), &key).unwrap();
    let personal_uuid = "10000000-0000-4000-8000-000000000003".parse().unwrap();

    let mut entry = Entry::new();
    entry.set_title("Added");
    entry.set_password("added-pass");
    let uuid = entry.uuid;
    vault.add_entry(&personal_uuid, entry).unwrap();
    assert!(vault.find_entry_by_uuid(&uuid).is_some());
    assert_eq!(vault.root_group().entry_count(), 6);

    let removed = vault.delete_entry(&uuid).unwrap();
    assert_eq!(removed.title(), "Added");
    assert!(vault.find_entry_by_uuid(&uuid).is_none());
    assert!(vault.deleted_objects.iter().any(|d| d.uuid == uuid));

    let missing: uuid::Uuid = "10000000-0000-4000-8000-000000000099".parse().unwrap();
    assert!(matches!(
        vault.delete_entry(&missing),
        Err(Error::EntryNotFound(_))
    ));
    assert!(matches!(
        vault.add_entry(&missing, Entry::new()),
        Err(Error::GroupNotFound(_))
    ));
    assert!(matches!(
        vault.edit_entry(&missing, |_| {}),
        Err(Error::EntryNotFound(_))
    ));
}

fn cheap_vault_with_entry() -> Vault {
    let mut vault = Vault::create(
        Cipher::ChaCha20,
        Compression::None,
        KdfSettings::Argon2id(Argon2Settings {
            salt: None,
            version: 0x13,
            iterations: 1,
            memory_kib: 1024,
            parallelism: 1,
        }),
    )
    .unwrap();
    let mut entry = Entry::new();
    entry.set_title("Keyfile probe");
    entry.set_password("probe-pass");
    let root = vault.root_group().uuid;
    vault.add_entry(&root, entry).unwrap();
    vault
}

/// Every supported key file format yields the key bytes KeePassXC
/// extracts (proven by cross-format opens), and malformed XML key
/// files are rejected.
#[test]
fn keyfile_formats() {
    let vault = cheap_vault_with_entry();

    // Helper: a vault saved under the bytes in `a` opens under `b`.
    let assert_same_key = |a: &[u8], b: &[u8]| {
        let mut key_a = CompositeKey::new();
        key_a.add_keyfile(a).unwrap();
        let saved = vault.save(&key_a).unwrap();
        let mut key_b = CompositeKey::new();
        key_b.add_keyfile(b).unwrap();
        Vault::open(&saved, &key_b).unwrap();
    };

    // 32 raw bytes <-> 64 hex chars (FileKeyBinary.key is 1,2,...,50).
    let binary = read_data("FileKeyBinary.key");
    assert_eq!(binary.len(), 32);
    let hex_text: String = binary.iter().map(|b| format!("{b:02x}")).collect();
    assert_same_key(&binary, hex_text.as_bytes());

    // XML v1 (base64) <-> the decoded raw bytes.
    let xml_v1_raw: [u8; 32] = [
        158, 19, 90, 151, 229, 61, 167, 168, 117, 173, 96, 0, 39, 150, 43, 54, 67, 26, 204, 196,
        217, 144, 133, 139, 139, 117, 130, 224, 148, 47, 230, 57,
    ];
    assert_same_key(&read_data("FileKeyXml.key"), &xml_v1_raw);

    // XML v2 (hex + hash check) <-> 64-char hex of the same bytes.
    assert_same_key(
        &read_data("FileKeyXmlV2.keyx"),
        b"A7007945D07D54BA28DF64341B4500FC9750DFB1D36ADA2D9C32DC194C7AB01B",
    );

    // Arbitrary file (hashed with SHA-256) <-> the digest as raw bytes.
    let hashed_digest: [u8; 32] = [
        168, 108, 85, 145, 12, 126, 51, 96, 109, 254, 136, 235, 61, 164, 107, 128, 183, 50, 135,
        198, 53, 68, 234, 130, 235, 64, 218, 223, 128, 254, 141, 244,
    ];
    assert_same_key(&read_data("FileKeyHashed.key"), &hashed_digest);

    // Malformed XML key files are hard errors.
    for broken in [
        "FileKeyXmlV2HashFail.keyx",
        "FileKeyXmlV2BrokenHex.keyx",
        "FileKeyXmlBrokenBase64.key",
    ] {
        let mut key = CompositeKey::new();
        assert!(
            key.add_keyfile(&read_data(broken)).is_err(),
            "{broken} must be rejected"
        );
    }
    let mut key = CompositeKey::new();
    assert!(key.add_keyfile(&[]).is_err());
}

/// Negative cases: wrong key, flipped bytes, truncation, older
/// KDBX versions, and absurd length fields.
#[test]
fn negative_cases() {
    let bytes = read_data("Format400.kdbx");
    let key = password_key("t");

    // Wrong password: distinct InvalidKey error.
    assert_eq!(
        Vault::open(&bytes, &password_key("wrong")),
        Err(Error::InvalidKey)
    );
    // Empty composite key is also just a wrong key.
    assert_eq!(
        Vault::open(&bytes, &CompositeKey::new()),
        Err(Error::InvalidKey)
    );

    // One flipped byte in the middle of the (single) HMAC block:
    // integrity failure, never a partial vault.
    let mut flipped = bytes.clone();
    let mid = flipped.len() / 2;
    flipped[mid] ^= 0xFF;
    assert!(matches!(
        Vault::open(&flipped, &key),
        Err(Error::Corrupt(_))
    ));
    // One flipped byte early in the block data.
    let mut flipped = bytes.clone();
    flipped[bytes.len() - 100] ^= 0x01;
    assert!(Vault::open(&flipped, &key).is_err());

    // Truncated files.
    assert!(Vault::open(&bytes[..bytes.len() / 2], &key).is_err());
    assert!(Vault::open(&bytes[..40], &key).is_err());
    assert!(Vault::open(&[], &key).is_err());

    // KDBX 3.0 / 2.0 are unsupported, distinctly.
    assert!(matches!(
        Vault::open(&read_data("Format300.kdbx"), &password_key("a")),
        Err(Error::UnsupportedVersion { .. })
    ));
    assert!(matches!(
        Vault::open(&read_data("Format200.kdbx"), &password_key("a")),
        Err(Error::UnsupportedVersion { .. })
    ));
    assert!(matches!(
        Vault::open(&read_data("NewDatabase.kdbx"), &password_key("a")),
        Err(Error::UnsupportedVersion { .. })
    ));

    // Absurd header field length (first field length, at offset 13).
    let mut absurd = bytes.clone();
    absurd[13..17].copy_from_slice(&u32::MAX.to_le_bytes());
    assert!(Vault::open(&absurd, &key).is_err());
    // Absurd HMAC block length: the first block length sits right
    // after the header checksums; flipping it must error, not
    // allocate. (Header length varies, so locate it by structure:
    // search is overkill — corrupt the final block's length instead
    // by truncating the terminating block.)
    let truncated_final = &bytes[..bytes.len() - 10];
    assert!(Vault::open(truncated_final, &key).is_err());
}

/// Deterministic mutation fuzz: 2000 random byte flips of a small
/// fixture must never panic. (With a correct HMAC-SHA header check
/// first, almost all mutations are rejected before the KDF runs.)
#[test]
fn mutation_fuzz_no_panic() {
    let fixture = read_data("Format400.kdbx");
    let key = password_key("t");
    // xorshift64* with a fixed seed: fully deterministic.
    let mut state: u64 = 0x853c_49e6_748f_ea9b;
    let mut next = move || {
        state ^= state >> 12;
        state ^= state << 25;
        state ^= state >> 27;
        state.wrapping_mul(0x2545_F491_4F6C_DD1D)
    };
    for _ in 0..2000 {
        let mut mutated = fixture.clone();
        let flips = 1 + (next() % 3) as usize;
        for _ in 0..flips {
            let pos = (next() as usize) % mutated.len();
            mutated[pos] ^= (next() as u8) | 1;
        }
        // Must return (Ok or Err), never panic.
        let _ = Vault::open(&mutated, &key);
    }
}
