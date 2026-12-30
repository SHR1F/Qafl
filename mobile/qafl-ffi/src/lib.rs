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

//! The thin UniFFI layer between `qafl-core` and the Android app
//! (MOBILE.md §2, "the secret boundary").
//!
//! - The decrypted vault lives only here, in Rust memory, inside a
//!   [`QaflVault`]. [`QaflVault::lock`] drops it.
//! - Lists and the item page get display data only. A password, card
//!   number, one-time code or other protected value crosses only
//!   through a call made for one action (copy, reveal, fill), as a byte
//!   array that the app wipes after use. Passwords going in are byte
//!   arrays too, wiped here after use.
//! - Every heap allocation this library frees is zeroed first
//!   (`zeroizing-alloc`), including the buffers UniFFI uses to hand
//!   byte arrays to Kotlin.
//! - Errors carry no titles, values or paths.

use std::sync::{Arc, Mutex, RwLock, RwLockReadGuard, RwLockWriteGuard};

use qafl_core::domain::{self, DomainIndex};
use qafl_core::health::{self, Quality};
use qafl_core::item_type::{self, TYPE_ATTRIBUTE};
use qafl_core::model::{Entry, Group};
use qafl_core::passgen::{self, PassphraseOptions, PasswordOptions};
use qafl_core::passkey;
use qafl_core::safety::{self, SafetyAnalysis, SafetyReport, SafetySnapshot};
use qafl_core::scan;
use qafl_core::search::{split_tags, SearchIndex};
use qafl_core::{
    tile, totp, Argon2Settings, Cipher, CompositeKey, Compression, Error, KdbxTime, KdfSettings,
    MergeMode, OpenTimings, SecretString, Vault,
};
use uuid::Uuid;
use zeroize::{Zeroize, Zeroizing};

#[global_allocator]
static ALLOCATOR: zeroizing_alloc::ZeroAlloc<std::alloc::System> =
    zeroizing_alloc::ZeroAlloc(std::alloc::System);

uniffi::setup_scaffolding!();

/// Errors the app shows. None of them carries vault content.
#[derive(Debug, thiserror::Error, uniffi::Error)]
pub enum QaflError {
    /// The password or key file does not open this vault.
    #[error("wrong password or key file")]
    WrongKey,
    /// The file is damaged or is not a KDBX vault.
    #[error("the file is damaged or is not a vault")]
    Corrupt,
    /// KDBX 3.1 or older, or a cipher or KDF the core cannot run.
    #[error("unsupported vault format")]
    UnsupportedFormat,
    /// The key derivation needs more memory than the phone allows.
    #[error("key derivation needs {required_mib} MiB; {allowed_mib} MiB allowed")]
    NeedsTooMuchMemory {
        /// What the vault asks for, in MiB.
        required_mib: u64,
        /// What the phone allows, in MiB.
        allowed_mib: u64,
    },
    /// The key file could not be read in any supported format.
    #[error("invalid key file")]
    InvalidKeyFile,
    /// The vault was locked; open it again.
    #[error("the vault is locked")]
    Locked,
    /// No item with that id.
    #[error("no such item")]
    NotFound,
    /// A passkey the phone cannot use: an algorithm or key type other
    /// than ES256 and EdDSA (for example an RSA passkey from the desktop).
    #[error("unsupported passkey")]
    UnsupportedPasskey,
    /// Input that cannot be used (the reason is a fixed English text).
    #[error("invalid input: {reason}")]
    Invalid {
        /// Why.
        reason: String,
    },
}

impl From<Error> for QaflError {
    fn from(error: Error) -> Self {
        match error {
            Error::InvalidKey => Self::WrongKey,
            Error::Corrupt(_) => Self::Corrupt,
            Error::UnsupportedVersion { .. } | Error::UnsupportedCipher | Error::UnsupportedKdf => {
                Self::UnsupportedFormat
            }
            Error::KdfMemoryTooHigh {
                required_bytes,
                allowed_bytes,
            } => Self::NeedsTooMuchMemory {
                required_mib: required_bytes.div_ceil(1024 * 1024),
                allowed_mib: allowed_bytes / (1024 * 1024),
            },
            Error::InvalidKeyFile(_) => Self::InvalidKeyFile,
            Error::EntryNotFound(_) | Error::GroupNotFound(_) => Self::NotFound,
            Error::InvalidOptions(reason) => Self::Invalid {
                reason: reason.to_owned(),
            },
            Error::RandomSource(_) => Self::Invalid {
                reason: "random source failed".to_owned(),
            },
        }
    }
}

type Result<T> = std::result::Result<T, QaflError>;

/// Why a scanned QR code gave no one-time codes.
#[derive(Clone, Copy, Debug, PartialEq, Eq, uniffi::Enum)]
pub enum ScanProblem {
    /// Not a one-time code QR code.
    NotACode,
    /// A counter-based (HOTP) code, which Qafl does not make.
    CounterBased,
    /// A damaged Google Authenticator export.
    Unreadable,
}

/// One code found in a scanned QR code, without its secret.
#[derive(Clone, Debug, uniffi::Record)]
pub struct ScannedCodeView {
    /// The issuer ("Lumen Bank"), possibly empty.
    pub issuer: String,
    /// The account, possibly empty.
    pub account: String,
    /// Digits per code (5 for Steam).
    pub digits: u32,
    /// Seconds per code.
    pub period: u32,
    /// An existing item without a code that looks like this account
    /// (same title as the issuer), suggested as the place to add it.
    pub suggested_item: Option<String>,
    /// That item's title.
    pub suggested_title: Option<String>,
    /// The tile letter for the code's title.
    pub tile_letter: String,
    /// The tile colour index for the code's title.
    pub tile_hue: u32,
}

/// What reading a QR code found.
#[derive(Clone, Debug, uniffi::Record)]
pub struct ScanPreview {
    /// The codes, in the QR code's order. Empty when `problem` is set.
    pub codes: Vec<ScannedCodeView>,
    /// Why nothing was found.
    pub problem: Option<ScanProblem>,
}

/// Where one scanned code goes: onto an existing item, or a new one.
#[derive(Clone, Debug, uniffi::Record)]
pub struct ScanTarget {
    /// Index into `ScanPreview::codes`.
    pub index: u32,
    /// The item to add the code to; `None` makes a new login item.
    pub item_id: Option<String>,
}

/// A passkey that can answer a sign-in request.
#[derive(Clone, Debug, uniffi::Record)]
pub struct PasskeyMatch {
    /// The item holding it.
    pub item_id: String,
    /// The item's title.
    pub title: String,
    /// The passkey's account name.
    pub username: String,
    /// Base64url credential ID.
    pub credential_id: String,
    /// Whether the phone can sign with it (P-256 or Ed25519 key).
    pub supported: bool,
}

/// A request to create a passkey, already checked against the caller.
#[derive(Clone, Debug, uniffi::Record)]
pub struct PasskeyCreate {
    /// Relying party ID ("example.com").
    pub rp_id: String,
    /// The site's display name for itself.
    pub rp_name: String,
    /// The site's user ID, base64url.
    pub user_id: String,
    /// The account name.
    pub user_name: String,
    /// Requested COSE algorithms in order of preference.
    pub algorithms: Vec<i64>,
    /// The client data JSON (empty when only a hash is known).
    pub client_data_json: String,
    /// The client data hash a privileged browser supplied.
    pub client_data_hash: Option<Vec<u8>>,
    /// The origin shown on a new item ("https://example.com").
    pub origin: String,
}

/// A new passkey: where it was stored and the response for the caller.
#[derive(Clone, Debug, uniffi::Record)]
pub struct PasskeyCreated {
    /// The item that now holds the passkey.
    pub item_id: String,
    /// The registration response JSON.
    pub response_json: String,
}

/// The desktop's password quality bands.
#[derive(Clone, Copy, Debug, PartialEq, Eq, uniffi::Enum)]
pub enum PasswordQuality {
    /// Empty or trivial.
    Bad,
    /// Under 40 bits.
    Poor,
    /// Under 75 bits.
    Weak,
    /// Under 100 bits.
    Good,
    /// 100 bits or more.
    Excellent,
}

impl From<Quality> for PasswordQuality {
    fn from(quality: Quality) -> Self {
        match quality {
            Quality::Bad => Self::Bad,
            Quality::Poor => Self::Poor,
            Quality::Weak => Self::Weak,
            Quality::Good => Self::Good,
            Quality::Excellent => Self::Excellent,
        }
    }
}

/// What kind of value a field holds, for how the app shows it.
#[derive(Clone, Copy, Debug, PartialEq, Eq, uniffi::Enum)]
pub enum FieldKind {
    /// Plain text.
    Text,
    /// Username or email: shown left-to-right.
    Username,
    /// A password or other protected value: shown as dots.
    Secret,
    /// A web address.
    Url,
    /// Notes (several lines).
    Notes,
}

/// The vault's name and size.
#[derive(Clone, Debug, uniffi::Record)]
pub struct VaultInfo {
    /// Database name (may be empty).
    pub name: String,
    /// Items outside the recycle bin.
    pub item_count: u32,
    /// Argon2 memory, MiB (0 for AES-KDF).
    pub kdf_memory_mib: u64,
}

/// One row of a list: display data only.
#[derive(Clone, Debug, uniffi::Record)]
pub struct ItemSummary {
    /// UUID, hyphenated.
    pub id: String,
    /// Title.
    pub title: String,
    /// The type's main visible field (username, cardholder, network...);
    /// empty when that field is protected.
    pub subtitle: String,
    /// The subtitle is an address, a number or a name in Latin script
    /// that stays left-to-right in Arabic.
    pub subtitle_is_ltr: bool,
    /// Host of the URL, if any.
    pub host: Option<String>,
    /// The `Qafl type` id (`login`, `card`, ...).
    pub type_id: String,
    /// The tile's letter.
    pub tile_letter: String,
    /// The tile's hue, 0 to 7 (the desktop palette).
    pub tile_hue: u8,
    /// Tagged Favorite.
    pub favorite: bool,
    /// Has a one-time code.
    pub has_code: bool,
    /// Has a KeePassXC passkey.
    pub has_passkey: bool,
    /// The field the row's copy button copies (`Password`, `Card number`...).
    pub copy_key: String,
    /// Name of the folder holding the item (empty for the root).
    pub folder: String,
    /// Tags other than Favorite.
    pub tags: Vec<String>,
    /// Last modification, Unix seconds.
    pub modified_unix: i64,
    /// Last use (access), Unix seconds.
    pub used_unix: i64,
}

/// One field on the item page.
#[derive(Clone, Debug, uniffi::Record)]
pub struct FieldView {
    /// The attribute key (`UserName`, `Password`, `Card number`...).
    pub key: String,
    /// The value when it is not protected; `None` for a secret.
    pub value: Option<String>,
    /// Protected: the app shows dots and fetches the value on demand.
    pub protected: bool,
    /// How to show it.
    pub kind: FieldKind,
}

/// A passkey saved on an item.
#[derive(Clone, Debug, uniffi::Record)]
pub struct PasskeyView {
    /// The website the passkey is for.
    pub relying_party: String,
    /// The account name.
    pub username: String,
}

/// Everything the item page shows, without secrets.
#[derive(Clone, Debug, uniffi::Record)]
pub struct ItemDetail {
    /// The list data.
    pub summary: ItemSummary,
    /// Fields in display order (type fields first, custom fields after).
    pub fields: Vec<FieldView>,
    /// The URL field, if any (not a secret unless protected).
    pub url: Option<String>,
    /// Notes, when not protected.
    pub notes: Option<String>,
    /// Notes exist but are protected.
    pub notes_protected: bool,
    /// The passkey, if any.
    pub passkey: Option<PasskeyView>,
    /// Attachment names.
    pub attachments: Vec<String>,
    /// Creation, Unix seconds.
    pub created_unix: i64,
    /// Expiry, Unix seconds, when the item expires.
    pub expires_unix: Option<i64>,
    /// Number of history versions.
    pub history_count: u32,
}

/// The password's health, for the item page's strength word and note.
#[derive(Clone, Debug, uniffi::Record)]
pub struct ItemHealth {
    /// Strength band, `None` without a password.
    pub quality: Option<PasswordQuality>,
    /// How many other items share this password.
    pub reused_with: u32,
    /// The site supports one-time codes and none is saved.
    pub missing_code: bool,
}

/// A one-time code. `code` and `next_code` are secrets: wipe them.
#[derive(Clone, Debug, uniffi::Record)]
pub struct CodeView {
    /// The code, UTF-8.
    pub code: Vec<u8>,
    /// The next code (the Codes tab copies it in the last 5 seconds).
    pub next_code: Vec<u8>,
    /// Seconds until the next code.
    pub remaining: u32,
    /// Seconds per code.
    pub period: u32,
    /// A Steam code (5 characters, shown as is).
    pub steam: bool,
}

