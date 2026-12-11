#!/usr/bin/env bash
# Compare qafl-core's merge with KeePassXC's, by content, on the merge
# corpus (tests/common/merge_corpus.rs).
#
# For every case: copy target.kdbx, run `keepassxc-cli merge` with the
# source into the copy, run the Rust merge into another file, then
# compare the canonical dumps of both results. The dumps contain only
# hashes, never values.
#
# Needs keepassxc-cli on PATH (Ubuntu: apt install keepassxc).
# Usage: scripts/merge-compat.sh [work-dir]
set -euo pipefail

cd "$(dirname "$0")/.."
work="${1:-$(mktemp -d)}"
password="qafl-merge-corpus"

cargo build --quiet --locked --example merge_compat
tool=target/debug/examples/merge_compat

echo "KeePassXC: $(keepassxc-cli --version)"
mkdir -p "$work"
"$tool" corpus "$work/corpus" > "$work/cases.txt"

failed=0
while IFS= read -r name; do
    dir="$work/corpus/$name"
    cp "$dir/target.kdbx" "$dir/kpxc.kdbx"
    # -s: the source opens with the target's credentials.
    printf '%s\n' "$password" | keepassxc-cli merge -q -s "$dir/kpxc.kdbx" "$dir/source.kdbx" > /dev/null
    "$tool" merge "$dir/target.kdbx" "$dir/source.kdbx" "$dir/rust.kdbx" 2> /dev/null
    "$tool" dump "$dir/kpxc.kdbx" > "$dir/kpxc.txt"
    "$tool" dump "$dir/rust.kdbx" > "$dir/rust.txt"
    if diff -u "$dir/kpxc.txt" "$dir/rust.txt" > "$dir/diff.txt"; then
        echo "same      $name"
    else
        echo "DIFFERENT $name"
        cat "$dir/diff.txt"
        failed=1
    fi
done < "$work/cases.txt"

if [ "$failed" -ne 0 ]; then
    echo "The Rust merge differs from keepassxc-cli merge."
    exit 1
fi
echo "Every case matches keepassxc-cli merge."
