// Copyright (C) 2026 Qafl contributors
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program.  If not, see <http://www.gnu.org/licenses/>.

import { readFileSync } from 'node:fs';
import { describe, expect, it } from 'vitest';

// Every surface (popup, inline menu, save card, settings) draws its corners,
// type sizes, shadows and input borders from the one scale in tokens.css, so
// they read as one product.
// The list of style sheets comes from the glob; their text is read from disk,
// because vitest hands CSS imports to tests as empty strings.
const files = Object.keys(import.meta.glob('../src/**/*.css'));
const sheets = Object.fromEntries(files.map(file => [file, readFileSync(new URL(file, import.meta.url), 'utf8')]));
const surfaceSheets = Object.entries(sheets).filter(([file]) => !file.endsWith('shared/tokens.css'));

describe('one design scale', () => {
  it('every corner comes from the scale', () => {
    expect(Object.keys(sheets).length).toBeGreaterThanOrEqual(6);
    expect(Object.values(sheets).every(css => css.length > 0)).toBe(true);
    const stray = Object.entries(sheets).flatMap(([file, css]) =>
      [...css.matchAll(/border-radius:\s*([^;}]+)/g)]
        .map(match => match[1].trim())
        .filter(value => !/^var\(--radius(-xs|-sm|-lg|-pill|-bolt)?\)$/.test(value) && value !== '50%' && value !== '0')
        .map(value => `${file}: ${value}`));
    expect(stray).toEqual([]);
  });

  it('every font size in surface stylesheets comes from the scale', () => {
    const straySize = surfaceSheets.flatMap(([file, css]) =>
      [...css.matchAll(/font-size:\s*([^;}]+)/g)]
        .map(match => match[1].trim())
        .filter(value => !/^var\(--text-[\w-]+\)$/.test(value))
        .map(value => `${file}: font-size: ${value}`));
    const strayShorthand = surfaceSheets.flatMap(([file, css]) =>
      [...css.matchAll(/(?:^|[;{\s])font:\s*([^;}]+)/g)]
        .map(match => match[1].trim())
        .filter(value => value !== 'inherit')
        .map(value => `${file}: font: ${value}`));
    expect([...straySize, ...strayShorthand]).toEqual([]);
  });

  it('no literal colours or drop shadows live outside tokens.css', () => {
    const strayColors = surfaceSheets.flatMap(([file, css]) => {
      // Strip data-URI SVG masks and alpha-only gradient masks (not painted colours).
      const stripped = css
        .replace(/url\("data:image\/svg\+xml,[^"]+"\)/g, '')
        .replace(/linear-gradient\(#000,\s*transparent\)/g, '');
      const matches = [
        ...stripped.matchAll(/rgba?\([^)]+\)/g),
        ...stripped.matchAll(/#[0-9a-fA-F]{3,8}\b/g),
      ];
      return matches.map(match => `${file}: ${match[0]}`);
    });
    const strayShadows = surfaceSheets.flatMap(([file, css]) =>
      [...css.matchAll(/box-shadow:\s*([^;}]+)/g)]
        .map(match => match[1].trim())
        .filter(value =>
          !/^var\(--shadow-[\w-]+\)$/.test(value)
          && !/^inset\b/.test(value)
          && !/^0 0 0 1px var\(--accent\)$/.test(value))
        .map(value => `${file}: box-shadow: ${value}`));
    expect([...strayColors, ...strayShadows]).toEqual([]);
  });

  it('text and select inputs keep the high-contrast --border-input boundary', () => {
    const inputSelectors = /(?:#popup-search|\.search-input|\.site-input|\.language-select)\s*\{[^}]*\}/g;
    const lowContrast = surfaceSheets.flatMap(([file, css]) =>
      [...css.matchAll(inputSelectors)]
        .filter(match => /border:\s*1px solid var\(--border-(subtle|strong)\)/.test(match[0]))
        .map(match => `${file}: ${match[0].split('{')[0].trim()}`));
    expect(lowContrast).toEqual([]);
  });

  it('the scale is defined once, in tokens.css', () => {
    const tokens = Object.entries(sheets).find(([file]) => file.endsWith('shared/tokens.css'))![1];
    for (const name of ['--radius-xs', '--radius-sm', '--radius', '--radius-lg', '--text-xs', '--text-sm', '--text-md',
      '--text-heading', '--text-lg', '--text-xl', '--text-code', '--text-display', '--text-code-lg',
      '--control-h', '--control-h-lg', '--row-h']) {
      expect(tokens).toMatch(new RegExp(`${name}:\\s*\\d+px`));
    }
    for (const name of ['--bg-sunken', '--text-selected-secondary', '--shadow-control', '--shadow-popover']) {
      expect(tokens).toMatch(new RegExp(`${name}:`));
    }
  });
});
