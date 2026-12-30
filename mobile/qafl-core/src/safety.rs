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

//! The Safety check (MOBILE.md §5.5), with the desktop Watchtower's
//! rules and score, all on the phone:
//!
//! - **Reused:** the same password on more than one item, unless all of
//!   them belong to one sign-in family (Google, Microsoft, Apple, Meta,
//!   Amazon, Proton), as on the desktop.
//! - **Weak:** the desktop's quality bands (very weak, weak, and the
//!   calmer "fair" for weak passwords of 60 bits or more).
//! - **Expired / expiring:** an expiry date in the past or within 30 days.
//! - **Old:** not changed for 365 days.
//! - **No one-time code / no passkey:** a login for a site that the
//!   bundled 2FA Directory lists as supporting codes (or passkeys)
//!   without one saved.
//!
//! The score is the desktop's: `100 − 10 × penalties / items with a
//! password`, with penalties reused 8, weak 10 (fair 5), expired 6,
//! expiring 2, old 3, the largest one per item.
//!
//! Passwords are compared through a salted SHA-256 made for this run
//! only; no password or hash leaves this module.

use std::collections::HashMap;

use rayon::prelude::*;
use sha2::{Digest, Sha256};
use uuid::Uuid;
use zeroize::Zeroize;

use crate::domain::url_host;
use crate::health::{self, Quality};
use crate::item_type;
use crate::model::{Entry, Group, Vault};
use crate::secret::SecretString;
use crate::time::KdbxTime;
use crate::totp;

/// Days before expiry that an item counts as expiring.
pub const EXPIRING_WITHIN_DAYS: i64 = 30;
/// Days after which an unchanged password counts as old.
pub const OLD_AFTER_DAYS: i64 = 365;

const SITES_JSON: &str = include_str!("../../../share/qafl/sites/2fa-passkeys.json");

/// How weak a weak password is.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum Weakness {
    /// Under 40 bits.
    VeryWeak,
    /// 40 to 59 bits.
    Weak,
    /// 60 to 74 bits: shown calmly as "Fair".
    Fair,
}

/// What a site in the bundled directory supports.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct SiteSupport {
    /// The site offers one-time codes (2FA Directory).
    pub totp: bool,
    /// The site offers passkeys.
    pub passkey: bool,
}

/// The Safety findings for a vault.
#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct SafetyReport {
    /// 0 to 100, or `None` when no item has a password.
    pub score: Option<u8>,
    /// Items with a password (the score's denominator).
    pub eligible: usize,
    /// Items that need attention for any reason.
    pub attention: usize,
    /// Groups of items sharing a password, largest first.
    pub reused: Vec<Vec<Uuid>>,
    /// Weak passwords.
    pub weak: Vec<(Uuid, Weakness)>,
    /// Expiry date passed.
    pub expired: Vec<Uuid>,
    /// Expiring within 30 days.
    pub expiring: Vec<Uuid>,
    /// Password unchanged for a year.
    pub old: Vec<Uuid>,
    /// Logins for sites that offer one-time codes, without one.
    pub no_code: Vec<Uuid>,
    /// Logins for sites that offer passkeys, without one.
    pub no_passkey: Vec<Uuid>,
    /// Items the user excluded from reports.
    pub ignored: Vec<Uuid>,
}

impl SafetyReport {
    /// Number of items in reused groups.
    pub fn reused_count(&self) -> usize {
        self.reused.iter().map(Vec::len).sum()
    }

    /// How many other items share `uuid`'s password (0 when unique).
    pub fn reused_with(&self, uuid: &Uuid) -> usize {
        self.reused
            .iter()
            .find(|group| group.contains(uuid))
            .map_or(0, |group| group.len() - 1)
    }

    /// The weakness of `uuid`'s password, if it is weak.
    pub fn weakness(&self, uuid: &Uuid) -> Option<Weakness> {
        self.weak
            .iter()
            .find(|(id, _)| id == uuid)
            .map(|(_, weakness)| *weakness)
    }
}

