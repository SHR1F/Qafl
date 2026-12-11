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

//! Search, the domain index, one-time codes and the memory check on
//! whole vaults, including the KeePassXC test fixtures.

mod common;

use std::path::PathBuf;
use std::time::{Duration, Instant};

use common::merge_corpus::{self as corpus, id, login};
use qafl_core::{totp, CompositeKey, DomainIndex, Error, SearchIndex, Vault};

fn data(name: &str) -> Vec<u8> {
    let path = PathBuf::from(env!("CARGO_MANIFEST_DIR"))
        .join("../../tests/data")
        .join(name);
    std::fs::read(&path).unwrap_or_else(|e| panic!("{name}: {e}"))
}

fn big_vault(entries: u64) -> Vault {
    let mut vault = corpus::base();
    let names = [
        "Bank",
        "Mail",
        "Shop",
        "حساب",
        "مكتبة",
        "Café",
        "Cloud",
        "Router",
    ];
    for n in 0..entries {
        let name = names[(n % names.len() as u64) as usize];
        let mut entry = login(
            100_000 + n,
            &format!("{name} {n}"),
            &format!("user{n}@example.com"),
            &format!("secret-{n}"),
            &format!("https://s{n}.example.com/login"),
            (n % 10_000) as i64,
        );
        entry.tags = if n % 7 == 0 {
            "work;Favorite".into()
        } else {
            "home".into()
        };
        corpus::add_entry(&mut vault, [1, 2, 3, 4, 5][(n % 5) as usize], entry);
    }
    vault
}

#[test]
fn search_finds_titles_users_urls_tags_and_notes() {
    let vault = corpus::base();
    let index = SearchIndex::build(&vault);
    assert_eq!(index.len(), 6);
    assert_eq!(index.search("mail", 10)[0], id(101), "title prefix first");
    assert!(index.search("sara@work", 10).contains(&id(102)));
    assert!(index.search("lumenbank", 10).contains(&id(103)));
    assert!(index.search("tag:dev", 10).contains(&id(106)));
    assert!(
        index.search("رصيد", 10).contains(&id(103)),
        "notes are searched"
    );
    assert!(index.search("حساب", 10).contains(&id(103)));
    assert!(index.search("title:github user:sara", 10) == vec![id(106)]);
    assert!(index.search("", 10).is_empty());
}

#[test]
fn search_never_reads_a_secret() {
    let mut vault = corpus::base();
    vault.metadata.memory_protection.protect_notes = true;
    let index = SearchIndex::build(&vault);
    assert!(
        index.search("m-1", 10).is_empty(),
        "passwords are not searched"
    );
    assert!(
        index.search("4111", 10).is_empty(),
        "protected fields are not searched"
    );
    assert!(
        index.search("JBSWY3DP", 10).is_empty(),
        "the otp field is not searched"
    );
    assert!(
        index.search("رصيد", 10).is_empty(),
        "notes protected by the vault are skipped"
    );
}

#[test]
fn search_skips_the_recycle_bin() {
    let mut vault = corpus::base();
    vault.metadata.recycle_bin_enabled = true;
    vault.metadata.recycle_bin_uuid = id(5);
    corpus::add_entry(&mut vault, 5, login(77, "Thrown away", "x", "y", "", 1));
    assert!(SearchIndex::build(&vault).search("thrown", 10).is_empty());
}

#[test]
fn arabic_search_matches_every_spelling() {
    let mut vault = corpus::base();
    corpus::add_entry(&mut vault, 1, login(70, "مَكْتَبَةُ أحمد", "", "", "", 1));
    corpus::add_entry(&mut vault, 1, login(71, "مصطفى", "", "", "", 2));
    let index = SearchIndex::build(&vault);
    for query in ["مكتبه احمد", "مكتبة", "أحمد", "احمد", "إحمد"] {
        assert_eq!(index.search(query, 10), vec![id(70)], "{query}");
    }
    assert_eq!(index.search("مصطفي", 10), vec![id(71)]);
}

#[test]
fn search_keystroke_budget_on_10000_items() {
    let vault = big_vault(10_000);
    let started = Instant::now();
    let index = SearchIndex::build(&vault);
    let build = started.elapsed();
    let mut samples: Vec<Duration> = Vec::new();
    for query in [
        "b", "ba", "ban", "bank", "bank 9", "c", "ca", "caf", "café", "حس", "حساب", "user1", "s99",
        "tag:work", "zzz",
    ] {
        let start = Instant::now();
        let results = index.search(query, 200);
        samples.push(start.elapsed());
        std::hint::black_box(results);
    }
    samples.sort();
    let p95 = samples[(samples.len() * 95 / 100).min(samples.len() - 1)];
    println!("10,000 items: index built in {build:?}, keystroke p95 {p95:?}");
    // MOBILE.md §10: p95 under 16 ms on a Pixel 6a class phone. This
    // debug build on a CI runner gets the desktop's 2x allowance plus
    // 4x for being unoptimised; the release numbers are printed by
    // `cargo run --release --example speed`.
    assert!(p95 < Duration::from_millis(16 * 2 * 4), "p95 {p95:?}");
}

