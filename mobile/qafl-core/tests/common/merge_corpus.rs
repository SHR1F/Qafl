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

//! The merge corpus: pairs of vaults that diverged from one base, each
//! exercising one part of KeePassXC's merge rules. Shared by
//! `tests/merge.rs` and the `merge_compat` example, which CI runs
//! against `keepassxc-cli merge`.
//!
//! Every value is synthetic. UUIDs and times are fixed, so the corpus
//! is the same on every run; only salts and IVs differ between files.

#![allow(dead_code)]

use qafl_core::model::{CustomIcon, DeletedObject};
use qafl_core::{
    Argon2Settings, Cipher, Compression, Entry, Group, KdbxTime, KdfSettings, TimeInfo, Vault,
};
use uuid::Uuid;

/// Password of every corpus vault.
pub const PASSWORD: &str = "qafl-merge-corpus";

/// One corpus case: the target (the file merged into) and the source.
pub struct Case {
    pub name: &'static str,
    pub target: Vault,
    pub source: Vault,
}

pub fn id(n: u64) -> Uuid {
    format!("00000000-0000-4000-8000-{n:012}").parse().unwrap()
}

/// 2026-02-01T00:00:00Z plus `minutes`.
pub fn at(minutes: i64) -> KdbxTime {
    KdbxTime::new(
        KdbxTime::from_iso8601("2026-02-01T00:00:00Z")
            .unwrap()
            .seconds()
            + minutes * 60,
    )
}

fn times(created: i64, modified: i64) -> TimeInfo {
    TimeInfo {
        creation_time: at(created),
        last_modification_time: at(modified),
        last_access_time: at(modified),
        expiry_time: at(60 * 24 * 365),
        expires: false,
        usage_count: 0,
        location_changed: at(created),
        unknown_elements: Vec::new(),
        unknown_attributes: Vec::new(),
    }
}

fn cheap_kdf() -> KdfSettings {
    KdfSettings::Argon2id(Argon2Settings {
        salt: None,
        version: 0x13,
        iterations: 1,
        memory_kib: 1024,
        parallelism: 1,
    })
}

pub fn login(n: u64, title: &str, user: &str, password: &str, url: &str, minute: i64) -> Entry {
    let mut entry = Entry::new();
    entry.uuid = id(n);
    entry.times = times(minute, minute);
    entry.set_title(title);
    entry.set_username(user);
    entry.set_password(password);
    entry.set_url(url);
    entry
}

pub fn group(n: u64, name: &str, minute: i64) -> Group {
    let mut group = Group::new();
    group.uuid = id(n);
    group.name = name.to_owned();
    group.times = times(minute, minute);
    group
}

/// The shared base: root, Email, Banking/Cards, Work, and six logins.
pub fn base() -> Vault {
    let mut vault = Vault::create(Cipher::ChaCha20, Compression::GZip, cheap_kdf()).unwrap();
    vault.metadata.name = "Merge corpus".to_owned();
    vault.root_group = group(1, "Root", 0);

    let mut email = group(2, "Email", 1);
    email.entries.push(login(
        101,
        "Mail",
        "sara@example.com",
        "m-1",
        "https://mail.example.com",
        10,
    ));
    email.entries.push(login(
        102,
        "Work mail",
        "sara@work.example",
        "w-1",
        "https://work.example",
        11,
    ));

    let mut banking = group(3, "Banking", 2);
    let mut arabic = login(
        103,
        "حساب البنك",
        "sara.k",
        "b-1",
        "https://lumenbank.example",
        12,
    );
    arabic.set_notes("رصيد الحساب 💰");
    banking.entries.push(arabic);
    let mut cards = group(4, "Cards", 3);
    let mut card = login(104, "Visa", "", "", "", 13);
    card.set_field_protected("Card number", "4111 1111 1111 1111", true);
    card.set_field("Qafl type", "card");
    cards.entries.push(card);
    banking.children.push(cards);

    let work = group(5, "Work", 4);

    vault.root_group.entries.push(login(
        105,
        "Router",
        "admin",
        "r-1",
        "http://192.168.1.1",
        14,
    ));
    let mut otp = login(106, "GitHub", "sara", "g-1", "https://github.com", 15);
    otp.set_field_protected(
        "otp",
        "otpauth://totp/GitHub:sara?secret=JBSWY3DPEHPK3PXP&period=30&digits=6&issuer=GitHub",
        true,
    );
    otp.tags = "dev;work".to_owned();
    vault.root_group.entries.push(otp);

    vault.root_group.children.push(email);
    vault.root_group.children.push(banking);
    vault.root_group.children.push(work);
    vault
}

