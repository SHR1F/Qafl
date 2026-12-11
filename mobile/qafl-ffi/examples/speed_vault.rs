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

//! Writes the 10,000-item vault the Android speed tests open (MOBILE.md §10).
//! The KDF is light on purpose: the budgets start after key derivation.
//!
//! Usage: `speed_vault <out.kdbx>` (password "speed").

use qafl_core::model::Entry;
use qafl_core::{Argon2Settings, Cipher, CompositeKey, Compression, KdfSettings, Vault};

const WORDS: &[&str] = &[
    "Lumen", "Harbor", "Cedar", "Atlas", "Nova", "Pixel", "Orbit", "Maple", "Quartz", "River",
    "Summit", "Tide", "Vertex", "Willow", "Zenith", "بنك", "متجر", "بريد", "سفر", "عمل",
];
const KINDS: &[&str] = &[
    "Bank", "Mail", "Shop", "Cloud", "Travel", "Games", "News", "Health",
];

fn main() {
    let out = std::env::args()
        .nth(1)
        .expect("usage: speed_vault <out.kdbx>");
    let kdf = KdfSettings::Argon2id(Argon2Settings {
        salt: None,
        version: 0x13,
        iterations: 1,
        memory_kib: 8 * 1024,
        parallelism: 1,
    });
    let mut vault = Vault::create(Cipher::ChaCha20, Compression::GZip, kdf).expect("create");
    vault.metadata.name = "Speed".to_owned();
    let root = vault.root_group.uuid;
    for i in 0..10_000u32 {
        let word = WORDS[(i as usize * 7) % WORDS.len()];
        let kind = KINDS[(i as usize * 3) % KINDS.len()];
        let mut entry = Entry::new();
        entry.set_title(format!("{word} {kind} {i:05}"));
        entry.set_username(format!("user{i}@site{}.example", i % 997));
        // Not secret: a fixed pattern for a throwaway test vault.
        entry.set_password(format!(
            "pattern-{:08x}-{}",
            i.wrapping_mul(2_654_435_761),
            i % 13
        ));
        entry.set_url(format!("https://login.site{}.example/{i}", i % 997));
        if i % 10 == 0 {
            entry.set_field_protected("otp", "otpauth://totp/x:y?secret=JBSWY3DPEHPK3PXP", true);
        }
        vault.add_entry(&root, entry).expect("add");
    }
    let bytes = vault.save(&CompositeKey::password("speed")).expect("save");
    std::fs::write(out, bytes).expect("write");
}