#[test]
fn domain_index_matches_hosts_domains_and_apps() {
    let mut vault = corpus::base();
    let mut bank = login(80, "Lumen", "sara", "x", "https://login.lumenbank.com", 1);
    bank.set_field("KP2A_URL", "androidapp://com.lumen.bank");
    bank.set_field("KP2A_URL_1", "https://lumenbank.co.uk");
    corpus::add_entry(&mut vault, 1, bank);
    corpus::add_entry(
        &mut vault,
        1,
        login(81, "Lumen web", "sara", "y", "lumenbank.com", 2),
    );
    let index = DomainIndex::build(&vault);

    let web = index.lookup_web("login.lumenbank.com");
    assert_eq!(web.exact, vec![id(80)]);
    assert_eq!(web.same_domain, vec![id(81)]);
    assert_eq!(
        index.lookup_web("www.lumenbank.co.uk").same_domain,
        vec![id(80)]
    );
    assert_eq!(index.lookup_app("com.lumen.bank").exact, vec![id(80)]);
    assert!(index.lookup_app("com.lumen").is_empty());
    assert!(
        index.lookup_app("bank").is_empty(),
        "an app is never matched by name"
    );
    assert!(index.lookup_web("evil-lumenbank.com").is_empty());

    let mut entry = vault.find_entry_by_uuid(&id(81)).unwrap().clone();
    assert!(qafl_core::domain::link_app(&mut entry, "com.lumen.bank"));
    assert!(
        !qafl_core::domain::link_app(&mut entry, "com.lumen.bank"),
        "only once"
    );
    assert_eq!(
        entry.field_value("KP2A_URL"),
        Some("androidapp://com.lumen.bank")
    );
}

#[test]
fn domain_lookup_budget_on_10000_items() {
    let vault = big_vault(10_000);
    let index = DomainIndex::build(&vault);
    let start = Instant::now();
    for n in 0..1_000 {
        std::hint::black_box(index.lookup_web(&format!("s{n}.example.com")));
    }
    let per_lookup = start.elapsed() / 1_000;
    println!("domain lookup: {per_lookup:?}");
    assert!(per_lookup < Duration::from_millis(1));
}

#[test]
fn one_time_codes_from_the_corpus() {
    let vault = corpus::base();
    let entry = vault.find_entry_by_uuid(&id(106)).unwrap();
    let settings = totp::from_entry(entry).unwrap();
    let code = settings.code_at(1_700_000_000).unwrap();
    assert_eq!(code.code.len(), 6);
    assert!(code.remaining >= 1 && code.remaining <= 30);
}

#[test]
fn heavy_kdf_is_refused_before_deriving() {
    // KeyFileProtected.kdbx: Argon2d with 128 MiB.
    let bytes = data("KeyFileProtected.kdbx");
    let kdf = Vault::peek_kdf(&bytes).unwrap();
    assert_eq!(kdf.memory_bytes(), 128 * 1024 * 1024);
    let started = Instant::now();
    let refused =
        Vault::open_with_memory_limit(&bytes, &CompositeKey::password("a"), 64 * 1024 * 1024);
    assert_eq!(
        refused.unwrap_err(),
        Error::KdfMemoryTooHigh {
            required_bytes: 128 * 1024 * 1024,
            allowed_bytes: 64 * 1024 * 1024
        }
    );
    assert!(
        started.elapsed() < Duration::from_millis(500),
        "no key derivation ran"
    );
}

#[test]
fn safety_check_like_the_desktop() {
    use qafl_core::safety::{analyze, Weakness};
    let mut vault = corpus::base();
    let now = corpus::at(60 * 24 * 400);
    // Two unrelated sites share a password; two Google sites share one.
    corpus::add_entry(
        &mut vault,
        1,
        login(
            90,
            "Shop",
            "a",
            "same-Passw0rd!x7",
            "https://shop.example",
            1,
        ),
    );
    corpus::add_entry(
        &mut vault,
        1,
        login(
            91,
            "Forum",
            "b",
            "same-Passw0rd!x7",
            "https://forum.example",
            2,
        ),
    );
    corpus::add_entry(
        &mut vault,
        1,
        login(
            92,
            "Gmail",
            "c",
            "g00gle-Family#Pw9",
            "https://mail.google.com",
            3,
        ),
    );
    corpus::add_entry(
        &mut vault,
        1,
        login(
            93,
            "YouTube",
            "c",
            "g00gle-Family#Pw9",
            "https://youtube.com",
            4,
        ),
    );
    // A site from the 2FA directory without a code.
    corpus::add_entry(
        &mut vault,
        1,
        login(
            94,
            "1Password",
            "d",
            "kX9#mQ2$vL7@pR4!",
            "https://1password.com",
            5,
        ),
    );
    // Expired.
    let mut expired = login(95, "Old VPN", "e", "Zq8!rT3#wY6$uI1@", "", 6);
    expired.times.expires = true;
    expired.times.expiry_time = corpus::at(60 * 24 * 399);
    corpus::add_entry(&mut vault, 1, expired);
    let report = analyze(&vault, now);

    assert_eq!(report.reused, vec![vec![id(90), id(91)]]);
    assert_eq!(report.reused_with(&id(90)), 1);
    assert_eq!(
        report.reused_with(&id(92)),
        0,
        "one sign-in family is not reuse"
    );
    assert!(report.no_code.contains(&id(94)));
    assert!(
        !report.no_code.contains(&id(106)),
        "GitHub already has a code"
    );
    assert_eq!(report.expired, vec![id(95)]);
    assert_eq!(
        report.weakness(&id(101)),
        Some(Weakness::VeryWeak),
        "m-1 is very weak"
    );
    assert!(report.old.contains(&id(101)), "unchanged for over a year");
    let score = report.score.unwrap();
    assert!(score < 60, "{score}");
    assert!(report.attention >= 8);
}