pub fn find_entry_mut(vault: &mut Vault, n: u64) -> &mut Entry {
    vault.root_group.find_entry_by_uuid_mut(&id(n)).unwrap()
}

/// Edit as KeePassXC does: the old version goes to history and the
/// modification time moves to `minute`.
pub fn edit(vault: &mut Vault, n: u64, minute: i64, change: impl FnOnce(&mut Entry)) {
    let entry = find_entry_mut(vault, n);
    let mut snapshot = entry.clone();
    snapshot.history.clear();
    entry.history.push(snapshot);
    change(entry);
    entry.times.last_modification_time = at(minute);
    entry.times.last_access_time = at(minute);
}

fn take_entry(group: &mut Group, uuid: &Uuid) -> Option<(Entry, Uuid)> {
    if let Some(pos) = group.entries.iter().position(|e| &e.uuid == uuid) {
        return Some((group.entries.remove(pos), group.uuid));
    }
    group
        .children
        .iter_mut()
        .find_map(|child| take_entry(child, uuid))
}

pub fn move_entry(vault: &mut Vault, n: u64, to_group: u64, minute: i64) {
    let (mut entry, from) = take_entry(&mut vault.root_group, &id(n)).unwrap();
    entry.previous_parent_group = Some(from);
    entry.times.location_changed = at(minute);
    vault
        .root_group
        .find_group_by_uuid_mut(&id(to_group))
        .unwrap()
        .entries
        .push(entry);
}

fn take_group(group: &mut Group, uuid: &Uuid) -> Option<(Group, Uuid)> {
    if let Some(pos) = group.children.iter().position(|g| &g.uuid == uuid) {
        return Some((group.children.remove(pos), group.uuid));
    }
    group
        .children
        .iter_mut()
        .find_map(|child| take_group(child, uuid))
}

pub fn move_group(vault: &mut Vault, n: u64, to_group: u64, minute: i64) {
    let (mut moved, from) = take_group(&mut vault.root_group, &id(n)).unwrap();
    moved.previous_parent_group = Some(from);
    moved.times.location_changed = at(minute);
    vault
        .root_group
        .find_group_by_uuid_mut(&id(to_group))
        .unwrap()
        .children
        .push(moved);
}

pub fn delete_entry(vault: &mut Vault, n: u64, minute: i64) {
    take_entry(&mut vault.root_group, &id(n)).unwrap();
    vault.deleted_objects.push(DeletedObject {
        uuid: id(n),
        deletion_time: at(minute),
        unknown_elements: Vec::new(),
        unknown_attributes: Vec::new(),
    });
}

pub fn delete_group(vault: &mut Vault, n: u64, minute: i64) {
    let (removed, _) = take_group(&mut vault.root_group, &id(n)).unwrap();
    fn record(vault: &mut Vault, group: &Group, minute: i64) {
        for entry in &group.entries {
            vault.deleted_objects.push(DeletedObject {
                uuid: entry.uuid,
                deletion_time: at(minute),
                unknown_elements: Vec::new(),
                unknown_attributes: Vec::new(),
            });
        }
        for child in &group.children {
            record(vault, child, minute);
        }
        vault.deleted_objects.push(DeletedObject {
            uuid: group.uuid,
            deletion_time: at(minute),
            unknown_elements: Vec::new(),
            unknown_attributes: Vec::new(),
        });
    }
    record(vault, &removed, minute);
}

pub fn add_entry(vault: &mut Vault, group_n: u64, entry: Entry) {
    vault
        .root_group
        .find_group_by_uuid_mut(&id(group_n))
        .unwrap()
        .entries
        .push(entry);
}

/// A valid 1x1 PNG, so every reader accepts the custom icon.
pub const PNG_1X1: [u8; 67] = [
    0x89, 0x50, 0x4e, 0x47, 0x0d, 0x0a, 0x1a, 0x0a, 0x00, 0x00, 0x00, 0x0d, 0x49, 0x48, 0x44, 0x52,
    0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x08, 0x06, 0x00, 0x00, 0x00, 0x1f, 0x15, 0xc4,
    0x89, 0x00, 0x00, 0x00, 0x0a, 0x49, 0x44, 0x41, 0x54, 0x78, 0x9c, 0x63, 0x00, 0x01, 0x00, 0x00,
    0x05, 0x00, 0x01, 0x0d, 0x0a, 0x2d, 0xb4, 0x00, 0x00, 0x00, 0x00, 0x49, 0x45, 0x4e, 0x44, 0xae,
    0x42, 0x60, 0x82,
];