/// Bundled 2FA and passkey support, by host, with parent domains tried
/// in turn (`login.example.com`, then `example.com`).
pub fn site_support(url: &str) -> SiteSupport {
    static SITES: std::sync::OnceLock<HashMap<String, SiteSupport>> = std::sync::OnceLock::new();
    let sites = SITES.get_or_init(parse_sites);
    let Some(mut host) = url_host(url) else {
        return SiteSupport::default();
    };
    loop {
        if let Some(site) = sites.get(&host) {
            return *site;
        }
        match host.find('.') {
            Some(dot) if host[dot + 1..].contains('.') => host = host[dot + 1..].to_owned(),
            _ => return SiteSupport::default(),
        }
    }
}

/// A small reader for the bundled directory: `"host": {"totp": bool,
/// "passkey": bool, ...}` pairs inside `"sites"`.
fn parse_sites() -> HashMap<String, SiteSupport> {
    let mut out = HashMap::new();
    let Some(start) = SITES_JSON.find("\"sites\"") else {
        return out;
    };
    let body = &SITES_JSON[start + 7..];
    let mut rest = body;
    while let Some(open) = rest.find('"') {
        let after = &rest[open + 1..];
        let Some(close) = after.find('"') else { break };
        let host = &after[..close];
        let after_key = &after[close + 1..];
        let Some(brace) = after_key.find('{') else {
            break;
        };
        let Some(end) = after_key.find('}') else {
            break;
        };
        if brace > end {
            break;
        }
        let record = &after_key[brace..end];
        let flag = |name: &str| {
            record
                .find(&format!("\"{name}\""))
                .map(|at| {
                    record[at..].trim_start_matches(|c| c != ':')[1..]
                        .trim_start()
                        .starts_with("true")
                })
                .unwrap_or(false)
        };
        out.insert(
            host.to_ascii_lowercase(),
            SiteSupport {
                totp: flag("totp"),
                passkey: flag("passkey"),
            },
        );
        rest = &after_key[end + 1..];
        if rest.trim_start().starts_with('}') {
            break;
        }
    }
    out
}

/// The desktop's sign-in families: one password shared inside a
/// family is not "reused".
fn credential_family(url: &str) -> Option<&'static str> {
    const FAMILIES: [(&str, &str); 21] = [
        ("google.com", "google"),
        ("youtube.com", "google"),
        ("gmail.com", "google"),
        ("googleusercontent.com", "google"),
        ("microsoft.com", "microsoft"),
        ("live.com", "microsoft"),
        ("outlook.com", "microsoft"),
        ("office.com", "microsoft"),
        ("microsoftonline.com", "microsoft"),
        ("xbox.com", "microsoft"),
        ("apple.com", "apple"),
        ("icloud.com", "apple"),
        ("facebook.com", "meta"),
        ("instagram.com", "meta"),
        ("messenger.com", "meta"),
        ("threads.net", "meta"),
        ("amazon.com", "amazon"),
        ("aws.amazon.com", "amazon"),
        ("audible.com", "amazon"),
        ("proton.me", "proton"),
        ("protonmail.com", "proton"),
    ];
    let host = url_host(url)?;
    let host = host.strip_prefix("www.").unwrap_or(&host);
    FAMILIES
        .iter()
        .find(|(suffix, _)| host == *suffix || host.ends_with(&format!(".{suffix}")))
        .map(|(_, family)| *family)
}

/// When the current password was first set: the oldest version in an
/// unbroken run of history items with the same password.
pub fn password_changed_at(entry: &Entry) -> KdbxTime {
    let current = entry.password();
    let mut since = entry.times.last_modification_time;
    for item in entry.history.iter().rev() {
        if item.password() == current {
            since = item.times.last_modification_time;
        } else {
            return since;
        }
    }
    entry.times.creation_time
}

struct Cluster {
    members: Vec<Uuid>,
    family: Option<&'static str>,
    mixed: bool,
}

/// Cached per-entry health findings from a Safety run.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct EntryHealth {
    /// Strength band, `None` without a password.
    pub quality: Option<Quality>,
    /// How many other items share this password (0 when unique or same family).
    pub reused_with: usize,
    /// The site supports one-time codes and none is saved.
    pub missing_code: bool,
}