/// The Safety tab's data.
#[derive(Clone, Debug, uniffi::Record)]
pub struct SafetyView {
    /// 0 to 100; `None` when no item has a password.
    pub score: Option<u8>,
    /// Items with a password.
    pub eligible: u32,
    /// Items that need attention.
    pub attention: u32,
    /// Groups of item ids sharing a password, largest first.
    pub reused: Vec<Vec<String>>,
    /// Items with weak passwords.
    pub weak: Vec<String>,
    /// Expired items.
    pub expired: Vec<String>,
    /// Items expiring within 30 days.
    pub expiring: Vec<String>,
    /// Passwords unchanged for a year.
    pub old: Vec<String>,
    /// Logins for sites that offer codes, without one.
    pub no_code: Vec<String>,
    /// Logins for sites that offer passkeys, without one.
    pub no_passkey: Vec<String>,
}

/// Password generator options.
#[derive(Clone, Debug, uniffi::Record)]
pub struct GeneratorOptions {
    /// Length in characters.
    pub length: u32,
    /// a-z.
    pub lower: bool,
    /// A-Z.
    pub upper: bool,
    /// 0-9.
    pub digits: bool,
    /// Symbols.
    pub symbols: bool,
    /// Leave out look-alike characters.
    pub exclude_look_alike: bool,
}

/// Passphrase options.
#[derive(Clone, Debug, uniffi::Record)]
pub struct PassphraseSettings {
    /// Number of words.
    pub words: u32,
    /// Text between words.
    pub separator: String,
    /// Capitalise each word.
    pub capitalize: bool,
}

struct State {
    vault: Vault,
    key: CompositeKey,
    search: SearchIndex,
    domains: DomainIndex,
    revision: u64,
    safety: Option<Arc<SafetyAnalysis>>,
}

impl State {
    /// Rebuild the indexes after a change (search, autofill matching, Safety).
    fn rebuild(&mut self) {
        self.search = SearchIndex::build(&self.vault);
        self.domains = DomainIndex::build(&self.vault);
        self.revision = self.revision.wrapping_add(1);
        self.safety = None;
    }
}

/// What a merge with another copy of the vault file changed.
#[derive(Debug, Clone, uniffi::Record)]
pub struct MergeView {
    /// Items and folders added from the other copy.
    pub added: u32,
    /// Items and folders whose content changed.
    pub modified: u32,
    /// Items and folders moved.
    pub moved: u32,
    /// Items and folders removed by the other copy's deletions.
    pub deleted: u32,
    /// Whether anything changed at all.
    pub changed: bool,
}

/// One field as the editor shows it. Values are bytes (secrets are wiped
/// by the app after use).
#[derive(Debug, Clone, uniffi::Record)]
pub struct EditField {
    /// The desktop's key ("UserName", "Card number", or a custom name).
    pub key: String,
    /// UTF-8 value.
    pub value: Vec<u8>,
    /// Whether the value is protected (hidden, encrypted in memory).
    pub protected: bool,
}

/// Everything the editor changes on an item (MOBILE.md section 5.6).
#[derive(Debug, Clone, uniffi::Record)]
pub struct ItemEdit {
    /// The title.
    pub title: String,
    /// Username, password, type fields and custom fields, in order.
    pub fields: Vec<EditField>,
    /// The website (empty for none).
    pub url: String,
    /// The notes (UTF-8, may be protected).
    pub notes: Vec<u8>,
    /// An `otpauth://` URI or a bare base32 secret; empty removes the code.
    pub otp: Vec<u8>,
    /// Favorite (the desktop's reserved "Favorite" tag).
    pub favorite: bool,
}

/// A folder (group) the item can live in.
#[derive(Debug, Clone, uniffi::Record)]
pub struct FolderView {
    /// Group UUID.
    pub id: String,
    /// "Banking / Cards", from the root down (the root itself is empty).
    pub path: String,
}

/// One earlier version of an item (password history).
#[derive(Debug, Clone, uniffi::Record)]
pub struct HistoryView {
    /// When this version was replaced, Unix seconds.
    pub modified_unix: i64,
    /// Whether this version's password differs from the next one.
    pub password_changed: bool,
}

/// Desktop's reserved tag for favorites (QaflLayout_p.h, FavoriteTag).
const FAVORITE_TAG: &str = "Favorite";

fn set_favorite_tag(entry: &mut Entry, favorite: bool) {
    let mut tags: Vec<String> = split_tags(&entry.tags)
        .filter(|t| !t.eq_ignore_ascii_case(FAVORITE_TAG))
        .map(str::to_owned)
        .collect();
    if favorite {
        tags.push(FAVORITE_TAG.to_owned());
    }
    entry.tags = tags.join(",");
}

fn passkey_error(error: passkey::PasskeyError) -> QaflError {
    match error {
        passkey::PasskeyError::UnsupportedAlgorithm | passkey::PasskeyError::UnsupportedKey => {
            QaflError::UnsupportedPasskey
        }
        passkey::PasskeyError::InvalidRequest => QaflError::Invalid {
            reason: "invalid passkey request".to_owned(),
        },
        passkey::PasskeyError::Random => QaflError::Invalid {
            reason: "random source failed".to_owned(),
        },
    }
}

fn client_data(json: String, hash: Option<Vec<u8>>) -> Result<passkey::ClientData> {
    let hash = match hash {
        Some(bytes) => {
            Some(
                <[u8; 32]>::try_from(bytes.as_slice()).map_err(|_| QaflError::Invalid {
                    reason: "client data hash must be 32 bytes".to_owned(),
                })?,
            )
        }
        None => None,
    };
    Ok(passkey::ClientData { json, hash })
}

fn scanned(text: Vec<u8>) -> std::result::Result<Vec<scan::ScannedCode>, scan::ScanProblem> {
    let text = Zeroizing::new(text);
    let text = std::str::from_utf8(&text).map_err(|_| scan::ScanProblem::NotACode)?;
    scan::parse_scanned(text)
}

fn scan_problem(problem: scan::ScanProblem) -> ScanProblem {
    match problem {
        scan::ScanProblem::NotACode => ScanProblem::NotACode,
        scan::ScanProblem::CounterBased => ScanProblem::CounterBased,
        scan::ScanProblem::Unreadable => ScanProblem::Unreadable,
    }
}

fn utf8(bytes: Vec<u8>) -> Result<Zeroizing<String>> {
    password_from(bytes)
}

/// Apply an edit to an entry. Unknown fields not in the edit are left as
/// they are (attachments, passkeys, links, custom data), so nothing the
/// phone does not show is lost.
fn apply_edit(vault: &Vault, entry: &mut Entry, edit: ItemEdit) -> Result<()> {
    entry.set_title(edit.title);
    let url = edit.url.trim().to_owned();
    entry.set_url(url);
    let notes = utf8(edit.notes)?;
    let notes_protected = field_protected(vault, entry, "Notes");
    entry.set_field_protected("Notes", notes.as_str(), notes_protected);
    let shown: Vec<String> = edit.fields.iter().map(|f| f.key.clone()).collect();
    for field in edit.fields {
        let value = utf8(field.value)?;
        if matches!(field.key.as_str(), "Title" | "URL" | "Notes") || is_hidden_key(&field.key) {
            continue;
        }
        entry.set_field_protected(
            &field.key,
            value.as_str(),
            field.protected || field.key == "Password",
        );
    }
    // Custom fields the editor removed: drop them (standard ones are kept, empty).
    let removable: Vec<String> = entry
        .fields
        .iter()
        .filter(|f| {
            !matches!(
                f.key.as_str(),
                "Title" | "UserName" | "Password" | "URL" | "Notes"
            ) && !is_hidden_key(&f.key)
                && !item_type::detect(entry)
                    .fields
                    .iter()
                    .any(|t| t.name == f.key)
                && !shown.contains(&f.key)
        })
        .map(|f| f.key.clone())
        .collect();
    entry.fields.retain(|f| !removable.contains(&f.key));
    let otp = utf8(edit.otp)?;
    let otp = otp.trim();
    if otp.is_empty() {
        if totp::has_totp(entry) {
            totp::write_to_entry(entry, None);
        }
    } else {
        let settings = totp::parse_otpauth(otp)
            .or_else(|| Some(totp::TotpSettings::new(otp)))
            .filter(totp::TotpSettings::is_valid)
            .ok_or(QaflError::Invalid {
                reason: "not a one-time code secret".to_owned(),
            })?;
        // Everything counts: the same secret with another algorithm gives other codes.
        if totp::from_entry(entry).as_ref() != Some(&settings) {
            totp::write_to_entry(entry, Some(&settings));
        }
    }
    set_favorite_tag(entry, edit.favorite);
    Ok(())
}

fn folder_paths(group: &Group, prefix: &str, bin: Option<Uuid>, out: &mut Vec<FolderView>) {
    if Some(group.uuid) == bin {
        return;
    }
    out.push(FolderView {
        id: group.uuid.to_string(),
        path: prefix.to_owned(),
    });
    for child in &group.children {
        let path = if prefix.is_empty() {
            child.name.clone()
        } else {
            format!("{prefix} / {}", child.name)
        };
        folder_paths(child, &path, bin, out);
    }
}

/// An open vault. Every method fails with [`QaflError::Locked`] after
/// [`QaflVault::lock`].
#[derive(uniffi::Object)]
pub struct QaflVault {
    state: RwLock<Option<State>>,
    /// Serializes concurrent `safety()` runs without blocking reads or writes on `state`.
    /// Lock ordering: always acquire `safety_lock` before `state`.
    safety_lock: Mutex<()>,
    timings: UnlockTimings,
}

/// How long the phases of the last unlock took, in milliseconds. Times only:
/// the app logs them to find slow steps; they say nothing about the contents.
#[derive(Clone, Copy, Debug, Default, PartialEq, uniffi::Record)]
pub struct UnlockTimings {
    /// Reading the outer header.
    pub header_ms: f64,
    /// Key derivation (Argon2 or AES-KDF).
    pub kdf_ms: f64,
    /// HMAC checks, outer cipher and gzip.
    pub decrypt_ms: f64,
    /// Inner header and XML.
    pub parse_ms: f64,
    /// Search and autofill indexes.
    pub index_ms: f64,
}

fn millis(d: std::time::Duration) -> f64 {
    d.as_secs_f64() * 1000.0
}

fn password_from(mut bytes: Vec<u8>) -> Result<Zeroizing<String>> {
    let text = match std::str::from_utf8(&bytes) {
        Ok(text) => Zeroizing::new(text.to_owned()),
        Err(_) => {
            bytes.zeroize();
            return Err(QaflError::Invalid {
                reason: "password is not UTF-8".to_owned(),
            });
        }
    };
    bytes.zeroize();
    Ok(text)
}

fn parse_id(id: &str) -> Result<Uuid> {
    id.parse().map_err(|_| QaflError::NotFound)
}

fn secret_bytes(value: &str) -> Vec<u8> {
    value.as_bytes().to_vec()
}

fn recycle_bin(vault: &Vault) -> Option<Uuid> {
    vault
        .metadata
        .recycle_bin_enabled
        .then_some(vault.metadata.recycle_bin_uuid)
        .filter(|uuid| !uuid.is_nil())
}

/// Walk entries outside the recycle bin with their group.
fn for_each_entry<'a>(vault: &'a Vault, mut visit: impl FnMut(&'a Entry, &'a Group)) {
    fn walk<'a>(group: &'a Group, bin: Option<Uuid>, visit: &mut impl FnMut(&'a Entry, &'a Group)) {
        if Some(group.uuid) == bin {
            return;
        }
        for entry in &group.entries {
            visit(entry, group);
        }
        for child in &group.children {
            walk(child, bin, visit);
        }
    }
    walk(&vault.root_group, recycle_bin(vault), &mut visit);
}

fn take_entry(group: &mut Group, uuid: &Uuid) -> Option<Entry> {
    if let Some(pos) = group.entries.iter().position(|e| &e.uuid == uuid) {
        return Some(group.entries.remove(pos));
    }
    group
        .children
        .iter_mut()
        .find_map(|child| take_entry(child, uuid))
}

fn find_with_group<'a>(vault: &'a Vault, uuid: &Uuid) -> Option<(&'a Entry, &'a Group)> {
    let mut found = None;
    for_each_entry(vault, |entry, group| {
        if found.is_none() && &entry.uuid == uuid {
            found = Some((entry, group));
        }
    });
    found
}

