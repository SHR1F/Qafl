# qafl-core

Shared Rust core that reads and writes KDBX 4.0/4.1 vaults
byte-compatibly with KeePassXC/Qafl, for the future Android and iOS
apps. This is a correctness spike: no UI, no FFI bindings yet.

## What it does

- KDBX 4.0 and 4.1 read/write. KDBX 3.1 and older return
  `Error::UnsupportedVersion`.
- Outer ciphers AES-256-CBC (PKCS#7) and ChaCha20; gzip compression
  on/off; HMAC-SHA-256 block stream with header SHA-256 and header
  HMAC verified before anything else. A wrong composite key is
  `Error::InvalidKey`, distinct from `Error::Corrupt`.
- KDFs Argon2d, Argon2id, and AES-KDF, with parameters read from
  the header VariantDictionary and written back unchanged.
- Inner header with the ChaCha20 protected stream (Salsa20 on
  read) and binary attachments.
- Composite keys from a password plus an optional key file in any
  KeePassXC format: XML v1 (base64), XML v2 (hex with hash check),
  32 raw bytes, 64 hex chars, or SHA-256 of arbitrary contents.
  Hardware keys are out of scope.
- Model: groups, entries (standard and custom fields with
  protection flags), attachments, times, icons and custom icons,
  tags, history (with KeePassXC's Meta truncation rules on edit),
  Auto-Type, CustomData, DeletedObjects, the recycle-bin and
  template-group settings, and the KDBX 4.1 fields
  (`PreviousParentGroup`, `QualityCheck`, group tags).
- Any XML element or container attribute the model does not
  understand is preserved verbatim (per group, entry, meta, and
  every other container) and written back unchanged, so data from
  a newer KeePassXC is never dropped on save.

Safety: no `unsafe`; keys, passwords, and decrypted protected
values live in zeroizing wrappers and `Debug` never prints them;
every length field is bounds-checked with explicit size caps, so
malformed input returns an error instead of panicking or
allocating unbounded memory.

## Merge

`Vault::merge_from(&source, mode)` merges another copy of the same
vault into this one with KeePassXC's `Merger` rules (2.7): per entry
the newer modification time wins and the other version goes into the
history, histories from both sides are merged and truncated by the
vault's history limits, entries and groups move when the other side
moved them later, a newer group takes the other side's name, notes,
icon and expiry, and missing custom icons and newer database custom
data are carried over.

- `MergeMode::KeepNewer` is what `keepassxc-cli merge` and the desktop
  merge do: deletions are not applied, so an entry deleted on one
  side comes back from the other.
- `MergeMode::Synchronize` (KeePassXC's KeeShare sync) also applies
  deletions recorded on either side, unless the item changed after it
  was deleted. The phone saves with this mode. It also keeps every
  version when the history is unlimited, where KeePassXC's change
  check drops the older one.

The merge corpus (`tests/common/merge_corpus.rs`, 24 paired vaults:
edits on both sides, moves, renames, new nested groups, deletions,
history limits, custom icons and custom data, Arabic text, and a
240-entry random case) is checked two ways:

- `cargo test --test merge` pins the rules, including `Synchronize`.
- `scripts/merge-compat.sh` merges every pair with `keepassxc-cli
  merge` and with this crate, then compares the two results by content
  (`compat::canonical_dump`, which prints hashes, never values). CI
  runs it on Ubuntu with KeePassXC from apt
  (`.github/workflows/qafl-android.yml`).

## Search, one-time codes, generator and the autofill index

- `search::SearchIndex`: built at unlock; searches titles, usernames,
  URLs, tags and notes with the desktop's rules (case- and
  accent-insensitive; Arabic alef forms, taa marbuta, alef maksura,
  tashkeel and tatweel folded; `title:`, `user:`, `url:`, `tag:`
  prefixes). Passwords, protected fields and fields the vault's memory
  protection covers are never indexed. 10,000 items: about 2 ms per
  keystroke in a release build (`cargo run --release --example speed`).
- `totp`: RFC 6238 (SHA-1/256/512, 1-10 digits) and Steam codes. Reads
  KeePassXC's `otp` URI, the legacy `TOTP Seed` / `TOTP Settings`
  (including KeeOtp's form) and KeePass 2's `TimeOtp-*`; writes the
  `otp` form, as KeePassXC does. Tested with the RFC 6238 vectors and
  KeePassXC's Steam vectors.
- `passgen`: passwords with the desktop's character groups and
  look-alike rules (one character from every group, then shuffled),
  and passphrases from the desktop's EFF wordlist, compiled in.
- `health`: zxcvbn entropy with the desktop's quality bands.
- `domain::DomainIndex`: hosts, registrable domains (eTLD+1 from the
  bundled public suffix list) and `androidapp://` links from the URL
  field and `KP2A_URL*` fields, for autofill. `link_app` adds a link.
- `item_type`: the desktop's ten item types (`Qafl type` attribute,
  same fields and protection) and KeePassXC's `KPEX_PASSKEY_*` passkeys.
- `Vault::peek_kdf` and `Vault::open_with_memory_limit`: read the KDF
  without a key, and refuse a vault whose Argon2 memory is above what
  the phone allows (`Error::KdfMemoryTooHigh`) before deriving.

## API sketch

```rust
use qafl_core::{CompositeKey, Vault};

let bytes = std::fs::read("vault.kdbx")?;
let key = CompositeKey::password("hunter2");
let mut vault = Vault::open(&bytes, &key)?;
let entry = vault.find_entry_by_uuid(&uuid).unwrap();
vault.edit_entry(&uuid, |e| e.set_password("new"))?;
let saved: Vec<u8> = vault.save(&key)?;

// Merge a copy that changed elsewhere.
let other = Vault::open(&other_bytes, &key)?;
let summary = vault.merge_from(&other, MergeMode::Synchronize);
```

## Fixtures and regeneration

`tests/data/qafl-core/rust-written.kdbx` is generated by this
crate (the ignored test in `tests/generator.rs`): password
`qafl-core`, ChaCha20 + gzip, Argon2id at low cost (1 iteration,
1 MiB, parallelism 1). It contains 3 groups and 5 entries — one
with a custom protected field, one with an attachment, one with
tags and a history entry, an Arabic title, an emoji in the notes,
and an unknown XML element on an entry. The same generator writes
`unknown-elements.kdbx`, which carries unknown elements on both a
group and an entry.

Regenerate both fixtures (paths are repo-relative) with:

```sh
cargo test --test generator -- --ignored --nocapture
```

Run the test suites with:

```sh
cargo test --locked
```

## Measured on the spike machine (release, Windows, MSYS2)

Open/save timings for the largest fixture by file size,
`NewDatabaseBrowser.kdbx` (17,463 bytes, AES-KDF 1,000,000 rounds):
open 48.3 ms, save 48.5 ms. The heaviest KDF fixture,
`KeyFileProtected.kdbx` (Argon2d, 128 MiB, 16 iterations):
open 1114.5 ms, save 1062.9 ms.

`--release` test binary (`tests/fixtures.rs`): 2,737,612 bytes.
A minimal linked example binary using the same library:
2,194,940 bytes.

## Safety and tiles

`safety::analyze(&vault, now)` reports reused, weak, expired, expiring and
old passwords, and which sites offer two-factor sign-in or passkeys, with the
same score formula as the desktop Watchtower. Reuse is found through salted
hashes that are wiped afterwards; no password leaves the function.

`tile::hue` and `tile::letter` give an item's letter tile the same colour and
letter as the desktop (FNV-1a of the title, and the Arabic article ال
skipped).

`CompositeKey::raw_bytes` and `CompositeKey::from_raw` let the phone keep the
derived composite key under a biometric Keystore key instead of the password.
