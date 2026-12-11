#!/usr/bin/env bash
# Rebuilds ../angular-20.3.min.js, the Angular test harness the e2e fill
# corpus and tests/fillFrameworks.test.ts load. It runs in JIT mode so each
# fixture page can declare its own template, and in zoneless mode.
# Run from this folder; needs network access to the npm registry once.
set -euo pipefail
work=$(mktemp -d)
cp app.ts entry.ts "$work/"
cd "$work"
npm init -y >/dev/null
npm install --silent --no-audit --no-fund \
  @angular/core@20.3.36 @angular/common@20.3.36 @angular/forms@20.3.36 \
  @angular/platform-browser@20.3.36 @angular/compiler@20.3.36 rxjs@7 esbuild@0.25
npx esbuild entry.ts --bundle --minify --format=iife --target=es2022 --legal-comments=eof \
  --define:ngDevMode=false --define:ngJitMode=true --outfile=angular-20.3.min.js
cd - >/dev/null
cp "$work/angular-20.3.min.js" ../angular-20.3.min.js
rm -r -- "$work"
