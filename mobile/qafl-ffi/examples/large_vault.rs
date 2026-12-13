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

//! Writes a realistic test vault shaped like a real person's: 640 items, about
//! 360 of them flagged by Safety, Arabic and English titles, empty, very long and
//! emoji titles, missing fields, folders, favourites, history, a recycle bin and
//! items of every type. Every value is made up; nothing comes from a real vault.
//!
//! Usage: `large_vault <out.kdbx> [light|phone]` (password "large").
//! `light` (the default) uses a quick key derivation for UI tests; `phone`
//! uses Argon2id with 64 MiB, 2 lanes and 3 passes, like a desktop vault, for
//! measuring unlock time.
//!
//! The same items come out on every run (a fixed seed); only the item ids and
//! salts differ.

use qafl_core::item_type;
use qafl_core::model::{Entry, Group};
use qafl_core::{Argon2Settings, Cipher, CompositeKey, Compression, KdbxTime, KdfSettings, Vault};

/// Total items outside the recycle bin.
const ITEMS: u32 = 640;

/// Hosts that the bundled 2FA list says offer one-time codes: a login for
/// one of these without a code is flagged ("no code").
const CODE_SITES: &[&str] = &[
    "github.com",
    "dropbox.com",
    "discord.com",
    "coinbase.com",
    "binance.com",
    "cloudflare.com",
    "digitalocean.com",
    "ebay.com",
    "epicgames.com",
    "etsy.com",
    "figma.com",
    "gitlab.com",
    "booking.com",
    "canva.com",
    "airtable.com",
    "asana.com",
    "bitwarden.com",
    "box.com",
    "calendly.com",
    "coursera.org",
];

/// Hosts that are not in the list.
const PLAIN_SITES: &[&str] = &[
    "lumen-bank.example",
    "harbor-mail.example",
    "cedar-shop.example",
    "atlas-travel.example",
    "nova-games.example",
    "pixel-news.example",
    "orbit-cloud.example",
    "maple-health.example",
    "متجر-مثال.example",
    "quartz-forum.example",
    "river-school.example",
    "summit-gym.example",
];

const EN_WORDS: &[&str] = &[
    "Lumen", "Harbor", "Cedar", "Atlas", "Nova", "Pixel", "Orbit", "Maple", "Quartz", "River",
    "Summit", "Tide", "Vertex", "Willow", "Zenith",
];
const AR_WORDS: &[&str] = &[
    "بنك",
    "متجر",
    "بريد",
    "سفر",
    "عمل",
    "الجامعة",
    "المدرسة",
    "النادي",
    "البنك الأهلي",
    "حساب",
    "شبكة",
    "مكتب",
];
const KINDS: &[&str] = &[
    "Bank", "Mail", "Shop", "Cloud", "Travel", "Games", "News", "Health", "Forum", "School",
];

/// Titles that have broken list screens elsewhere: empty, blank, very long,
/// emoji sequences, mixed directions, combining marks, line breaks.
fn odd_title(n: usize) -> String {
    let combining: String = std::iter::repeat_n('\u{0301}', 120).collect();
    let titles: Vec<String> = vec![
        String::new(),
        " ".to_owned(),
        "\u{200F}".to_owned(),
        "🔥".to_owned(),
        "👨\u{200D}👩\u{200D}👧\u{200D}👦 Family streaming".to_owned(),
        "🇪🇬 بنك مصر 🇪🇬".to_owned(),
        "Very long ".repeat(220),
        "اسم طويل جدا ".repeat(160),
        "First line\nSecond line\nThird line".to_owned(),
        "Tab\tseparated\ttitle".to_owned(),
        format!("e{combining}"),
        "\u{202E}gnirts desrever".to_owned(),
        "Ｆｕｌｌｗｉｄｔｈ Ｂａｎｋ".to_owned(),
        "中文账户 · 日本語 · 한국어".to_owned(),
        "﷽ ﷺ".to_owned(),
        "<b>bold</b> & \"quotes\" 'too'".to_owned(),
        "%s %d %1$s %n {0} {{name}}".to_owned(),
        "🙂🙃😉👍🏽👩🏿‍💻🏳️‍🌈".to_owned(),
        "123456".to_owned(),
        "Mixed عربي English 123 نص".to_owned(),
        "— · —".to_owned(),
        "ـــــ".to_owned(),
    ];
    titles[n % titles.len()].clone()
}

/// A tiny deterministic generator so every run makes the same vault.
struct Lcg(u64);