/// Where a new password waits, protected, while the person is changing it on the site. It is in
/// the vault, not in memory: the vault locks behind a browser, and Android may end the app.
const NEW_PASSWORD_ATTRIBUTE: &str = "Qafl new password";

/// The new password that waits in `entry`, unless it is the one in use already.
fn waiting_password(entry: &Entry) -> Option<&str> {
    entry
        .field_value(NEW_PASSWORD_ATTRIBUTE)
        .filter(|new| !new.is_empty() && *new != entry.password())
}

/// Forget the waiting password, in the versions the item keeps as well.
fn forget_waiting_password(entry: &mut Entry) {
    entry.fields.retain(|f| f.key != NEW_PASSWORD_ATTRIBUTE);
    for old in &mut entry.history {
        old.fields.retain(|f| f.key != NEW_PASSWORD_ATTRIBUTE);
    }
}

/// The end date an item gets with a new password: as far away as the last one was when its
/// password was set, or a year when that says nothing. `None` for an item without an end date,
/// or one whose date is not near yet.
fn renewed_expiry(entry: &Entry, now: i64) -> Option<i64> {
    const DAY: i64 = 86_400;
    let expiry = entry.times.expiry_time.to_unix();
    if !entry.times.expires || expiry > now + safety::EXPIRING_WITHIN_DAYS * DAY {
        return None;
    }
    let span = expiry - safety::password_changed_at(entry).to_unix();
    Some(
        now + if span > safety::EXPIRING_WITHIN_DAYS * DAY {
            span
        } else {
            365 * DAY
        },
    )
}

fn is_hidden_key(key: &str) -> bool {
    matches!(
        key,
        "Title"
            | "URL"
            | "Notes"
            | TYPE_ATTRIBUTE
            | totp::ATTRIBUTE_OTP
            | totp::ATTRIBUTE_SEED
            | totp::ATTRIBUTE_SETTINGS
            | NEW_PASSWORD_ATTRIBUTE
    ) || key.starts_with("KPEX_PASSKEY")
        || key.starts_with("TimeOtp-")
        || key.starts_with(domain::ADDITIONAL_URL_PREFIX)
}

fn field_protected(vault: &Vault, entry: &Entry, key: &str) -> bool {
    let protection = &vault.metadata.memory_protection;
    let implied = match key {
        "Title" => protection.protect_title,
        "UserName" => protection.protect_user_name,
        "Password" => true,
        "URL" => protection.protect_url,
        "Notes" => protection.protect_notes,
        _ => false,
    };
    implied || entry.fields.iter().any(|f| f.key == key && f.protected)
}

fn summary(vault: &Vault, entry: &Entry, group: &Group) -> ItemSummary {
    let item_type = item_type::detect(entry);
    let keys = item_type::keys(item_type);
    let subtitle_key = keys.subtitle;
    let subtitle = if field_protected(vault, entry, subtitle_key) || subtitle_key == "Notes" {
        String::new()
    } else {
        entry.field_value(subtitle_key).unwrap_or("").to_owned()
    };
    let subtitle_is_ltr = matches!(
        subtitle_key,
        "UserName" | "Email" | "Network name" | "Hostname" | "Key ID"
    ) || subtitle.chars().all(|c| c.is_ascii() || !c.is_alphabetic());
    let mut copy_key = keys.secret;
    if entry.field_value(copy_key).is_none_or(str::is_empty) && copy_key != "Password" {
        copy_key = "Password";
    }
    let mut favorite = false;
    let mut tags = Vec::new();
    for tag in split_tags(&entry.tags) {
        if tag.eq_ignore_ascii_case("favorite") {
            favorite = true;
        } else {
            tags.push(tag.to_owned());
        }
    }
    let title = entry.title();
    ItemSummary {
        id: entry.uuid.to_string(),
        title: title.to_owned(),
        subtitle,
        subtitle_is_ltr,
        host: domain::url_host(entry.url()),
        type_id: item_type.id.to_owned(),
        tile_letter: tile::letter(title),
        tile_hue: tile::hue(title) as u8,
        favorite,
        has_code: totp::has_totp(entry),
        has_passkey: item_type::passkey_info(entry).is_some(),
        copy_key: copy_key.to_owned(),
        folder: if group.uuid == vault.root_group.uuid {
            String::new()
        } else {
            group.name.clone()
        },
        tags,
        modified_unix: entry.times.last_modification_time.to_unix(),
        used_unix: entry
            .times
            .last_access_time
            .max(entry.times.last_modification_time)
            .to_unix(),
    }
}

fn kind_of(key: &str, protected: bool) -> FieldKind {
    if protected {
        return FieldKind::Secret;
    }
    match key {
        "UserName" | "Email" | "Phone" | "IBAN" | "SWIFT/BIC" | "Hostname" | "Network name"
        | "Key ID" => FieldKind::Username,
        _ => FieldKind::Text,
    }
}

fn detail(vault: &Vault, entry: &Entry, group: &Group) -> ItemDetail {
    let item_type = item_type::detect(entry);
    let mut order: Vec<&str> = Vec::new();
    if matches!(item_type.id, "login" | "api-key" | "wifi" | "server") {
        order.extend(["UserName", "Password"]);
    }
    order.extend(item_type.fields.iter().map(|f| f.name));
    if !matches!(item_type.id, "login" | "api-key" | "wifi" | "server") {
        order.extend(["UserName", "Password"]);
    }
    let mut fields = Vec::new();
    let mut push = |key: &str| {
        if fields.iter().any(|f: &FieldView| f.key == key) {
            return;
        }
        let Some(value) = entry.field_value(key) else {
            return;
        };
        if value.is_empty() {
            return; // Empty fields are hidden in view mode.
        }
        let protected = field_protected(vault, entry, key);
        fields.push(FieldView {
            key: key.to_owned(),
            value: (!protected).then(|| value.to_owned()),
            protected,
            kind: kind_of(key, protected),
        });
    };
    for key in &order {
        push(key);
    }
    for field in &entry.fields {
        if !is_hidden_key(&field.key) {
            push(&field.key);
        }
    }
    let notes = entry.notes();
    let notes_protected = !notes.is_empty() && field_protected(vault, entry, "Notes");
    let url = entry.url();
    ItemDetail {
        summary: summary(vault, entry, group),
        fields,
        url: (!url.is_empty() && !field_protected(vault, entry, "URL")).then(|| url.to_owned()),
        notes: (!notes.is_empty() && !notes_protected).then(|| notes.to_owned()),
        notes_protected,
        passkey: item_type::passkey_info(entry).map(|p| PasskeyView {
            relying_party: p.relying_party,
            username: p.username,
        }),
        attachments: entry.attachments.iter().map(|a| a.key.clone()).collect(),
        created_unix: entry.times.creation_time.to_unix(),
        expires_unix: entry
            .times
            .expires
            .then(|| entry.times.expiry_time.to_unix()),
        history_count: entry.history.len() as u32,
    }
}

fn ids(list: &[Uuid]) -> Vec<String> {
    list.iter().map(Uuid::to_string).collect()
}

/// Escape a value for the `WIFI:` QR format.
fn wifi_escape(value: &str) -> String {
    let mut out = String::with_capacity(value.len());
    for c in value.chars() {
        if matches!(c, '\\' | ';' | ',' | ':' | '"') {
            out.push('\\');
        }
        out.push(c);
    }
    out
}

fn safety_view(report: &SafetyReport) -> SafetyView {
    SafetyView {
        score: report.score,
        eligible: report.eligible as u32,
        attention: report.attention as u32,
        reused: report.reused.iter().map(|group| ids(group)).collect(),
        weak: report.weak.iter().map(|(id, _)| id.to_string()).collect(),
        expired: ids(&report.expired),
        expiring: ids(&report.expiring),
        old: ids(&report.old),
        no_code: ids(&report.no_code),
        no_passkey: ids(&report.no_passkey),
    }
}

enum SafetyPlan {
    Cached(Arc<SafetyAnalysis>),
    Run {
        revision: u64,
        snapshot: SafetySnapshot,
    },
}

struct SingleEntryHealthInput {
    password: SecretString,
    url: String,
    has_code: bool,
    has_passkey: bool,
    is_login: bool,
    exclude_from_reports: bool,
}

enum HealthLookup {
    Cached(ItemHealth),
    Single(SingleEntryHealthInput),
}

impl QaflVault {
    fn new(vault: Vault, key: CompositeKey) -> Arc<Self> {
        Self::new_timed(vault, key, OpenTimings::default())
    }

    fn new_timed(vault: Vault, key: CompositeKey, open: OpenTimings) -> Arc<Self> {
        let started = std::time::Instant::now();
        let search = SearchIndex::build(&vault);
        let domains = DomainIndex::build(&vault);
        let timings = UnlockTimings {
            header_ms: millis(open.header),
            kdf_ms: millis(open.kdf),
            decrypt_ms: millis(open.decrypt),
            parse_ms: millis(open.parse),
            index_ms: millis(started.elapsed()),
        };
        Arc::new(Self {
            state: RwLock::new(Some(State {
                vault,
                key,
                search,
                domains,
                revision: 0,
                safety: None,
            })),
            safety_lock: Mutex::new(()),
            timings,
        })
    }

    fn read_state(&self) -> RwLockReadGuard<'_, Option<State>> {
        self.state
            .read()
            .unwrap_or_else(|poisoned| poisoned.into_inner())
    }

    fn write_state(&self) -> RwLockWriteGuard<'_, Option<State>> {
        self.state
            .write()
            .unwrap_or_else(|poisoned| poisoned.into_inner())
    }

    fn with_read<T>(&self, f: impl FnOnce(&State) -> Result<T>) -> Result<T> {
        let guard = self.read_state();
        let state = guard.as_ref().ok_or(QaflError::Locked)?;
        f(state)
    }

    fn with_write<T>(&self, f: impl FnOnce(&mut State) -> Result<T>) -> Result<T> {
        let mut guard = self.write_state();
        let state = guard.as_mut().ok_or(QaflError::Locked)?;
        f(state)
    }

    fn merge_copy(
        &self,
        other: &[u8],
        key: &CompositeKey,
        max_kdf_memory_mib: u64,
    ) -> Result<MergeView> {
        let theirs = Vault::open_with_memory_limit(
            other,
            key,
            max_kdf_memory_mib.saturating_mul(1024 * 1024),
        )?;
        self.with_write(|state| {
            let summary = state.vault.merge_from(&theirs, MergeMode::Synchronize);
            let changed = summary.changed();
            if changed {
                state.rebuild();
            }
            Ok(MergeView {
                added: summary.added as u32,
                modified: summary.modified as u32,
                moved: summary.moved as u32,
                deleted: summary.deleted as u32,
                changed,
            })
        })
    }
}

/// The key made of a password (UTF-8 bytes, wiped here) and an
/// optional key file, in KeePassXC's order.
fn composite_key(password: Option<Vec<u8>>, key_file: Option<Vec<u8>>) -> Result<CompositeKey> {
    let mut key = CompositeKey::new();
    if let Some(password) = password {
        key.add_password(&password_from(password)?);
    }
    if let Some(mut bytes) = key_file {
        let added = key.add_keyfile(&bytes);
        bytes.zeroize();
        added?;
    }
    Ok(key)
}

#[uniffi::export]
impl QaflVault {
    /// Open a vault file with a password (UTF-8 bytes, wiped here) and
    /// an optional key file. Refuses before deriving when the vault's
    /// Argon2 memory is above `max_kdf_memory_mib`.
    #[uniffi::constructor]
    pub fn unlock(
        file: Vec<u8>,
        password: Option<Vec<u8>>,
        key_file: Option<Vec<u8>>,
        max_kdf_memory_mib: u64,
    ) -> Result<Arc<Self>> {
        let key = composite_key(password, key_file)?;
        let (vault, open) =
            Vault::open_timed(&file, &key, max_kdf_memory_mib.saturating_mul(1024 * 1024))?;
        Ok(Self::new_timed(vault, key, open))
    }

    /// Open a vault file with the raw composite key that
    /// [`QaflVault::raw_key`] returned (after a biometric unlock).
    #[uniffi::constructor]
    pub fn unlock_with_raw_key(
        file: Vec<u8>,
        mut raw_key: Vec<u8>,
        max_kdf_memory_mib: u64,
    ) -> Result<Arc<Self>> {
        let Ok(raw): std::result::Result<[u8; 32], _> = raw_key.as_slice().try_into() else {
            raw_key.zeroize();
            return Err(QaflError::Invalid {
                reason: "raw key must be 32 bytes".to_owned(),
            });
        };
        let mut raw = Zeroizing::new(raw);
        raw_key.zeroize();
        let key = CompositeKey::from_raw(&raw);
        raw.zeroize();
        let (vault, open) =
            Vault::open_timed(&file, &key, max_kdf_memory_mib.saturating_mul(1024 * 1024))?;
        Ok(Self::new_timed(vault, key, open))
    }