fn pair(name: &'static str, change: impl FnOnce(&mut Vault, &mut Vault)) -> Case {
    let mut target = base();
    let mut source = base();
    change(&mut target, &mut source);
    Case {
        name,
        target,
        source,
    }
}

/// A deterministic generator (LCG), so the large case is stable.
struct Lcg(u64);

impl Lcg {
    fn next(&mut self, bound: u64) -> u64 {
        self.0 = self
            .0
            .wrapping_mul(6_364_136_223_846_793_005)
            .wrapping_add(1_442_695_040_888_963_407);
        (self.0 >> 33) % bound
    }
}

fn large_case() -> Case {
    let mut base_vault = base();
    for n in 0..240u64 {
        let group_n = [1, 2, 3, 4, 5][(n % 5) as usize];
        add_entry(
            &mut base_vault,
            group_n,
            login(
                1000 + n,
                &format!("Site {n}"),
                &format!("user{n}"),
                &format!("p{n}"),
                &format!("https://s{n}.example"),
                20 + n as i64,
            ),
        );
    }
    let mut target = base_vault.clone();
    let mut source = base_vault;
    let mut rng = Lcg(0x5eed_cafe);
    let mut minute = 2_000;
    for n in 0..240u64 {
        for side in 0..2 {
            let vault = if side == 0 { &mut target } else { &mut source };
            minute += 1 + rng.next(3) as i64;
            match rng.next(10) {
                0 | 1 => edit(vault, 1000 + n, minute, |e| {
                    e.set_password(format!("p{n}-{minute}"))
                }),
                2 => edit(vault, 1000 + n, minute, |e| {
                    e.set_title(format!("Site {n} ({minute})"))
                }),
                3 => move_entry(vault, 1000 + n, [2, 3, 5][rng.next(3) as usize], minute),
                4 => {
                    edit(vault, 1000 + n, minute, |e| {
                        e.set_username(format!("u{minute}"))
                    });
                    minute += 1;
                    edit(vault, 1000 + n, minute, |e| {
                        e.set_notes(format!("note {minute}"))
                    });
                }
                _ => {}
            }
        }
    }
    for n in 0..12u64 {
        minute += 1;
        add_entry(
            &mut source,
            2,
            login(5000 + n, &format!("New {n}"), "new", "n", "", minute),
        );
        add_entry(
            &mut target,
            3,
            login(6000 + n, &format!("Local {n}"), "loc", "l", "", minute),
        );
    }
    Case {
        name: "large-random",
        target,
        source,
    }
}

