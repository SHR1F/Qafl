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

//! Prints the core's timings for the MOBILE.md §10 budgets on a
//! 10,000-item vault: `cargo run --release --example speed`.

#[path = "../tests/common/merge_corpus.rs"]
mod merge_corpus;

use std::time::{Duration, Instant};

use qafl_core::{DomainIndex, MergeMode, SearchIndex};

fn main() {
    let mut vault = merge_corpus::base();
    for n in 0..10_000u64 {
        merge_corpus::add_entry(
            &mut vault,
            [1, 2, 3, 4, 5][(n % 5) as usize],
            merge_corpus::login(
                100_000 + n,
                &format!("Site {n} حساب"),
                &format!("user{n}"),
                "x",
                &format!("https://s{n}.example.com"),
                n as i64,
            ),
        );
    }

    let start = Instant::now();
    let search = SearchIndex::build(&vault);
    let domains = DomainIndex::build(&vault);
    println!("indexes built at unlock: {:?}", start.elapsed());

    let mut samples = Vec::new();
    for query in [
        "s", "si", "sit", "site", "site 9", "site 99", "حس", "حساب", "user5", "zzz",
    ] {
        let start = Instant::now();
        std::hint::black_box(search.search(query, 200));
        samples.push(start.elapsed());
    }
    samples.sort();
    println!(
        "search keystroke: median {:?}, max {:?} (budget 16 ms)",
        samples[samples.len() / 2],
        samples[samples.len() - 1]
    );

    let start = Instant::now();
    for n in 0..10_000 {
        std::hint::black_box(domains.lookup_web(&format!("s{n}.example.com")));
    }
    println!(
        "autofill lookup: {:?} each (budget 100 ms for the whole response)",
        start.elapsed() / 10_000
    );

    let mut other = vault.clone();
    other.root_group.entries.truncate(1);
    let start = Instant::now();
    let summary = vault.merge_from(&other, MergeMode::Synchronize);
    let merge: Duration = start.elapsed();
    println!("merge of two 10,000-item copies: {merge:?} ({summary:?})");
}