    /// A new, empty vault (MOBILE.md §5.8): Argon2id with `memory_mib`
    /// and `iterations`, ChaCha20, gzip. Save it with [`QaflVault::save`].
    #[uniffi::constructor]
    pub fn create(
        name: String,
        password: Vec<u8>,
        memory_mib: u32,
        iterations: u32,
    ) -> Result<Arc<Self>> {
        let password = password_from(password)?;
        let kdf = KdfSettings::Argon2id(Argon2Settings {
            salt: None,
            version: 0x13,
            iterations: u64::from(iterations.max(1)),
            memory_kib: u64::from(memory_mib.max(8)) * 1024,
            parallelism: 2,
        });
        let mut vault = Vault::create(Cipher::ChaCha20, Compression::GZip, kdf)?;
        vault.metadata.name = name.clone();
        vault.root_group.name = if name.is_empty() {
            "Root".to_owned()
        } else {
            name
        };
        vault.metadata.recycle_bin_enabled = true;
        Ok(Self::new(vault, CompositeKey::password(&password)))
    }

    /// Wipe the decrypted vault and the key. Every later call fails with
    /// [`QaflError::Locked`].
    pub fn lock(&self) {
        let mut guard = self.write_state();
        *guard = None;
    }

    /// Whether [`QaflVault::lock`] was called.
    pub fn is_locked(&self) -> bool {
        self.read_state().is_none()
    }

    /// The raw composite key (32 bytes, secret: the app wraps it with a
    /// Keystore key that needs a biometric, then wipes it).
    pub fn raw_key(&self) -> Result<Vec<u8>> {
        self.with_read(|state| Ok(state.key.raw_bytes().to_vec()))
    }

    /// The encrypted file bytes to write (fresh seeds and IVs).
    pub fn save(&self) -> Result<Vec<u8>> {
        self.with_read(|state| Ok(state.vault.save(&state.key)?))
    }

    /// Name and size.
    pub fn info(&self) -> Result<VaultInfo> {
        self.with_read(|state| {
            Ok(VaultInfo {
                name: state.vault.metadata.name.clone(),
                item_count: state.search.len() as u32,
                kdf_memory_mib: state.vault.kdf_settings().memory_bytes() / (1024 * 1024),
            })
        })
    }

    /// Every item outside the recycle bin.
    pub fn items(&self) -> Result<Vec<ItemSummary>> {
        self.with_read(|state| {
            let mut out = Vec::with_capacity(state.search.len());
            for_each_entry(&state.vault, |entry, group| {
                out.push(summary(&state.vault, entry, group))
            });
            Ok(out)
        })
    }

    /// How long the phases of this vault's unlock took (times only).
    pub fn unlock_timings(&self) -> UnlockTimings {
        self.timings
    }

    /// Item ids matching `query`, best first.
    pub fn search(&self, query: String, limit: u32) -> Result<Vec<String>> {
        self.with_read(|state| Ok(ids(&state.search.search(&query, limit as usize))))
    }

    /// The item page's data (no secrets).
    pub fn item(&self, id: String) -> Result<ItemDetail> {
        let uuid = parse_id(&id)?;
        self.with_read(|state| {
            let (entry, group) = find_with_group(&state.vault, &uuid).ok_or(QaflError::NotFound)?;
            Ok(detail(&state.vault, entry, group))
        })
    }

    /// One field's value for one action (copy, reveal, fill). Secret:
    /// the app wipes the bytes after use.
    pub fn field_value(&self, id: String, key: String) -> Result<Vec<u8>> {
        let uuid = parse_id(&id)?;
        self.with_read(|state| {
            let entry = state
                .vault
                .find_entry_by_uuid(&uuid)
                .ok_or(QaflError::NotFound)?;
            let value = entry.field_value(&key).ok_or(QaflError::NotFound)?;
            Ok(secret_bytes(value))
        })
    }

    /// The values the editor starts from (secrets included, for editing).
    pub fn edit_values(&self, id: String) -> Result<ItemEdit> {
        let uuid = parse_id(&id)?;
        self.with_read(|state| {
            let entry = state
                .vault
                .find_entry_by_uuid(&uuid)
                .ok_or(QaflError::NotFound)?;
            let item_type = item_type::detect(entry);
            let mut keys: Vec<&str> = vec!["UserName", "Password"];
            keys.extend(item_type.fields.iter().map(|f| f.name));
            for field in &entry.fields {
                if !is_hidden_key(&field.key)
                    && !keys.contains(&field.key.as_str())
                    && field.key != "Title"
                    && field.key != "URL"
                    && field.key != "Notes"
                {
                    keys.push(&field.key);
                }
            }
            let fields = keys
                .iter()
                .map(|key| EditField {
                    key: (*key).to_owned(),
                    value: secret_bytes(entry.field_value(key).unwrap_or("")),
                    protected: field_protected(&state.vault, entry, key)
                        || item_type
                            .fields
                            .iter()
                            .any(|t| t.name == *key && t.protected),
                })
                .collect();
            let otp = totp::from_entry(entry)
                .map(|t| secret_bytes(t.to_uri(entry.title(), entry.username()).as_str()))
                .unwrap_or_default();
            Ok(ItemEdit {
                title: entry.title().to_owned(),
                fields,
                url: entry.url().to_owned(),
                notes: secret_bytes(entry.notes()),
                otp,
                favorite: split_tags(&entry.tags).any(|t| t.eq_ignore_ascii_case(FAVORITE_TAG)),
            })
        })
    }

    /// Save an edit (the previous version goes to history, as on desktop).
    /// Returns whether anything changed.
    pub fn update_item(&self, id: String, edit: ItemEdit) -> Result<bool> {
        let uuid = parse_id(&id)?;
        self.with_write(|state| {
            let mut entry = state
                .vault
                .find_entry_by_uuid(&uuid)
                .ok_or(QaflError::NotFound)?
                .clone();
            apply_edit(&state.vault, &mut entry, edit)?;
            let changed = state.vault.edit_entry(&uuid, |e| {
                *e = Entry {
                    history: e.history.clone(),
                    ..entry
                }
            })?;
            if changed {
                state.rebuild();
            }
            Ok(changed)
        })
    }

    /// Keep `password` with the item while the person changes it on the site. The item's own
    /// password stays what it is until [`Self::confirm_password`].
    pub fn stage_password(&self, id: String, password: Vec<u8>) -> Result<()> {
        let uuid = parse_id(&id)?;
        let password = utf8(password)?;
        self.with_write(|state| {
            state.vault.edit_entry(&uuid, |e| {
                e.set_field_protected(NEW_PASSWORD_ATTRIBUTE, password.as_str(), true);
            })?;
            state.rebuild();
            Ok(())
        })
    }

    /// The new password that waits with the item, or nothing.
    pub fn staged_password(&self, id: String) -> Result<Vec<u8>> {
        let uuid = parse_id(&id)?;
        self.with_read(|state| {
            let entry = state
                .vault
                .find_entry_by_uuid(&uuid)
                .ok_or(QaflError::NotFound)?;
            Ok(secret_bytes(waiting_password(entry).unwrap_or("")))
        })
    }

    /// Items with a new password that nobody has confirmed yet.
    pub fn items_changing_password(&self) -> Result<Vec<String>> {
        self.with_read(|state| {
            let mut out = Vec::new();
            for_each_entry(&state.vault, |entry, _| {
                if waiting_password(entry).is_some() {
                    out.push(entry.uuid.to_string());
                }
            });
            Ok(out)
        })
    }

    /// When the item's end date will be once its password is changed at `unix_now`, if it moves.
    pub fn expiry_after_change(&self, id: String, unix_now: i64) -> Result<Option<i64>> {
        let uuid = parse_id(&id)?;
        self.with_read(|state| {
            let entry = state
                .vault
                .find_entry_by_uuid(&uuid)
                .ok_or(QaflError::NotFound)?;
            Ok(renewed_expiry(entry, unix_now))
        })
    }

    /// The site took the new password: it becomes the item's password, the old one goes to the
    /// history, and an end date that was near moves on.
    pub fn confirm_password(&self, id: String, unix_now: i64) -> Result<bool> {
        let uuid = parse_id(&id)?;
        self.with_write(|state| {
            let entry = state
                .vault
                .find_entry_by_uuid(&uuid)
                .ok_or(QaflError::NotFound)?;
            let Some(new) = waiting_password(entry).map(SecretString::from) else {
                return Ok(false);
            };
            let expiry = renewed_expiry(entry, unix_now);
            state.vault.edit_entry(&uuid, |e| {
                e.set_field_protected("Password", new.as_str(), true);
                if let Some(at) = expiry {
                    e.times.expiry_time = KdbxTime::from_unix(at);
                }
            })?;
            if let Some(entry) = state.vault.root_group.find_entry_by_uuid_mut(&uuid) {
                forget_waiting_password(entry);
            }
            state.rebuild();
            Ok(true)
        })
    }

    /// The change was given up: the waiting password is forgotten and nothing else changes.
    pub fn drop_staged_password(&self, id: String) -> Result<bool> {
        let uuid = parse_id(&id)?;
        self.with_write(|state| {
            let changed = state.vault.edit_entry(&uuid, |e| {
                e.fields.retain(|f| f.key != NEW_PASSWORD_ATTRIBUTE);
            })?;
            if let Some(entry) = state.vault.root_group.find_entry_by_uuid_mut(&uuid) {
                forget_waiting_password(entry);
            }
            if changed {
                state.rebuild();
            }
            Ok(changed)
        })
    }

    /// A new item of `type_id` in `folder_id` (or the root). Returns its id.
    pub fn create_item(
        &self,
        type_id: String,
        folder_id: Option<String>,
        edit: ItemEdit,
    ) -> Result<String> {
        self.with_write(|state| {
            let item_type = item_type::by_id(&type_id).unwrap_or(&item_type::ITEM_TYPES[0]);
            let mut entry = Entry::new();
            if item_type.id != "login" {
                item_type::apply(&mut entry, item_type);
            }
            apply_edit(&state.vault, &mut entry, edit)?;
            let group = match folder_id {
                Some(id) => parse_id(&id)?,
                None => state.vault.root_group.uuid,
            };
            let id = entry.uuid.to_string();
            state.vault.add_entry(&group, entry)?;
            state.rebuild();
            Ok(id)
        })
    }

    /// Copy an item as a new one ("Copy of …" naming is left to the app's title).
    pub fn duplicate_item(&self, id: String, title: String) -> Result<String> {
        let uuid = parse_id(&id)?;
        self.with_write(|state| {
            let (entry, group) = find_with_group(&state.vault, &uuid).ok_or(QaflError::NotFound)?;
            let group = group.uuid;
            let mut copy = entry.clone();
            copy.uuid = Uuid::new_v4();
            copy.history.clear();
            copy.set_title(title);
            forget_waiting_password(&mut copy);
            copy.times = Default::default();
            let new_id = copy.uuid.to_string();
            state.vault.add_entry(&group, copy)?;
            state.rebuild();
            Ok(new_id)
        })
    }

    /// Whether a deleted item goes to the recycle bin; `false` when the
    /// vault has the bin turned off, so a delete is for good.
    pub fn deletes_to_recycle_bin(&self) -> Result<bool> {
        self.with_read(|state| Ok(state.vault.metadata.recycle_bin_enabled))
    }

    /// Delete an item: into the recycle bin when it is on (as KeePassXC),
    /// otherwise for good. Returns whether it went to the recycle bin.
    pub fn delete_item(&self, id: String) -> Result<bool> {
        let uuid = parse_id(&id)?;
        self.with_write(|state| {
            let vault = &mut state.vault;
            let in_bin = recycle_bin(vault).is_some_and(|bin| {
                vault
                    .root_group
                    .find_group_by_uuid(&bin)
                    .is_some_and(|g| g.find_entry_by_uuid(&uuid).is_some())
            });
            let recycled = if vault.metadata.recycle_bin_enabled && !in_bin {
                let bin = match recycle_bin(vault)
                    .filter(|b| vault.root_group.find_group_by_uuid(b).is_some())
                {
                    Some(bin) => bin,
                    None => {
                        let mut group = Group::new();
                        group.name = "Recycle Bin".to_owned();
                        group.icon_number = 43;
                        group.searching_enabled = qafl_core::model::TriState::Disable;
                        group.auto_type_enabled = qafl_core::model::TriState::Disable;
                        let uuid = group.uuid;
                        vault.root_group.children.push(group);
                        vault.metadata.recycle_bin_uuid = uuid;
                        vault.metadata.recycle_bin_changed = KdbxTime::now();
                        uuid
                    }
                };
                let mut entry =
                    take_entry(&mut vault.root_group, &uuid).ok_or(QaflError::NotFound)?;
                entry.times.location_changed = KdbxTime::now();
                vault
                    .root_group
                    .find_group_by_uuid_mut(&bin)
                    .ok_or(QaflError::NotFound)?
                    .entries
                    .push(entry);
                true
            } else {
                vault.delete_entry(&uuid)?;
                false
            };
            state.rebuild();
            Ok(recycled)
        })
    }

