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
fn password_changed_at(entry: &Entry) -> KdbxTime {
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

/// Run the Safety check on `vault` at time `now`.
pub fn analyze(vault: &Vault, now: KdbxTime) -> SafetyReport {
    let recycle_bin = vault
        .metadata
        .recycle_bin_enabled
        .then_some(vault.metadata.recycle_bin_uuid)
        .filter(|uuid| !uuid.is_nil());
    let mut entries: Vec<&Entry> = Vec::new();
    fn walk<'a>(group: &'a Group, bin: Option<Uuid>, out: &mut Vec<&'a Entry>) {
        if Some(group.uuid) == bin {
            return;
        }
        out.extend(group.entries.iter());
        for child in &group.children {
            walk(child, bin, out);
        }
    }
    walk(&vault.root_group, recycle_bin, &mut entries);

    let mut salt = [0u8; 32];
    let _ = getrandom::fill(&mut salt);
    // Salted hashes made for this run only; wiped before returning.
    let mut clusters: HashMap<[u8; 32], Cluster> = HashMap::new();
    let mut qualities: HashMap<[u8; 32], (Quality, f64)> = HashMap::new();
    let mut hashes: Vec<Option<[u8; 32]>> = Vec::with_capacity(entries.len());
    let mut unique: Vec<([u8; 32], &str)> = Vec::new();
    for entry in &entries {
        let password = entry.password();
        if entry.exclude_from_reports || password.is_empty() || password.starts_with("{REF:") {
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
        let family = credential_family(entry.url());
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
    let mut penalty_tenths: i64 = 0;
    let day = 86_400;
    for (entry, hash) in entries.iter().zip(&hashes) {
        if entry.exclude_from_reports {
            report.ignored.push(entry.uuid);
            continue;
        }
        let mut penalty = 0;
        if entry.times.expires {
            let expiry = entry.times.expiry_time;
            if expiry.seconds() <= now.seconds() {
                report.expired.push(entry.uuid);
                penalty = 6;
            } else if expiry.seconds() <= now.seconds() + EXPIRING_WITHIN_DAYS * day {
                report.expiring.push(entry.uuid);
                penalty = 2;
            }
        }
        let has_code = totp::has_totp(entry);
        let has_passkey = item_type::passkey_info(entry).is_some();
        let mut upgrade = false;
        if item_type::detect(entry).id == "login"
            && (!entry.password().is_empty() || has_code || has_passkey)
        {
            let site = site_support(entry.url());
            if site.totp && !has_code {
                report.no_code.push(entry.uuid);
                upgrade = true;
            }
            if site.passkey && !has_passkey {
                report.no_passkey.push(entry.uuid);
                upgrade = true;
            }
        }
        let mut old = false;
        if let Some(hash) = hash {
            let cluster = &clusters[hash];
            if cluster.members.len() > 1 && cluster.mixed {
                penalty = penalty.max(8);
            }
            let (quality, bits) = qualities[hash];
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
            old = password_changed_at(entry).seconds() + OLD_AFTER_DAYS * day < now.seconds();
            if old {
                report.old.push(entry.uuid);
            }
            report.eligible += 1;
            penalty_tenths += i64::from(penalty.max(if old { 3 } else { 0 }));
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
    report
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
}
