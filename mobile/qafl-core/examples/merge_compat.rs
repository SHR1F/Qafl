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

//! Tool for the KeePassXC merge comparison (`scripts/merge-compat.sh`).
//!
//! ```text
//! merge_compat corpus <dir>                    write <dir>/<case>/{target,source}.kdbx
//! merge_compat merge <target> <source> <out>   merge (KeepNewer) and save to <out>
//! merge_compat dump <file>                     print the canonical content dump
//! ```
//!
//! Every corpus vault uses the password in `merge_corpus::PASSWORD`.
//! The dump prints hashes, never values.

#[path = "../tests/common/merge_corpus.rs"]
mod merge_corpus;

use std::path::Path;
use std::process::ExitCode;

use qafl_core::compat::canonical_dump;
use qafl_core::{CompositeKey, MergeMode, Vault};

fn open(path: &Path) -> Vault {
    let bytes = std::fs::read(path).unwrap_or_else(|e| panic!("read {}: {e}", path.display()));
    Vault::open(&bytes, &CompositeKey::password(merge_corpus::PASSWORD))
        .unwrap_or_else(|e| panic!("open {}: {e}", path.display()))
}

fn main() -> ExitCode {
    let args: Vec<String> = std::env::args().skip(1).collect();
    let key = CompositeKey::password(merge_corpus::PASSWORD);
    match args
        .iter()
        .map(String::as_str)
        .collect::<Vec<_>>()
        .as_slice()
    {
        ["corpus", dir] => {
            for case in merge_corpus::cases() {
                let case_dir = Path::new(dir).join(case.name);
                std::fs::create_dir_all(&case_dir).unwrap();
                std::fs::write(
                    case_dir.join("target.kdbx"),
                    case.target.save(&key).unwrap(),
                )
                .unwrap();
                std::fs::write(
                    case_dir.join("source.kdbx"),
                    case.source.save(&key).unwrap(),
                )
                .unwrap();
                println!("{}", case.name);
            }
            ExitCode::SUCCESS
        }
        ["merge", target, source, out] => {
            let mut vault = open(Path::new(target));
            let other = open(Path::new(source));
            let summary = vault.merge_from(&other, MergeMode::KeepNewer);
            eprintln!("{summary:?}");
            std::fs::write(out, vault.save(&key).unwrap()).unwrap();
            ExitCode::SUCCESS
        }
        ["dump", file] => {
            print!("{}", canonical_dump(&open(Path::new(file))));
            ExitCode::SUCCESS
        }
        _ => {
            eprintln!(
                "usage: merge_compat corpus <dir> | merge <target> <source> <out> | dump <file>"
            );
            ExitCode::FAILURE
        }
    }
}