    /// Move an item to another folder.
    pub fn move_item(&self, id: String, folder_id: String) -> Result<()> {
        let uuid = parse_id(&id)?;
        let target = parse_id(&folder_id)?;
        self.with_write(|state| {
            let vault = &mut state.vault;
            if vault.root_group.find_group_by_uuid(&target).is_none() {
                return Err(QaflError::NotFound);
            }
            let mut entry = take_entry(&mut vault.root_group, &uuid).ok_or(QaflError::NotFound)?;
            entry.times.location_changed = KdbxTime::now();
            vault
                .root_group
                .find_group_by_uuid_mut(&target)
                .ok_or(QaflError::NotFound)?
                .entries
                .push(entry);
            state.rebuild();
            Ok(())
        })
    }

    /// Mark or unmark a favorite (the "Favorite" tag; history is kept).
    pub fn set_favorite(&self, id: String, favorite: bool) -> Result<bool> {
        let uuid = parse_id(&id)?;
        self.with_write(|state| {
            let changed = state
                .vault
                .edit_entry(&uuid, |e| set_favorite_tag(e, favorite))?;
            if changed {
                state.rebuild();
            }
            Ok(changed)
        })
    }

    /// Every folder outside the recycle bin, root first.
    pub fn folders(&self) -> Result<Vec<FolderView>> {
        self.with_read(|state| {
            let mut out = Vec::new();
            folder_paths(
                &state.vault.root_group,
                "",
                recycle_bin(&state.vault),
                &mut out,
            );
            Ok(out)
        })
    }

    /// Earlier versions of an item, newest first.
    pub fn history(&self, id: String) -> Result<Vec<HistoryView>> {
        let uuid = parse_id(&id)?;
        self.with_read(|state| {
            let entry = state
                .vault
                .find_entry_by_uuid(&uuid)
                .ok_or(QaflError::NotFound)?;
            let mut out = Vec::new();
            let mut next = entry.password();
            for old in entry.history.iter().rev() {
                out.push(HistoryView {
                    modified_unix: old.times.last_modification_time.to_unix(),
                    password_changed: old.password() != next,
                });
                next = old.password();
            }
            Ok(out)
        })
    }

    /// The password of history version `index` (0 is the newest). Secret.
    pub fn history_password(&self, id: String, index: u32) -> Result<Vec<u8>> {
        let uuid = parse_id(&id)?;
        self.with_read(|state| {
            let entry = state
                .vault
                .find_entry_by_uuid(&uuid)
                .ok_or(QaflError::NotFound)?;
            let old = entry
                .history
                .iter()
                .rev()
                .nth(index as usize)
                .ok_or(QaflError::NotFound)?;
            Ok(secret_bytes(old.password()))
        })
    }

    /// Link an Android app to an item with an `androidapp://` URL in the
    /// next free `KP2A_URL` field (the convention KeePassXC, KeePassDX and
    /// Keepass2Android read). The old version goes to history. Returns
    /// whether the item changed (false when it was already linked).
    pub fn link_app(&self, id: String, package: String) -> Result<bool> {
        let uuid = parse_id(&id)?;
        self.with_write(|state| {
            let mut linked = false;
            state
                .vault
                .edit_entry(&uuid, |entry| linked = domain::link_app(entry, &package))?;
            if linked {
                state.rebuild();
            }
            Ok(linked)
        })
    }

    /// Link a web site to an item after the user filled it there and chose
    /// to remember: adds `https://<host>` as the next free `KP2A_URL` field.
    /// The old version goes to history. Returns whether the item changed.
    pub fn link_web(&self, id: String, host: String) -> Result<bool> {
        let uuid = parse_id(&id)?;
        self.with_write(|state| {
            let mut linked = false;
            state
                .vault
                .edit_entry(&uuid, |entry| linked = domain::link_web(entry, &host))?;
            if linked {
                state.rebuild();
            }
            Ok(linked)
        })
    }

    /// Merge another copy of this vault file (changed elsewhere since it
    /// was read) into this one with KeePassXC's synchronize rules: the
    /// newer change wins per item, both histories are kept and deletions
    /// are honoured. The other copy must open with this vault's key.
    pub fn merge_file(&self, other: Vec<u8>, max_kdf_memory_mib: u64) -> Result<MergeView> {
        let key = self.with_read(|state| Ok(state.key.clone()))?;
        self.merge_copy(&other, &key, max_kdf_memory_mib)
    }

    /// [`QaflVault::merge_file`] for a copy that was saved before the
    /// vault's password or key file changed: `password` (UTF-8 bytes,
    /// wiped here) and `key_file` are the ones that copy was saved
    /// with. This vault keeps its own key.
    pub fn merge_file_with_password(
        &self,
        other: Vec<u8>,
        password: Option<Vec<u8>>,
        key_file: Option<Vec<u8>>,
        max_kdf_memory_mib: u64,
    ) -> Result<MergeView> {
        let key = composite_key(password, key_file)?;
        self.merge_copy(&other, &key, max_kdf_memory_mib)
    }

    /// The item's one-time code at `unix_time`, if it has one.
    pub fn code(&self, id: String, unix_time: u64) -> Result<Option<CodeView>> {
        let uuid = parse_id(&id)?;
        self.with_read(|state| {
            let entry = state
                .vault
                .find_entry_by_uuid(&uuid)
                .ok_or(QaflError::NotFound)?;
            let Some(settings) = totp::from_entry(entry) else {
                return Ok(None);
            };
            let (Some(now), Some(next)) = (
                settings.code_at(unix_time),
                settings.code_at(unix_time + u64::from(settings.period)),
            ) else {
                return Ok(None);
            };
            Ok(Some(CodeView {
                code: secret_bytes(&now.code),
                next_code: secret_bytes(&next.code),
                remaining: now.remaining,
                period: now.period,
                steam: settings.encoder == totp::Encoder::Steam,
            }))
        })
    }

    /// Read a scanned QR code (its text as UTF-8, wiped here) and say
    /// what it holds, without adding anything.
    pub fn preview_scan(&self, text: Vec<u8>) -> Result<ScanPreview> {
        let codes = match scanned(text) {
            Ok(codes) => codes,
            Err(problem) => {
                return Ok(ScanPreview {
                    codes: Vec::new(),
                    problem: Some(scan_problem(problem)),
                })
            }
        };
        self.with_read(|state| {
            let mut views = Vec::with_capacity(codes.len());
            for code in &codes {
                let wanted = code.title().trim().to_lowercase();
                let mut suggested: Option<(String, String)> = None;
                if !wanted.is_empty() {
                    for_each_entry(&state.vault, |entry, _| {
                        if suggested.is_none()
                            && !totp::has_totp(entry)
                            && entry.title().trim().to_lowercase() == wanted
                        {
                            suggested = Some((entry.uuid.to_string(), entry.title().to_owned()));
                        }
                    });
                }
                let (suggested_item, suggested_title) = match suggested {
                    Some((id, title)) => (Some(id), Some(title)),
                    None => (None, None),
                };
                views.push(ScannedCodeView {
                    issuer: code.issuer.clone(),
                    account: code.account.clone(),
                    digits: code.settings.digits,
                    period: code.settings.period,
                    suggested_item,
                    suggested_title,
                    tile_letter: tile::letter(code.title()),
                    tile_hue: tile::hue(code.title()),
                });
            }
            Ok(ScanPreview {
                codes: views,
                problem: None,
            })
        })
    }

    /// Add the codes of a scanned QR code (the same text again, wiped
    /// here) where `targets` says. A code on an existing item replaces
    /// any code it had, keeping the old version in history. Returns the
    /// changed or new item ids.
    pub fn apply_scan(
        &self,
        text: Vec<u8>,
        targets: Vec<ScanTarget>,
        folder_id: Option<String>,
    ) -> Result<Vec<String>> {
        let codes = scanned(text).map_err(|_| QaflError::Invalid {
            reason: "not a one-time code QR code".to_owned(),
        })?;
        self.with_write(|state| {
            let mut changed = Vec::new();
            for target in targets {
                let code = codes.get(target.index as usize).ok_or(QaflError::Invalid {
                    reason: "no such scanned code".to_owned(),
                })?;
                match target.item_id {
                    Some(id) => {
                        let uuid = parse_id(&id)?;
                        state.vault.edit_entry(&uuid, |entry| {
                            totp::write_to_entry(entry, Some(&code.settings))
                        })?;
                        changed.push(id);
                    }
                    None => {
                        let mut entry = Entry::new();
                        entry.set_title(code.title().to_owned());
                        if !code.issuer.is_empty() {
                            entry.set_username(code.account.clone());
                        }
                        totp::write_to_entry(&mut entry, Some(&code.settings));
                        let group = match &folder_id {
                            Some(id) => parse_id(id)?,
                            None => state.vault.root_group.uuid,
                        };
                        changed.push(entry.uuid.to_string());
                        state.vault.add_entry(&group, entry)?;
                    }
                }
            }
            state.rebuild();
            Ok(changed)
        })
    }

    /// Save a sign-in Android's save prompt offered (MOBILE.md §6.2): onto `item_id`
    /// (the new password, the user name when the item had none, and the app link),
    /// or as a new login. Secrets are wiped here. Returns the item id.
    pub fn save_login(
        &self,
        item_id: Option<String>,
        title: String,
        username: Vec<u8>,
        password: Vec<u8>,
        web_host: Option<String>,
        package: Option<String>,
    ) -> Result<String> {
        let username = utf8(username)?;
        let password = utf8(password)?;
        if password.is_empty() {
            return Err(QaflError::Invalid {
                reason: "no password to save".to_owned(),
            });
        }
        self.with_write(|state| {
            let id = match item_id {
                Some(id) => {
                    let uuid = parse_id(&id)?;
                    state.vault.edit_entry(&uuid, |entry| {
                        entry.set_password(password.as_str().to_owned());
                        if entry.username().trim().is_empty() && !username.is_empty() {
                            entry.set_username(username.as_str().to_owned());
                        }
                        if let Some(package) = &package {
                            domain::link_app(entry, package);
                        }
                    })?;
                    id
                }
                None => {
                    let mut entry = Entry::new();
                    entry.set_title(title.trim().to_owned());
                    entry.set_username(username.as_str().to_owned());
                    entry.set_password(password.as_str().to_owned());
                    if let Some(host) = web_host.as_deref().map(str::trim).filter(|h| !h.is_empty())
                    {
                        entry.set_url(format!("https://{host}"));
                    } else if let Some(package) = &package {
                        domain::link_app(&mut entry, package);
                    }
                    let id = entry.uuid.to_string();
                    let root = state.vault.root_group.uuid;
                    state.vault.add_entry(&root, entry)?;
                    id
                }
            };
            state.rebuild();
            Ok(id)
        })
    }

    /// Passkeys for a relying party, in vault order.
    pub fn passkeys_for(&self, rp_id: String) -> Result<Vec<PasskeyMatch>> {
        let rp_id = rp_id.trim().trim_end_matches('.').to_ascii_lowercase();
        self.with_read(|state| {
            let mut out = Vec::new();
            for_each_entry(&state.vault, |entry, _| {
                if let Some(pk) = passkey::from_entry(entry) {
                    if pk.rp_id.trim_end_matches('.').eq_ignore_ascii_case(&rp_id) {
                        out.push(PasskeyMatch {
                            item_id: entry.uuid.to_string(),
                            title: entry.title().to_owned(),
                            username: pk.username.clone(),
                            credential_id: pk.credential_id.clone(),
                            supported: passkey::is_supported(&pk),
                        });
                    }
                }
            });
            Ok(out)
        })
    }

    /// Sign a sign-in request with an item's passkey. The relying party
    /// must already have been checked against the caller. Returns the
    /// assertion response JSON.
    pub fn passkey_assertion(
        &self,
        item_id: String,
        client_data_json: String,
        client_data_hash: Option<Vec<u8>>,
    ) -> Result<String> {
        let uuid = parse_id(&item_id)?;
        let client = client_data(client_data_json, client_data_hash)?;
        self.with_read(|state| {
            let entry = state
                .vault
                .find_entry_by_uuid(&uuid)
                .ok_or(QaflError::NotFound)?;
            let pk = passkey::from_entry(entry).ok_or(QaflError::NotFound)?;
            passkey::assert(&pk, &client).map_err(passkey_error)
        })
    }