impl Lcg {
    fn next(&mut self) -> u32 {
        self.0 = self
            .0
            .wrapping_mul(6_364_136_223_846_793_005)
            .wrapping_add(1_442_695_040_888_963_407);
        (self.0 >> 33) as u32
    }

    fn pick<'a>(&mut self, list: &[&'a str]) -> &'a str {
        list[self.next() as usize % list.len()]
    }
}

/// Not secret: made-up patterns for a throwaway test vault.
fn strong_password(rng: &mut Lcg) -> String {
    format!(
        "Qx{:08x}-{:08x}-Zr{}!",
        rng.next(),
        rng.next(),
        rng.next() % 97
    )
}

const WEAK_PASSWORDS: &[&str] = &[
    "123456",
    "password",
    "qwerty",
    "111111",
    "abc123",
    "iloveyou",
    "admin",
    "letmein",
    "monkey",
    "dragon",
    "sunshine",
    "princess",
    "football",
    "1234",
    "cairo2020",
    "ahmed123",
    "مرحبا",
    "pass",
    "welcome1",
    "000000",
];

const REUSED_PASSWORDS: &[&str] = &[
    "Shared-Pass-One-2019!",
    "Shared-Pass-Two-2021#",
    "Family-Wifi-7781",
    "Old-Work-Pass-55",
    "Summer-Holiday-2018",
];