/// All corpus cases.
pub fn cases() -> Vec<Case> {
    vec![
        pair("identical", |_, _| {}),
        pair("disjoint-additions", |t, s| {
            add_entry(t, 2, login(201, "Local only", "a", "x", "", 500));
            add_entry(
                s,
                5,
                login(202, "Remote only", "b", "y", "https://remote.example", 501),
            );
        }),
        pair("source-newer-edit", |t, s| {
            edit(t, 101, 600, |e| e.set_password("m-target"));
            edit(s, 101, 700, |e| e.set_password("m-source"));
        }),
        pair("target-newer-edit", |t, s| {
            edit(s, 101, 600, |e| e.set_password("m-source"));
            edit(t, 101, 700, |e| e.set_password("m-target"));
        }),
        pair("only-source-edited", |_, s| {
            edit(s, 103, 650, |e| e.set_notes("ملاحظة جديدة"));
            edit(s, 103, 660, |e| e.set_username("sara.khalid"));
        }),
        pair("same-time-conflict", |t, s| {
            edit(t, 102, 640, |e| e.set_password("w-target"));
            edit(s, 102, 640, |e| e.set_password("w-source"));
        }),
        pair("entry-moved-in-source", |_, s| {
            move_entry(s, 105, 5, 800);
        }),
        pair("entry-moved-in-target-edited-in-source", |t, s| {
            move_entry(t, 105, 2, 800);
            edit(s, 105, 900, |e| e.set_password("r-2"));
        }),
        pair("entry-moved-both-sides", |t, s| {
            move_entry(t, 101, 3, 800);
            move_entry(s, 101, 5, 850);
        }),
        pair("group-renamed", |t, s| {
            let g = t.root_group.find_group_by_uuid_mut(&id(2)).unwrap();
            g.name = "Mail (local)".to_owned();
            g.times.last_modification_time = at(700);
            let g = s.root_group.find_group_by_uuid_mut(&id(3)).unwrap();
            g.name = "البنوك".to_owned();
            g.notes = "renamed remotely".to_owned();
            g.icon_number = 37;
            g.times.last_modification_time = at(710);
        }),
        pair("group-moved", |_, s| {
            move_group(s, 4, 5, 720);
        }),
        pair("new-nested-groups", |_, s| {
            let mut travel = group(10, "Travel", 730);
            let mut flights = group(11, "Flights", 731);
            flights.entries.push(login(
                301,
                "Airline",
                "sara",
                "a-1",
                "https://air.example",
                732,
            ));
            travel.entries.push(login(
                302,
                "Hotel",
                "sara",
                "h-1",
                "https://hotel.example",
                733,
            ));
            travel.children.push(flights);
            s.root_group.children.push(travel);
            move_entry(s, 106, 10, 740);
        }),
        pair("deleted-in-source", |_, s| {
            delete_entry(s, 102, 750);
        }),
        pair("deleted-in-target", |t, _| {
            delete_entry(t, 104, 750);
        }),
        pair("group-deleted-in-source", |_, s| {
            delete_group(s, 5, 760);
            delete_entry(s, 101, 761);
        }),
        pair("histories-both-sides", |t, s| {
            for k in 0..3 {
                edit(t, 106, 1000 + k * 10, |e| e.set_password(format!("t{k}")));
                edit(s, 106, 1005 + k * 10, |e| e.set_password(format!("s{k}")));
            }
        }),
        pair("history-limit", |t, s| {
            t.metadata.history_max_items = 3;
            s.metadata.history_max_items = 3;
            for k in 0..5 {
                edit(t, 101, 1100 + k * 10, |e| e.set_password(format!("t{k}")));
                edit(s, 101, 1105 + k * 10, |e| e.set_password(format!("s{k}")));
            }
        }),
        pair("history-unlimited", |t, s| {
            t.metadata.history_max_items = -1;
            for k in 0..2 {
                edit(t, 105, 1200 + k * 10, |e| e.set_password(format!("t{k}")));
                edit(s, 105, 1205 + k * 10, |e| e.set_password(format!("s{k}")));
            }
        }),
        pair("custom-icon", |_, s| {
            s.metadata.custom_icons.push(CustomIcon {
                uuid: id(900),
                data: PNG_1X1.to_vec(),
                name: "dot".to_owned(),
                last_modified: Some(at(1300)),
                unknown_elements: Vec::new(),
                unknown_attributes: Vec::new(),
            });
            edit(s, 101, 1301, |e| e.custom_icon_uuid = Some(id(900)));
        }),
        pair("attachments-and-fields", |t, s| {
            edit(t, 103, 1400, |e| {
                e.add_attachment("statement.txt", b"local".to_vec())
            });
            edit(s, 103, 1410, |e| {
                e.add_attachment("statement.txt", b"remote".to_vec());
                e.set_field_protected("PIN", "4321", true);
                e.tags = "bank;favorite".to_owned();
            });
        }),
        pair("expiry-and-tags", |_, s| {
            edit(s, 105, 1500, |e| {
                e.times.expires = true;
                e.times.expiry_time = at(60 * 24 * 200);
                e.tags = "Favorite".to_owned();
            });
        }),
        pair("meta-custom-data", |_, s| {
            s.metadata.custom_data.set("QaflSetting", "on");
            s.metadata
                .custom_data
                .set("KPXC_DECRYPTION_TIME_PREFERENCE", "1000");
        }),
        pair("entry-into-new-group", |t, s| {
            let work = group(12, "Projects", 1600);
            s.root_group
                .find_group_by_uuid_mut(&id(5))
                .unwrap()
                .children
                .push(work);
            move_entry(s, 102, 12, 1601);
            edit(t, 102, 1590, |e| e.set_notes("edited before the move"));
        }),
        large_case(),
    ]
}