    /// Make a passkey and store it: on `item_id` when given (the old
    /// version goes to history), otherwise on a new item in `folder_id`.
    pub fn create_passkey(
        &self,
        request: PasskeyCreate,
        item_id: Option<String>,
        folder_id: Option<String>,
    ) -> Result<PasskeyCreated> {
        let client = client_data(request.client_data_json, request.client_data_hash)?;
        let create = passkey::CreateRequest {
            rp_id: request.rp_id,
            user_id: request.user_id,
            user_name: request.user_name,
            algorithms: request.algorithms,
        };
        let registration = passkey::register(&create, &client).map_err(passkey_error)?;
        self.with_write(|state| {
            let id = match item_id {
                Some(id) => {
                    let uuid = parse_id(&id)?;
                    state.vault.edit_entry(&uuid, |entry| {
                        passkey::write_to_entry(entry, &registration.passkey)
                    })?;
                    id
                }
                None => {
                    let mut entry = Entry::new();
                    let name = if request.rp_name.trim().is_empty() {
                        registration.passkey.rp_id.clone()
                    } else {
                        request.rp_name.trim().to_owned()
                    };
                    entry.set_title(name);
                    entry.set_username(registration.passkey.username.clone());
                    entry.set_url(request.origin.trim().to_owned());
                    passkey::write_to_entry(&mut entry, &registration.passkey);
                    let group = match folder_id {
                        Some(id) => parse_id(&id)?,
                        None => state.vault.root_group.uuid,
                    };
                    let id = entry.uuid.to_string();
                    state.vault.add_entry(&group, entry)?;
                    id
                }
            };
            state.rebuild();
            Ok(PasskeyCreated {
                item_id: id,
                response_json: registration.response_json.clone(),
            })
        })
    }

    /// Whether the vault already holds one of these credential IDs for
    /// the relying party (a site's "exclude credentials" list).
    pub fn has_passkey_credential(
        &self,
        rp_id: String,
        credential_ids: Vec<String>,
    ) -> Result<bool> {
        let found = self.passkeys_for(rp_id)?;
        Ok(found.iter().any(|m| {
            credential_ids
                .iter()
                .any(|id| id.trim_end_matches('=') == m.credential_id.trim_end_matches('='))
        }))
    }

    /// The `WIFI:` QR payload of a Wi-Fi item (secret: it holds the
    /// password). Made on the phone, shown as a QR code for guests.
    pub fn wifi_qr_payload(&self, id: String) -> Result<Vec<u8>> {
        let uuid = parse_id(&id)?;
        self.with_read(|state| {
            let entry = state
                .vault
                .find_entry_by_uuid(&uuid)
                .ok_or(QaflError::NotFound)?;
            let ssid = entry
                .field_value("Network name")
                .filter(|s| !s.is_empty())
                .unwrap_or(entry.title());
            let password = entry.password();
            let security = match entry
                .field_value("Security type")
                .unwrap_or("")
                .to_ascii_uppercase()
            {
                s if s.contains("WEP") => "WEP",
                _ if password.is_empty() => "nopass",
                _ => "WPA",
            };
            let payload = Zeroizing::new(format!(
                "WIFI:T:{security};S:{};P:{};;",
                wifi_escape(ssid),
                wifi_escape(password)
            ));
            Ok(secret_bytes(&payload))
        })
    }

    /// The Safety check at `unix_now` (cached until the vault changes).
    ///
    /// Snapshots only the fields needed under a short read lock and runs the
    /// analysis without holding the vault lock, so UI and autofill calls never
    /// wait for Safety.
    pub fn safety(&self, unix_now: i64) -> Result<SafetyView> {
        if let Some(analysis) = self.with_read(|state| Ok(state.safety.clone()))? {
            return Ok(safety_view(&analysis.report));
        }
        let _run_guard = self
            .safety_lock
            .lock()
            .unwrap_or_else(|poisoned| poisoned.into_inner());
        let plan = self.with_read(|state| {
            if let Some(analysis) = &state.safety {
                Ok(SafetyPlan::Cached(Arc::clone(analysis)))
            } else {
                Ok(SafetyPlan::Run {
                    revision: state.revision,
                    snapshot: SafetySnapshot::from_vault(&state.vault),
                })
            }
        })?;
        let (revision, snapshot) = match plan {
            SafetyPlan::Cached(analysis) => return Ok(safety_view(&analysis.report)),
            SafetyPlan::Run { revision, snapshot } => (revision, snapshot),
        };
        let analysis = Arc::new(snapshot.analyze(KdbxTime::from_unix(unix_now)));
        drop(snapshot);
        let view = safety_view(&analysis.report);
        self.with_write(|state| {
            if state.revision == revision {
                state.safety = Some(analysis);
            }
            Ok(())
        })?;
        Ok(view)
    }

    /// The item's password health, for its page.
    ///
    /// Uses the per-item results cached by the last Safety analysis and never
    /// triggers a full vault analysis synchronously. When Safety has not yet
    /// finished for the current vault state, evaluates only this single item
    /// outside the vault lock.
    pub fn item_health(&self, id: String, unix_now: i64) -> Result<ItemHealth> {
        let _ = unix_now;
        let uuid = parse_id(&id)?;
        let lookup = self.with_read(|state| {
            if let Some(cached) = state.safety.as_ref().and_then(|a| a.items.get(&uuid)) {
                return Ok(HealthLookup::Cached(ItemHealth {
                    quality: cached.quality.map(Into::into),
                    reused_with: cached.reused_with as u32,
                    missing_code: cached.missing_code,
                }));
            }
            let entry = state
                .vault
                .find_entry_by_uuid(&uuid)
                .ok_or(QaflError::NotFound)?;
            Ok(HealthLookup::Single(SingleEntryHealthInput {
                password: SecretString::new(entry.password()),
                url: entry.url().to_owned(),
                has_code: totp::has_totp(entry),
                has_passkey: item_type::passkey_info(entry).is_some(),
                is_login: item_type::detect(entry).id == "login",
                exclude_from_reports: entry.exclude_from_reports,
            }))
        })?;
        match lookup {
            HealthLookup::Cached(health) => Ok(health),
            HealthLookup::Single(entry) => {
                let password = entry.password.as_str();
                let quality = (!password.is_empty()).then(|| health::quality(password).into());
                let has_cred = !password.is_empty() || entry.has_code || entry.has_passkey;
                let missing_code = !entry.exclude_from_reports
                    && entry.is_login
                    && has_cred
                    && !entry.has_code
                    && safety::site_support(&entry.url).totp;
                Ok(ItemHealth {
                    quality,
                    reused_with: 0,
                    missing_code,
                })
            }
        }
    }

    /// Items for a web page on `host`, best first (exact host, then the
    /// same registrable domain).
    pub fn matches_for_host(&self, host: String) -> Result<Vec<String>> {
        self.with_read(|state| Ok(ids(&state.domains.lookup_web(&host).all())))
    }

    /// Items linked to an Android app package.
    pub fn matches_for_app(&self, package: String) -> Result<Vec<String>> {
        self.with_read(|state| Ok(ids(&state.domains.lookup_app(&package).all())))
    }
}

/// Argon2 memory of a vault file, MiB, read without a key (0 for AES-KDF).
#[uniffi::export]
pub fn kdf_memory_mib(file: Vec<u8>) -> Result<u64> {
    Ok(Vault::peek_kdf(&file)?.memory_bytes().div_ceil(1024 * 1024))
}

/// Milliseconds one Argon2id derivation takes here with these settings,
/// to pick iterations for about one second when creating a vault.
#[uniffi::export]
pub fn measure_argon2_millis(memory_mib: u32, iterations: u32) -> Result<u64> {
    let kdf = KdfSettings::Argon2id(Argon2Settings {
        salt: None,
        version: 0x13,
        iterations: u64::from(iterations.max(1)),
        memory_kib: u64::from(memory_mib.max(8)) * 1024,
        parallelism: 2,
    });
    let vault = Vault::create(Cipher::ChaCha20, Compression::None, kdf)?;
    let started = std::time::Instant::now();
    vault.save(&CompositeKey::password("measure"))?;
    Ok(started.elapsed().as_millis() as u64)
}

/// A new random password (UTF-8, secret).
#[uniffi::export]
pub fn generate_password(options: GeneratorOptions) -> Result<Vec<u8>> {
    let password = passgen::generate_password(&PasswordOptions {
        length: options.length as usize,
        lower: options.lower,
        upper: options.upper,
        digits: options.digits,
        symbols: options.symbols,
        exclude_look_alike: options.exclude_look_alike,
    })?;
    Ok(secret_bytes(&password))
}

/// A new passphrase (UTF-8, secret).
#[uniffi::export]
pub fn generate_passphrase(settings: PassphraseSettings) -> Result<Vec<u8>> {
    let phrase = passgen::generate_passphrase(&PassphraseOptions {
        words: settings.words as usize,
        separator: settings.separator,
        capitalize: settings.capitalize,
    })?;
    Ok(secret_bytes(&phrase))
}

/// The strength band of a password (UTF-8 bytes, wiped here).
#[uniffi::export]
pub fn password_quality(password: Vec<u8>) -> Result<PasswordQuality> {
    let text = password_from(password)?;
    Ok(health::quality(&text).into())
}

/// Group a code for display: `482 913`.
/// The empty fields a new item of `type_id` starts with, in the desktop's
/// order and with its protected flags.
#[uniffi::export]
pub fn new_item_fields(type_id: String) -> Vec<EditField> {
    let item_type = item_type::by_id(&type_id).unwrap_or(&item_type::ITEM_TYPES[0]);
    let login_like = matches!(item_type.id, "login" | "api-key" | "wifi" | "server");
    let mut fields = Vec::new();
    if login_like {
        fields.push(EditField {
            key: "UserName".into(),
            value: Vec::new(),
            protected: false,
        });
        fields.push(EditField {
            key: "Password".into(),
            value: Vec::new(),
            protected: true,
        });
    }
    for f in item_type.fields {
        fields.push(EditField {
            key: f.name.to_owned(),
            value: Vec::new(),
            protected: f.protected,
        });
    }
    fields
}

/// Whether a page on `host` may use the relying party ID `rp_id`
/// (the same host, or a parent domain that is not a public suffix).
#[uniffi::export]
pub fn rp_id_matches_host(rp_id: String, host: String) -> bool {
    passkey::rp_id_matches_host(&rp_id, &host)
}

#[uniffi::export]
pub fn format_code(code: String) -> String {
    totp::format_code(&code)
}

/// Verify a raw 64-byte Ed25519 signature over `message` against a raw 32-byte
/// public key, using strict verification. Used to check the signed
/// `SHA256SUMS.txt` of Qafl releases before installing an update.
#[uniffi::export]
pub fn verify_ed25519(public_key: Vec<u8>, message: Vec<u8>, signature: Vec<u8>) -> bool {
    qafl_core::release_sig::verify_ed25519(&public_key, &message, &signature)
}

#[cfg(test)]
mod tests {
    use super::*;

    fn fixture() -> Vec<u8> {
        std::fs::read(concat!(
            env!("CARGO_MANIFEST_DIR"),
            "/../../tests/data/qafl-core/rust-written.kdbx"
        ))
        .unwrap()
    }

    #[test]
    fn unlock_list_search_copy_lock() {
        let vault = QaflVault::unlock(fixture(), Some(b"qafl-core".to_vec()), None, 256).unwrap();
        let items = vault.items().unwrap();
        assert_eq!(items.len(), 5);
        let arabic = items.iter().find(|i| i.title == "حساب البنك").unwrap();
        assert_eq!(arabic.tile_letter, "ح");
        assert_eq!(
            vault.search("حساب".into(), 10).unwrap(),
            vec![arabic.id.clone()]
        );
        let detail = vault.item(arabic.id.clone()).unwrap();
        let password = detail.fields.iter().find(|f| f.key == "Password").unwrap();
        assert!(
            password.protected && password.value.is_none(),
            "no secret in the item page"
        );
        let mut secret = vault
            .field_value(arabic.id.clone(), "Password".into())
            .unwrap();
        assert_eq!(secret, b"bank-pass-123");
        secret.zeroize();
        vault.lock();
        assert!(vault.is_locked());
        assert!(matches!(vault.items(), Err(QaflError::Locked)));
    }

