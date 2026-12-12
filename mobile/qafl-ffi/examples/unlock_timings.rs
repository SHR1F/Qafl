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

//! Times each phase of unlocking a vault, the way the Android app does it:
//! read the file, derive the key, decrypt, parse, build the indexes, list the
//! items, then Safety. Prints times only, never anything from the vault.
//!
//! Usage: `unlock_timings <vault.kdbx> <password> [runs]` (default 5 runs;
//! the median of each phase is printed).

use std::time::Instant;

use qafl_ffi::QaflVault;

fn median(mut values: Vec<f64>) -> f64 {
    values.sort_by(f64::total_cmp);
    values[values.len() / 2]
}

fn main() {
    let mut args = std::env::args().skip(1);
    let path = args
        .next()
        .expect("usage: unlock_timings <vault.kdbx> <password> [runs]");
    let password = args.next().expect("password");
    let runs: usize = args.next().map_or(5, |n| n.parse().expect("runs"));
    let names = [
        "file read",
        "header",
        "key derivation",
        "decrypt",
        "parse",
        "indexes",
        "item list",
        "safety",
        "total",
    ];
    let mut samples: Vec<Vec<f64>> = vec![Vec::new(); names.len()];
    for _ in 0..runs {
        let started = Instant::now();
        let bytes = std::fs::read(&path).expect("read");
        let read_ms = started.elapsed().as_secs_f64() * 1000.0;
        let vault = QaflVault::unlock(bytes, Some(password.clone().into_bytes()), None, 4096)
            .expect("unlock");
        let t = vault.unlock_timings();
        let list = Instant::now();
        let items = vault.items().expect("items");
        let list_ms = list.elapsed().as_secs_f64() * 1000.0;
        let safety = Instant::now();
        vault.safety(0).expect("safety");
        let safety_ms = safety.elapsed().as_secs_f64() * 1000.0;
        let total = started.elapsed().as_secs_f64() * 1000.0;
        assert!(!items.is_empty());
        vault.lock();
        for (i, v) in [
            read_ms,
            t.header_ms,
            t.kdf_ms,
            t.decrypt_ms,
            t.parse_ms,
            t.index_ms,
            list_ms,
            safety_ms,
            total,
        ]
        .into_iter()
        .enumerate()
        {
            samples[i].push(v);
        }
    }
    for (name, values) in names.iter().zip(samples) {
        println!("{name:>15}: {:9.2} ms", median(values));
    }
}