/// Both the vault-wide Safety report and its per-entry health cache.
#[derive(Clone, Debug, Default, PartialEq, Eq)]
pub struct SafetyAnalysis {
    /// Vault-wide findings.
    pub report: SafetyReport,
    /// Per-entry health indexed by entry UUID for O(1) item-page lookups.
    pub items: HashMap<Uuid, EntryHealth>,
}

#[derive(Clone)]
struct SnapshotEntry {
    uuid: Uuid,
    exclude_from_reports: bool,
    password: SecretString,
    url: String,
    expires: bool,
    expiry_time: KdbxTime,
    has_code: bool,
    has_passkey: bool,
    is_login: bool,
    password_changed_at: KdbxTime,
}

/// Minimal vault data needed to run Safety without holding a lock on the vault.
/// Cloned passwords are stored in [`SecretString`] and zeroized on drop.
#[derive(Clone, Default)]
pub struct SafetySnapshot {
    entries: Vec<SnapshotEntry>,
}

impl std::fmt::Debug for SafetySnapshot {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        f.debug_struct("SafetySnapshot")
            .field("entries", &self.entries.len())
            .finish()
    }
}

impl SafetySnapshot {
    /// Copy only the fields Safety needs from entries outside the recycle bin.
    pub fn from_vault(vault: &Vault) -> Self {
        let recycle_bin = vault
            .metadata
            .recycle_bin_enabled
            .then_some(vault.metadata.recycle_bin_uuid)
            .filter(|uuid| !uuid.is_nil());
        let mut entries = Vec::new();
        fn walk(group: &Group, bin: Option<Uuid>, out: &mut Vec<SnapshotEntry>) {
            if Some(group.uuid) == bin {
                return;
            }
            for entry in &group.entries {
                if entry.exclude_from_reports {
                    out.push(SnapshotEntry {
                        uuid: entry.uuid,
                        exclude_from_reports: true,
                        password: SecretString::default(),
                        url: String::new(),
                        expires: false,
                        expiry_time: KdbxTime::ZERO,
                        has_code: false,
                        has_passkey: false,
                        is_login: false,
                        password_changed_at: KdbxTime::ZERO,
                    });
                    continue;
                }
                let password = entry.password();
                let changed_at = if password.is_empty() || password.starts_with("{REF:") {
                    entry.times.creation_time
                } else {
                    password_changed_at(entry)
                };
                out.push(SnapshotEntry {
                    uuid: entry.uuid,
                    exclude_from_reports: false,
                    password: SecretString::new(password),
                    url: entry.url().to_owned(),
                    expires: entry.times.expires,
                    expiry_time: entry.times.expiry_time,
                    has_code: totp::has_totp(entry),
                    has_passkey: item_type::passkey_info(entry).is_some(),
                    is_login: item_type::detect(entry).id == "login",
                    password_changed_at: changed_at,
                });
            }
            for child in &group.children {
                walk(child, bin, out);
            }
        }
        walk(&vault.root_group, recycle_bin, &mut entries);
        Self { entries }
    }