    /// A new password survives the lock behind the browser, and the old one is safe until it is
    /// confirmed.
    #[test]
    fn a_new_password_waits_until_it_is_confirmed() {
        let now = 1_800_000_000;
        let vault = QaflVault::unlock(fixture(), Some(b"qafl-core".to_vec()), None, 256).unwrap();
        let id = vault
            .items()
            .unwrap()
            .iter()
            .find(|i| i.title == "حساب البنك")
            .unwrap()
            .id
            .clone();
        let password = |v: &QaflVault| v.field_value(id.clone(), "Password".into()).unwrap();
        assert!(vault.items_changing_password().unwrap().is_empty());
        vault
            .stage_password(id.clone(), b"brand-new-1".to_vec())
            .unwrap();

        // Locked, and opened again from the file.
        let file = vault.save().unwrap();
        vault.lock();
        let vault = QaflVault::unlock(file, Some(b"qafl-core".to_vec()), None, 256).unwrap();
        assert_eq!(vault.items_changing_password().unwrap(), vec![id.clone()]);
        assert_eq!(vault.staged_password(id.clone()).unwrap(), b"brand-new-1");
        assert_eq!(password(&vault), b"bank-pass-123");
        let detail = vault.item(id.clone()).unwrap();
        assert!(detail
            .fields
            .iter()
            .all(|f| f.key != NEW_PASSWORD_ATTRIBUTE));

        // An edit of something else keeps it.
        let mut edit = vault.edit_values(id.clone()).unwrap();
        assert!(edit.fields.iter().all(|f| f.key != NEW_PASSWORD_ATTRIBUTE));
        edit.title = "البنك".into();
        vault.update_item(id.clone(), edit).unwrap();
        assert_eq!(vault.staged_password(id.clone()).unwrap(), b"brand-new-1");

        assert!(vault.confirm_password(id.clone(), now).unwrap());
        assert_eq!(password(&vault), b"brand-new-1");
        assert!(vault.items_changing_password().unwrap().is_empty());
        assert!(vault.staged_password(id.clone()).unwrap().is_empty());
        let earlier = vault.history(id.clone()).unwrap();
        let at = earlier.iter().position(|h| h.password_changed).unwrap() as u32;
        assert_eq!(
            vault.history_password(id.clone(), at).unwrap(),
            b"bank-pass-123"
        );
        assert!(!vault.confirm_password(id.clone(), now).unwrap());

        // Given up: nothing of it is left.
        vault
            .stage_password(id.clone(), b"never-used".to_vec())
            .unwrap();
        assert!(vault.drop_staged_password(id.clone()).unwrap());
        assert_eq!(password(&vault), b"brand-new-1");
        assert!(vault.staged_password(id.clone()).unwrap().is_empty());
        // The site's own prompt may have saved it already: then nothing waits.
        vault
            .stage_password(id.clone(), b"brand-new-1".to_vec())
            .unwrap();
        assert!(vault.items_changing_password().unwrap().is_empty());
    }

    #[test]
    fn an_end_date_moves_on_with_a_new_password() {
        const DAY: i64 = 86_400;
        let now = 1_800_000_000;
        let mut entry = Entry::new();
        entry.set_field_protected("Password", "old", true);
        entry.times.creation_time = KdbxTime::from_unix(now - 180 * DAY);
        entry.times.last_modification_time = entry.times.creation_time;
        assert_eq!(renewed_expiry(&entry, now), None);
        entry.times.expires = true;
        // Half a year long, and over in two days: half a year again.
        entry.times.expiry_time = KdbxTime::from_unix(now + 2 * DAY);
        assert_eq!(renewed_expiry(&entry, now), Some(now + 182 * DAY));
        // Far away: it stays.
        entry.times.expiry_time = KdbxTime::from_unix(now + 90 * DAY);
        assert_eq!(renewed_expiry(&entry, now), None);
        // Set to end at once: the length says nothing, so a year.
        entry.times.expiry_time = entry.times.creation_time;
        assert_eq!(renewed_expiry(&entry, now), Some(now + 365 * DAY));
    }

    #[test]
    fn wrong_password_and_raw_key() {
        assert!(matches!(
            QaflVault::unlock(fixture(), Some(b"nope".to_vec()), None, 256),
            Err(QaflError::WrongKey)
        ));
        let vault = QaflVault::unlock(fixture(), Some(b"qafl-core".to_vec()), None, 256).unwrap();
        let raw = vault.raw_key().unwrap();
        let again = QaflVault::unlock_with_raw_key(fixture(), raw, 256).unwrap();
        assert_eq!(again.items().unwrap().len(), 5);
    }

    #[test]
    fn memory_limit() {
        let heavy = std::fs::read(concat!(
            env!("CARGO_MANIFEST_DIR"),
            "/../../tests/data/KeyFileProtected.kdbx"
        ))
        .unwrap();
        assert_eq!(kdf_memory_mib(heavy.clone()).unwrap(), 128);
        assert!(matches!(
            QaflVault::unlock(heavy, Some(b"a".to_vec()), None, 64),
            Err(QaflError::NeedsTooMuchMemory {
                required_mib: 128,
                allowed_mib: 64
            })
        ));
    }

    #[test]
    fn create_save_reopen() {
        let vault = QaflVault::create("Phone".into(), b"pw".to_vec(), 8, 1).unwrap();
        let bytes = vault.save().unwrap();
        let reopened = QaflVault::unlock(bytes, Some(b"pw".to_vec()), None, 64).unwrap();
        assert_eq!(reopened.info().unwrap().name, "Phone");
    }

    #[test]
    fn link_app_and_merge_another_copy() {
        let a = QaflVault::unlock(fixture(), Some(b"qafl-core".to_vec()), None, 256).unwrap();
        let b = QaflVault::unlock(fixture(), Some(b"qafl-core".to_vec()), None, 256).unwrap();
        let mine = a.items().unwrap()[0].id.clone();
        assert!(a.link_app(mine.clone(), "com.example.bank".into()).unwrap());
        assert!(
            !a.link_app(mine.clone(), "com.example.bank".into()).unwrap(),
            "already linked"
        );
        assert_eq!(
            a.matches_for_app("com.example.bank".into()).unwrap(),
            vec![mine.clone()]
        );

        // The same file changed on another device.
        let theirs_id = b.items().unwrap()[1].id.clone();
        assert!(b
            .link_app(theirs_id.clone(), "org.example.mail".into())
            .unwrap());
        let view = a.merge_file(b.save().unwrap(), 256).unwrap();
        assert!(view.changed);
        assert_eq!(
            a.matches_for_app("org.example.mail".into()).unwrap(),
            vec![theirs_id]
        );
        assert_eq!(
            a.matches_for_app("com.example.bank".into()).unwrap(),
            vec![mine]
        );
        // Merging the same copy again changes nothing.
        assert!(!a.merge_file(b.save().unwrap(), 256).unwrap().changed);
    }

    #[test]
    fn merge_a_copy_saved_under_an_earlier_password() {
        // The same vault under two passwords: one side changed its password.
        let old = QaflVault::unlock(fixture(), Some(b"qafl-core".to_vec()), None, 256).unwrap();
        let new = {
            let key = CompositeKey::password("changed");
            let bytes = old.with_read(|state| Ok(state.vault.save(&key)?)).unwrap();
            QaflVault::unlock(bytes, Some(b"changed".to_vec()), None, 256).unwrap()
        };
        let id = old.items().unwrap()[0].id.clone();
        assert!(old.link_app(id.clone(), "com.example.bank".into()).unwrap());
        let copy = old.save().unwrap();

        assert!(matches!(
            new.merge_file(copy.clone(), 256),
            Err(QaflError::WrongKey)
        ));
        assert!(matches!(
            new.merge_file_with_password(copy.clone(), Some(b"wrong".to_vec()), None, 256),
            Err(QaflError::WrongKey)
        ));
        let view = new
            .merge_file_with_password(copy, Some(b"qafl-core".to_vec()), None, 256)
            .unwrap();
        assert!(view.changed);
        assert_eq!(
            new.matches_for_app("com.example.bank".into()).unwrap(),
            vec![id]
        );
        // The vault keeps its own password.
        assert!(
            QaflVault::unlock(new.save().unwrap(), Some(b"changed".to_vec()), None, 256).is_ok()
        );
    }

    fn edit_of(vault: &QaflVault, id: &str) -> ItemEdit {
        vault.edit_values(id.to_owned()).unwrap()
    }

    #[test]
    fn scan_codes_into_items_and_reopen() {
        let vault = QaflVault::unlock(fixture(), Some(b"qafl-core".to_vec()), None, 256).unwrap();
        let email = vault
            .items()
            .unwrap()
            .into_iter()
            .find(|i| i.title == "Email")
            .unwrap();
        assert!(!email.has_code);
        let qr = b"otpauth://totp/Email:sara?secret=JBSWY3DPEHPK3PXP&issuer=Email".to_vec();
        let preview = vault.preview_scan(qr.clone()).unwrap();
        assert!(preview.problem.is_none());
        assert_eq!(preview.codes.len(), 1);
        assert_eq!(
            preview.codes[0].suggested_item.as_deref(),
            Some(email.id.as_str())
        );
        let changed = vault
            .apply_scan(
                qr,
                vec![ScanTarget {
                    index: 0,
                    item_id: Some(email.id.clone()),
                }],
                None,
            )
            .unwrap();
        assert_eq!(changed, vec![email.id.clone()]);

        let other = b"otpauth://totp/New%20Shop:me?secret=JBSWY3DPEHPK3PXP".to_vec();
        let made = vault
            .apply_scan(
                other,
                vec![ScanTarget {
                    index: 0,
                    item_id: None,
                }],
                None,
            )
            .unwrap();
        assert_eq!(made.len(), 1);

        let not_code = vault.preview_scan(b"https://example.com".to_vec()).unwrap();
        assert_eq!(not_code.problem, Some(ScanProblem::NotACode));

        let saved = vault.save().unwrap();
        let reopened = QaflVault::unlock(saved, Some(b"qafl-core".to_vec()), None, 256).unwrap();
        let items = reopened.items().unwrap();
        assert!(items.iter().find(|i| i.id == email.id).unwrap().has_code);
        let new_shop = items.iter().find(|i| i.id == made[0]).unwrap();
        assert_eq!(new_shop.title, "New Shop");
        assert!(new_shop.has_code);
        assert!(reopened.code(made[0].clone(), 59).unwrap().is_some());
    }

    #[test]
    fn save_login_new_and_update() {
        let vault = QaflVault::unlock(fixture(), Some(b"qafl-core".to_vec()), None, 256).unwrap();
        let new_id = vault
            .save_login(
                None,
                "shop.example".into(),
                b"sara".to_vec(),
                b"saved-from-the-prompt".to_vec(),
                Some("shop.example".into()),
                None,
            )
            .unwrap();
        assert_eq!(
            vault
                .field_value(new_id.clone(), "Password".into())
                .unwrap(),
            b"saved-from-the-prompt"
        );
        assert_eq!(
            vault.matches_for_host("shop.example".into()).unwrap(),
            vec![new_id.clone()]
        );

        let app_id = vault
            .save_login(
                None,
                "Mail".into(),
                b"me".to_vec(),
                b"p1".to_vec(),
                None,
                Some("com.example.mailer".into()),
            )
            .unwrap();
        assert_eq!(
            vault.matches_for_app("com.example.mailer".into()).unwrap(),
            vec![app_id.clone()]
        );

        // Updating keeps the old password in history and leaves the user name alone.
        vault
            .save_login(
                Some(new_id.clone()),
                String::new(),
                b"other".to_vec(),
                b"changed".to_vec(),
                None,
                None,
            )
            .unwrap();
        assert_eq!(
            vault
                .field_value(new_id.clone(), "Password".into())
                .unwrap(),
            b"changed"
        );
        assert_eq!(
            vault
                .field_value(new_id.clone(), "UserName".into())
                .unwrap(),
            b"sara"
        );
        assert_eq!(vault.item(new_id.clone()).unwrap().history_count, 1);
        assert!(matches!(
            vault.save_login(None, "x".into(), Vec::new(), Vec::new(), None, None),
            Err(QaflError::Invalid { .. })
        ));
    }