fn main() {
    let mut args = std::env::args().skip(1);
    let out = args
        .next()
        .expect("usage: large_vault <out.kdbx> [light|phone]");
    let phone = args.next().as_deref() == Some("phone");
    let kdf = if phone {
        KdfSettings::Argon2id(Argon2Settings {
            salt: None,
            version: 0x13,
            iterations: 3,
            memory_kib: 64 * 1024,
            parallelism: 2,
        })
    } else {
        KdfSettings::Argon2id(Argon2Settings {
            salt: None,
            version: 0x13,
            iterations: 1,
            memory_kib: 8 * 1024,
            parallelism: 1,
        })
    };
    let mut vault = Vault::create(Cipher::ChaCha20, Compression::GZip, kdf).expect("create");
    vault.metadata.name = "Large test vault".to_owned();

    let now = KdbxTime::now().to_unix();
    let day = 86_400;
    let mut rng = Lcg(0x5afe_ca11_2026);

    // Folders, nested, with Arabic, emoji, empty and very long names.
    let root = vault.root_group.uuid;
    let mut folders = vec![root];
    let names = [
        "Banking",
        "البنوك",
        "Work",
        "🎮 Games",
        "Social",
        "التسوق",
        "",
        "A folder with a very long name that keeps going and going and going",
    ];
    for name in names {
        let mut group = Group::new();
        group.name = name.to_owned();
        folders.push(group.uuid);
        vault.root_group.children.push(group);
    }
    // Work / Projects / Old (two levels deep).
    let mut old = Group::new();
    old.name = "Old".to_owned();
    let old_uuid = old.uuid;
    let mut projects = Group::new();
    projects.name = "Projects".to_owned();
    projects.children.push(old);
    folders.push(projects.uuid);
    folders.push(old_uuid);
    vault.root_group.children[2].children.push(projects);

    let mut reused_round = 0usize;
    for i in 0..ITEMS {
        let mut entry = Entry::new();
        let folder = folders[rng.next() as usize % folders.len()];
        let arabic = i % 3 == 1;
        let word = if arabic {
            rng.pick(AR_WORDS)
        } else {
            rng.pick(EN_WORDS)
        };
        let kind = rng.pick(KINDS);
        let title = if i % 11 == 5 {
            odd_title(i as usize / 11)
        } else if arabic {
            format!("{word} {}", i % 50)
        } else {
            format!("{word} {kind}")
        };
        entry.set_title(title);
        entry.times.creation_time = KdbxTime::from_unix(now - i64::from(rng.next() % 560) * day);
        entry.times.last_modification_time = entry.times.creation_time;

        // What Safety should find, by share of the vault:
        //   ~22% no code (login on a code site without one)
        //   ~14% weak, ~11% reused across sites, ~6% expired or expiring,
        //   some overlap, plus old passwords; ~38% strong and up to date.
        let bucket = rng.next() % 100;
        match i % 16 {
            // Cards, notes, Wi-Fi and identities: not logins.
            0 => {
                let ty = ["card", "secure-note", "wifi", "identity"][(i / 16) as usize % 4];
                item_type::apply(&mut entry, item_type::by_id(ty).expect("type"));
                match ty {
                    "card" => {
                        entry.set_field_protected("Card number", "4111 1111 1111 1111", true);
                    }
                    "secure-note" => entry.set_notes("Made-up note.\nSecond line."),
                    "wifi" => {
                        entry.set_field("Network name", format!("Home-{}", i % 7));
                        entry.set_password(strong_password(&mut rng));
                    }
                    _ => entry.set_field("Email", format!("person{i}@mail.example")),
                }
                vault.add_entry(&folder, entry).expect("add");
                continue;
            }
            // Items with only a title.
            1 if i % 32 == 1 => {
                vault.add_entry(&folder, entry).expect("add");
                continue;
            }
            _ => {}
        }

        let code_site = bucket < 34;
        let host = if code_site {
            rng.pick(CODE_SITES).to_owned()
        } else {
            rng.pick(PLAIN_SITES).to_owned()
        };
        // Missing fields now and then.
        if i % 13 != 3 {
            let user = match i % 5 {
                0 => format!("user{i}@{host}"),
                1 => format!("مستخدم{i}"),
                2 => format!("{}{}", "averyveryverylongusername".repeat(8), i),
                _ => format!("user.{i}"),
            };
            entry.set_username(user);
        }
        if i % 17 != 4 {
            let url = match i % 23 {
                0 => format!("{host}/login"),
                1 => format!("http://192.168.1.{}", i % 250),
                2 => "androidapp://com.example.app".to_owned(),
                3 => "not a web address".to_owned(),
                4 => "https://مثال.مصر/دخول".to_owned(),
                _ => format!("https://www.{host}/signin?ref={i}"),
            };
            entry.set_url(url);
        }
        let password = if i % 19 == 7 {
            String::new()
        } else if (34..48).contains(&bucket) {
            rng.pick(WEAK_PASSWORDS).to_owned()
        } else if (48..59).contains(&bucket) {
            reused_round += 1;
            REUSED_PASSWORDS[reused_round % REUSED_PASSWORDS.len()].to_owned()
        } else {
            strong_password(&mut rng)
        };
        if !password.is_empty() {
            entry.set_password(password);
        }
        // Codes on a few of the code sites, and on some plain ones.
        if (code_site && bucket < 12) || (!code_site && bucket > 90) {
            entry.set_field_protected(
                "otp",
                "otpauth://totp/Test:user?secret=JBSWY3DPEHPK3PXP&issuer=Test",
                true,
            );
        }
        if (59..65).contains(&bucket) {
            entry.times.expires = true;
            let offset = if bucket < 62 {
                -i64::from(rng.next() % 300) - 1
            } else {
                i64::from(rng.next() % 25) + 1
            };
            entry.times.expiry_time = KdbxTime::from_unix(now + offset * day);
        }
        if i % 7 == 0 {
            entry.tags = "Favorite".to_owned();
        }
        if i % 29 == 0 {
            entry.set_notes("سطر أول\nSecond line with English\n".repeat(30));
        }
        if i % 41 == 0 {
            entry.add_attachment("readme.txt", b"made-up attachment".to_vec());
        }
        // A little history.
        if i % 9 == 0 {
            let mut previous = entry.clone();
            previous.history.clear();
            previous.set_password(strong_password(&mut rng));
            previous.times.last_modification_time = KdbxTime::from_unix(now - 800 * day);
            entry.history.push(previous);
        }
        vault.add_entry(&folder, entry).expect("add");
    }

    // A recycle bin with a few deleted items (Safety leaves them out).
    let mut bin = Group::new();
    bin.name = "Recycle Bin".to_owned();
    bin.icon_number = 43;
    let bin_uuid = bin.uuid;
    vault.root_group.children.push(bin);
    vault.metadata.recycle_bin_enabled = true;
    vault.metadata.recycle_bin_uuid = bin_uuid;
    for i in 0..12 {
        let mut entry = Entry::new();
        entry.set_title(format!("Deleted {i}"));
        entry.set_password("123456");
        vault.add_entry(&bin_uuid, entry).expect("add");
    }

    let report = qafl_core::safety::analyze(&vault, KdbxTime::now());
    // Counts only, never values.
    eprintln!(
        "large_vault: {} items, Safety attention {}, reused {} in {} groups, weak {}, no code {}, expired {}, expiring {}",
        vault.root_group.entry_count(),
        report.attention,
        report.reused_count(),
        report.reused.len(),
        report.weak.len(),
        report.no_code.len(),
        report.expired.len(),
        report.expiring.len(),
    );
    let bytes = vault.save(&CompositeKey::password("large")).expect("save");
    std::fs::write(out, bytes).expect("write");
}