    /// Run the Safety check on this snapshot at time `now`, returning both the
    /// vault-wide report and per-entry health findings.
    pub fn analyze(&self, now: KdbxTime) -> SafetyAnalysis {
        let mut salt = [0u8; 32];
        let _ = getrandom::fill(&mut salt);
        // Salted hashes made for this run only; wiped before returning.
        let mut clusters: HashMap<[u8; 32], Cluster> = HashMap::new();
        let mut qualities: HashMap<[u8; 32], (Quality, f64)> = HashMap::new();
        let mut hashes: Vec<Option<[u8; 32]>> = Vec::with_capacity(self.entries.len());
        let mut unique: Vec<([u8; 32], &str)> = Vec::new();
        for entry in &self.entries {
            let password = entry.password.as_str();
            let ignored_password = password.is_empty() || password.starts_with("{REF:");
            if entry.exclude_from_reports || ignored_password {
                hashes.push(None);
                continue;
            }
            let mut hash = [0u8; 32];
            hash.copy_from_slice(
                &Sha256::new()
                    .chain_update(salt)
                    .chain_update(password)
                    .finalize(),
            );
            let family = credential_family(&entry.url);
            let cluster = clusters.entry(hash).or_insert_with(|| Cluster {
                members: Vec::new(),
                family,
                mixed: family.is_none(),
            });
            if cluster.family.is_none() || family != cluster.family {
                cluster.mixed = true;
            }
            cluster.members.push(entry.uuid);
            if let std::collections::hash_map::Entry::Vacant(slot) = qualities.entry(hash) {
                slot.insert((Quality::Bad, 0.0));
                unique.push((hash, password));
            }
            hashes.push(Some(hash));
        }
        // The strength estimate is the slow part (about half a millisecond per
        // password on a laptop, several times that on a phone): run it on every
        // core, once per distinct password. The results are the same as one by one.
        let estimates: Vec<([u8; 32], (Quality, f64))> = unique
            .par_iter()
            .map(|(hash, password)| {
                let bits = health::entropy(password);
                (*hash, (Quality::from_entropy(bits), bits))
            })
            .collect();
        for (hash, _) in &mut unique {
            hash.zeroize();
        }
        drop(unique);
        for (mut hash, estimate) in estimates {
            qualities.insert(hash, estimate);
            hash.zeroize();
        }

        let mut report = SafetyReport::default();
        let mut items = HashMap::with_capacity(self.entries.len());
        let mut penalty_tenths: i64 = 0;
        let day = 86_400;
        for (entry, hash) in self.entries.iter().zip(&hashes) {
            if entry.exclude_from_reports {
                report.ignored.push(entry.uuid);
                continue;
            }
            let mut penalty = 0;
            if entry.expires {
                let expiry = entry.expiry_time;
                if expiry.seconds() <= now.seconds() {
                    report.expired.push(entry.uuid);
                    penalty = 6;
                } else if expiry.seconds() <= now.seconds() + EXPIRING_WITHIN_DAYS * day {
                    report.expiring.push(entry.uuid);
                    penalty = 2;
                }
            }
            let mut upgrade = false;
            let mut missing_code = false;
            let has_cred = !entry.password.is_empty() || entry.has_code || entry.has_passkey;
            if entry.is_login && has_cred {
                let site = site_support(&entry.url);
                if site.totp && !entry.has_code {
                    report.no_code.push(entry.uuid);
                    missing_code = true;
                    upgrade = true;
                }
                if site.passkey && !entry.has_passkey {
                    report.no_passkey.push(entry.uuid);
                    upgrade = true;
                }
            }
            let mut old = false;
            let mut entry_quality = None;
            let mut reused_with = 0usize;
            if let Some(hash) = hash {
                let cluster = &clusters[hash];
                if cluster.members.len() > 1 && cluster.mixed {
                    penalty = penalty.max(8);
                    reused_with = cluster.members.len() - 1;
                }
                let (quality, bits) = qualities[hash];
                entry_quality = Some(quality);
                if quality.is_weak() {
                    let fair = quality == Quality::Weak && bits >= 60.0;
                    let weakness = if quality < Quality::Weak {
                        Weakness::VeryWeak
                    } else if fair {
                        Weakness::Fair
                    } else {
                        Weakness::Weak
                    };
                    report.weak.push((entry.uuid, weakness));
                    penalty = penalty.max(if fair { 5 } else { 10 });
                }
                let changed = entry.password_changed_at.seconds();
                old = changed + OLD_AFTER_DAYS * day < now.seconds();
                if old {
                    report.old.push(entry.uuid);
                }
                report.eligible += 1;
                penalty_tenths += i64::from(penalty.max(if old { 3 } else { 0 }));
            }
            if !entry.password.starts_with("{REF:") {
                items.insert(
                    entry.uuid,
                    EntryHealth {
                        quality: entry_quality,
                        reused_with,
                        missing_code,
                    },
                );
            }
            if penalty > 0 || old || upgrade {
                report.attention += 1;
            }
        }
        let mut reused: Vec<Vec<Uuid>> = Vec::new();
        for (mut hash, cluster) in clusters.drain() {
            hash.zeroize();
            if cluster.members.len() > 1 && cluster.mixed {
                reused.push(cluster.members);
            }
        }
        for (mut hash, _) in qualities.drain() {
            hash.zeroize();
        }
        for hash in hashes.iter_mut().flatten() {
            hash.zeroize();
        }
        salt.zeroize();
        reused.sort_by(|a, b| b.len().cmp(&a.len()).then_with(|| a.cmp(b)));
        report.reused = reused;
        if report.eligible > 0 {
            let score = 100.0 - 10.0 * penalty_tenths as f64 / report.eligible as f64;
            report.score = Some(score.round().clamp(0.0, 100.0) as u8);
        }
        SafetyAnalysis { report, items }
    }
}