    #[test]
    fn passkey_create_sign_in_and_reopen() {
        let vault = QaflVault::unlock(fixture(), Some(b"qafl-core".to_vec()), None, 256).unwrap();
        let request = PasskeyCreate {
            rp_id: "example.com".into(),
            rp_name: "Example".into(),
            user_id: "dXNlci0x".into(),
            user_name: "sara".into(),
            algorithms: vec![-7],
            client_data_json:
                r#"{"type":"webauthn.create","challenge":"AA","origin":"https://example.com"}"#
                    .into(),
            client_data_hash: None,
            origin: "https://example.com".into(),
        };
        let created = vault.create_passkey(request.clone(), None, None).unwrap();
        assert!(created.response_json.contains("\"attestationObject\""));
        let item = vault.item(created.item_id.clone()).unwrap();
        assert_eq!(item.summary.title, "Example");
        assert_eq!(item.passkey.as_ref().unwrap().relying_party, "example.com");

        let found = vault.passkeys_for("EXAMPLE.com".into()).unwrap();
        assert_eq!(found.len(), 1);
        assert!(found[0].supported);
        assert!(vault
            .has_passkey_credential("example.com".into(), vec![found[0].credential_id.clone()])
            .unwrap());
        assert!(!vault
            .has_passkey_credential("example.com".into(), vec!["other".into()])
            .unwrap());
        assert!(vault.passkeys_for("example.org".into()).unwrap().is_empty());

        let saved = vault.save().unwrap();
        let reopened = QaflVault::unlock(saved, Some(b"qafl-core".to_vec()), None, 256).unwrap();
        let assertion = reopened
            .passkey_assertion(created.item_id.clone(), String::new(), Some(vec![9; 32]))
            .unwrap();
        assert!(assertion.contains("\"signature\""));
        assert!(matches!(
            reopened.passkey_assertion(created.item_id, String::new(), Some(vec![1; 3])),
            Err(QaflError::Invalid { .. })
        ));
        let mut rsa = request;
        rsa.algorithms = vec![-257];
        assert!(matches!(
            reopened.create_passkey(rsa, None, None),
            Err(QaflError::UnsupportedPasskey)
        ));
        assert!(rp_id_matches_host(
            "example.com".into(),
            "login.example.com".into()
        ));
    }

    #[test]
    fn edit_create_delete_and_reopen() {
        let vault = QaflVault::unlock(fixture(), Some(b"qafl-core".to_vec()), None, 256).unwrap();
        let arabic = vault
            .items()
            .unwrap()
            .into_iter()
            .find(|i| i.title == "حساب البنك")
            .unwrap();

        // Edit: new password, a code, favorite. The old version goes to history.
        let mut edit = edit_of(&vault, &arabic.id);
        assert_eq!(edit.title, "حساب البنك");
        for f in &mut edit.fields {
            if f.key == "Password" {
                f.value = b"a-new-long-passphrase-2026".to_vec();
            }
        }
        edit.otp = b"JBSWY3DPEHPK3PXP".to_vec();
        edit.favorite = true;
        assert!(vault.update_item(arabic.id.clone(), edit).unwrap());
        let after = vault.item(arabic.id.clone()).unwrap();
        assert!(after.summary.favorite && after.summary.has_code);
        assert_eq!(after.history_count, 1);
        assert!(vault.history(arabic.id.clone()).unwrap()[0].password_changed);
        assert_eq!(
            vault.history_password(arabic.id.clone(), 0).unwrap(),
            b"bank-pass-123"
        );
        // Saving the same values again changes nothing.
        let same = edit_of(&vault, &arabic.id);
        assert!(!vault.update_item(arabic.id.clone(), same).unwrap());
        // The same secret with another algorithm, or as a Steam code, is a change.
        for kind in ["algorithm=SHA256", "digits=5&encoder=steam"] {
            let mut other = edit_of(&vault, &arabic.id);
            other.otp =
                format!("otpauth://totp/Bank:sara?secret=JBSWY3DPEHPK3PXP&{kind}").into_bytes();
            assert!(vault.update_item(arabic.id.clone(), other).unwrap());
            let stored = String::from_utf8(edit_of(&vault, &arabic.id).otp).unwrap();
            assert!(stored.contains(kind.rsplit('&').next().unwrap()));
            let same = edit_of(&vault, &arabic.id);
            assert!(!vault.update_item(arabic.id.clone(), same).unwrap());
        }

        // Create a card in a folder.
        let banking = vault
            .folders()
            .unwrap()
            .into_iter()
            .find(|f| f.path == "Banking")
            .unwrap();
        let card = vault
            .create_item(
                "card".into(),
                Some(banking.id.clone()),
                ItemEdit {
                    title: "Travel card".into(),
                    fields: vec![
                        EditField {
                            key: "Card number".into(),
                            value: b"4111111111111111".to_vec(),
                            protected: true,
                        },
                        EditField {
                            key: "Cardholder name".into(),
                            value: b"Sara Khalid".to_vec(),
                            protected: false,
                        },
                    ],
                    url: String::new(),
                    notes: Vec::new(),
                    otp: Vec::new(),
                    favorite: false,
                },
            )
            .unwrap();
        let card_view = vault.item(card.clone()).unwrap();
        assert_eq!(card_view.summary.type_id, "card");
        assert_eq!(card_view.summary.folder, "Banking");
        assert_eq!(card_view.summary.copy_key, "Card number");

        // Delete goes to the recycle bin, and leaves the lists.
        let before = vault.items().unwrap().len();
        assert!(vault.deletes_to_recycle_bin().unwrap());
        assert!(vault.delete_item(card.clone()).unwrap());
        assert_eq!(vault.items().unwrap().len(), before - 1);

        // The saved file opens again with every change.
        let reopened = QaflVault::unlock(
            vault.save().unwrap(),
            Some(b"qafl-core".to_vec()),
            None,
            256,
        )
        .unwrap();
        let again = reopened.item(arabic.id).unwrap();
        assert!(again.summary.favorite && again.summary.has_code);
        assert!(
            reopened.item(card).is_err(),
            "in the recycle bin, so not listed"
        );
    }

    #[test]
    fn a_vault_without_a_recycle_bin_says_that_deletes_are_for_good() {
        let vault = QaflVault::create("No bin".into(), b"secret".to_vec(), 8, 1).unwrap();
        let id = vault
            .create_item(
                "login".into(),
                None,
                login_edit("Gone", "sara", "pw", "https://gone.example"),
            )
            .unwrap();
        vault
            .with_write(|state| {
                state.vault.metadata.recycle_bin_enabled = false;
                Ok(())
            })
            .unwrap();
        assert!(!vault.deletes_to_recycle_bin().unwrap());
        assert!(!vault.delete_item(id).unwrap());
        assert!(vault.items().unwrap().is_empty());
    }

    #[test]
    fn wifi_payload_escapes() {
        assert_eq!(wifi_escape(r#"my;net:"x""#), r#"my\;net\:\"x\""#);
    }

    fn login_edit(title: &str, user: &str, password: &str, url: &str) -> ItemEdit {
        ItemEdit {
            title: title.to_owned(),
            fields: vec![
                EditField {
                    key: "UserName".to_owned(),
                    value: user.as_bytes().to_vec(),
                    protected: false,
                },
                EditField {
                    key: "Password".to_owned(),
                    value: password.as_bytes().to_vec(),
                    protected: true,
                },
            ],
            url: url.to_owned(),
            notes: Vec::new(),
            otp: Vec::new(),
            favorite: false,
        }
    }

    #[test]
    fn item_health_uses_cache_without_running_full_safety() {
        let vault = QaflVault::create("Health".into(), b"pw".to_vec(), 8, 1).unwrap();
        let a = vault
            .create_item(
                "login".into(),
                None,
                login_edit("GitHub", "sara", "123456", "https://github.com"),
            )
            .unwrap();
        let _b = vault
            .create_item(
                "login".into(),
                None,
                login_edit("Other", "sara", "123456", "https://other.example"),
            )
            .unwrap();
        let now = 1_800_000_000;

        // Before safety() runs, item_health() must NOT populate the full safety cache.
        let before = vault.item_health(a.clone(), now).unwrap();
        assert_eq!(before.quality, Some(PasswordQuality::Poor));
        assert_eq!(before.reused_with, 0);
        assert!(before.missing_code);
        assert!(vault.read_state().as_ref().unwrap().safety.is_none());

        // After safety() runs, per-item health comes straight from the cache.
        let report = vault.safety(now).unwrap();
        assert_eq!(report.reused.len(), 1);
        assert!(vault.read_state().as_ref().unwrap().safety.is_some());

        let after = vault.item_health(a.clone(), now).unwrap();
        assert_eq!(after.quality, Some(PasswordQuality::Poor));
        assert_eq!(after.reused_with, 1);
        assert!(after.missing_code);

        // Editing invalidates the safety cache; item_health() still does not trigger full safety.
        let strong = "k9#Vq2!xLm7@Rt4$Wp8^Zs3&Hd6*Fb-Qy5%Nc2+Jg7";
        vault
            .update_item(
                a.clone(),
                login_edit("GitHub", "sara", strong, "https://github.com"),
            )
            .unwrap();
        assert!(vault.read_state().as_ref().unwrap().safety.is_none());
        let updated = vault.item_health(a, now).unwrap();
        assert_eq!(updated.quality, Some(PasswordQuality::Excellent));
        assert_eq!(updated.reused_with, 0);
        assert!(vault.read_state().as_ref().unwrap().safety.is_none());
    }

    #[test]
    fn safety_snapshot_does_not_block_reads_or_autofill() {
        let vault = QaflVault::create("Concurrent".into(), b"pw".to_vec(), 8, 1).unwrap();
        let mut first_id = String::new();
        for i in 0..120 {
            let pw = format!("pattern-{i:04}-xQ9!mZ{i}");
            let url = format!("https://login.site{i}.example");
            let id = vault
                .create_item(
                    "login".into(),
                    None,
                    login_edit(&format!("Site {i}"), "sara", &pw, &url),
                )
                .unwrap();
            if first_id.is_empty() {
                first_id = id;
            }
        }
        let now = 1_800_000_000;
        let bg_vault = Arc::clone(&vault);
        let handle = std::thread::spawn(move || bg_vault.safety(now));

        // Concurrently exercise list, search, detail, secret copy, autofill and item health.
        let host = "login.site0.example".to_owned();
        for _ in 0..10 {
            let id = first_id.clone();
            assert_eq!(vault.items().unwrap().len(), 120);
            assert!(!vault.search("Site 10".into(), 20).unwrap().is_empty());
            assert_eq!(vault.item(id.clone()).unwrap().summary.id, id);
            let mut pw = vault.field_value(id.clone(), "Password".into()).unwrap();
            assert!(!pw.is_empty());
            pw.zeroize();
            assert_eq!(vault.matches_for_host(host.clone()).unwrap(), vec![id]);
            let _ = vault.item_health(first_id.clone(), now).unwrap();
        }
        let report = handle.join().unwrap().unwrap();
        assert_eq!(report.eligible, 120);
        vault.lock();
        assert!(matches!(vault.safety(now), Err(QaflError::Locked)));
        assert!(matches!(
            vault.item_health(first_id, now),
            Err(QaflError::Locked)
        ));
    }

    #[test]
    fn verify_ed25519_ffi_rejects_bad_inputs() {
        // RFC 8032 test vector 1 (empty message)
        let pk = [
            0xd7, 0x5a, 0x98, 0x01, 0x82, 0xb1, 0x0a, 0xb7, 0xd5, 0x4b, 0xfe, 0xd3, 0xc9, 0x64,
            0x07, 0x3a, 0x0e, 0xe1, 0x72, 0xf3, 0xda, 0xa6, 0x23, 0x25, 0xaf, 0x02, 0x1a, 0x68,
            0xf7, 0x07, 0x51, 0x1a,
        ];
        let sig = [
            0xe5, 0x56, 0x43, 0x00, 0xc3, 0x60, 0xac, 0x72, 0x90, 0x86, 0xe2, 0xcc, 0x80, 0x6e,
            0x82, 0x8a, 0x84, 0x87, 0x7f, 0x1e, 0xb8, 0xe5, 0xd9, 0x74, 0xd8, 0x73, 0xe0, 0x65,
            0x22, 0x49, 0x01, 0x55, 0x5f, 0xb8, 0x82, 0x15, 0x90, 0xa3, 0x3b, 0xac, 0xc6, 0x1e,
            0x39, 0x70, 0x1c, 0xf9, 0xb4, 0x6b, 0xd2, 0x5b, 0xf5, 0xf0, 0x59, 0x5b, 0xbe, 0x24,
            0x65, 0x51, 0x41, 0x43, 0x8e, 0x7a, 0x10, 0x0b,
        ];
        assert!(verify_ed25519(pk.to_vec(), Vec::new(), sig.to_vec()));
        assert!(!verify_ed25519(
            pk.to_vec(),
            b"tampered".to_vec(),
            sig.to_vec()
        ));
        let mut bad_sig = sig;
        bad_sig[63] ^= 0x01;
        assert!(!verify_ed25519(pk.to_vec(), Vec::new(), bad_sig.to_vec()));
        assert!(!verify_ed25519(vec![0u8; 31], Vec::new(), sig.to_vec()));
    }
}