/// Run the Safety check on `vault` at time `now`.
pub fn analyze(vault: &Vault, now: KdbxTime) -> SafetyReport {
    SafetySnapshot::from_vault(vault).analyze(now).report
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn bundled_sites() {
        assert!(site_support("https://1password.com").totp);
        assert!(site_support("https://my.1password.com/signin").totp);
        assert_eq!(
            site_support("https://unknown.example"),
            SiteSupport::default()
        );
        assert_eq!(site_support(""), SiteSupport::default());
    }

    #[test]
    fn families() {
        assert_eq!(
            credential_family("https://accounts.google.com"),
            Some("google")
        );
        assert_eq!(credential_family("youtube.com"), Some("google"));
        assert_eq!(credential_family("https://notgoogle.com"), None);
    }

    #[test]
    fn snapshot_matches_analyze_and_populates_per_item_health() {
        let kdf = crate::kdf::KdfSettings::Argon2id(crate::kdf::Argon2Settings {
            salt: None,
            version: 0x13,
            iterations: 1,
            memory_kib: 8 * 1024,
            parallelism: 1,
        });
        let mut vault = Vault::create(
            crate::model::Cipher::ChaCha20,
            crate::model::Compression::None,
            kdf,
        )
        .unwrap();
        let root = vault.root_group.uuid;
        let now = KdbxTime::from_unix(1_800_000_000);

        let mut weak_reused = Entry::new();
        weak_reused.set_title("Site A");
        weak_reused.set_url("https://github.com");
        weak_reused.set_password("123456");
        weak_reused.times.creation_time = now;
        weak_reused.times.last_modification_time = now;
        let weak_id = weak_reused.uuid;
        vault.add_entry(&root, weak_reused).unwrap();

        let mut reused_b = Entry::new();
        reused_b.set_title("Site B");
        reused_b.set_url("https://other.example");
        reused_b.set_password("123456");
        reused_b.times.creation_time = now;
        reused_b.times.last_modification_time = now;
        let reused_b_id = reused_b.uuid;
        vault.add_entry(&root, reused_b).unwrap();

        let mut strong = Entry::new();
        strong.set_title("Strong");
        strong.set_url("https://private.example");
        strong.set_password("k9#Vq2!xLm7@Rt4$Wp8^Zs3&Hd6*Fb-Qy5%Nc2+Jg7");
        strong.times.creation_time = now;
        strong.times.last_modification_time = now;
        let strong_id = strong.uuid;
        vault.add_entry(&root, strong).unwrap();

        let mut empty_pw = Entry::new();
        empty_pw.set_title("Note");
        let empty_id = empty_pw.uuid;
        vault.add_entry(&root, empty_pw).unwrap();

        let snapshot = SafetySnapshot::from_vault(&vault);
        let analysis = snapshot.analyze(now);
        assert_eq!(analysis.report, analyze(&vault, now));

        let weak_health = analysis.items[&weak_id];
        assert_eq!(weak_health.quality, Some(Quality::Poor));
        assert_eq!(weak_health.reused_with, 1);
        assert!(weak_health.missing_code);

        let reused_b_health = analysis.items[&reused_b_id];
        assert_eq!(reused_b_health.quality, Some(Quality::Poor));
        assert_eq!(reused_b_health.reused_with, 1);
        assert!(!reused_b_health.missing_code);

        let strong_health = analysis.items[&strong_id];
        assert_eq!(strong_health.quality, Some(Quality::Excellent));
        assert_eq!(strong_health.reused_with, 0);
        assert!(!strong_health.missing_code);

        let empty_health = analysis.items[&empty_id];
        assert_eq!(empty_health.quality, None);
        assert_eq!(empty_health.reused_with, 0);
        assert!(!empty_health.missing_code);
    }
}
