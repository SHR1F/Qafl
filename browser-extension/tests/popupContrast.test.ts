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
import { ar, en } from '../src/popup/strings';
import { TINT_COUNT } from '../src/popup/kit';

const tokensCss = readFileSync(new URL('../src/shared/tokens.css', import.meta.url), 'utf8');
const popupCss = readFileSync(new URL('../src/popup/popup.css', import.meta.url), 'utf8');

function themeTokens(name: 'light' | 'dark'): Record<string, string> {
  const start = tokensCss.indexOf(`[data-theme="${name}"]`);
  const end = tokensCss.indexOf('\n}', start);
  const block = tokensCss.slice(start, end);
  const tokens: Record<string, string> = {};
  for (const [, key, value] of block.matchAll(/--([\w-]+):\s*(#[0-9A-Fa-f]{6})/g)) {
    tokens[key] = value;
  }
  return tokens;
}

function luminance(hex: string): number {
  const [r, g, b] = [1, 3, 5].map(index => {
    const channel = Number.parseInt(hex.slice(index, index + 2), 16) / 255;
    return channel <= 0.03928 ? channel / 12.92 : ((channel + 0.055) / 1.055) ** 2.4;
  });
  return 0.2126 * r + 0.7152 * g + 0.0722 * b;
}

function contrast(a: string, b: string): number {
  const [high, low] = [luminance(a), luminance(b)].sort((x, y) => y - x);
  return (high + 0.05) / (low + 0.05);
}

for (const theme of ['light', 'dark'] as const) {
  describe(`popup contrast (${theme})`, () => {
    const tokens = themeTokens(theme);

    it('passes WCAG AA 4.5:1 for all 6 deterministic host monogram tints', () => {
      for (let i = 0; i < TINT_COUNT; i++) {
        const fg = tokens[`tint-${i}-fg`];
        const bg = tokens[`tint-${i}-bg`];
        expect(fg, `tint-${i}-fg`).toBeDefined();
        expect(bg, `tint-${i}-bg`).toBeDefined();
        expect(contrast(fg, bg), `tint-${i} (${fg} on ${bg})`).toBeGreaterThanOrEqual(4.5);
      }
    });

    it('passes WCAG AA 4.5:1 for text and semantic strength words on new popup surfaces', () => {
      const surfaces = ['bg-surface', 'bg-shell', 'bg-surface-2', 'bg-hover', 'bg-selected'];
      const textTokens = [
        'text-primary',
        'text-secondary',
        'accent',
        'accent-subtle-text',
        'danger',
        'warning',
        'strength-good',
        'success',
      ];
      for (const surface of surfaces) {
        expect(tokens[surface], surface).toBeDefined();
        for (const text of textTokens) {
          expect(tokens[text], text).toBeDefined();
          expect(
            contrast(tokens[text], tokens[surface]),
            `${text} (${tokens[text]}) on ${surface} (${tokens[surface]})`,
          ).toBeGreaterThanOrEqual(4.5);
        }
      }
    });

    it('passes WCAG AA 4.5:1 for locked/disconnected state buttons and links', () => {
      expect(contrast(tokens['accent-on'], tokens['accent'])).toBeGreaterThanOrEqual(4.5);
      expect(contrast(tokens['accent-on'], tokens['accent-hover'])).toBeGreaterThanOrEqual(4.5);
      expect(contrast(tokens['accent'], tokens['bg-surface'])).toBeGreaterThanOrEqual(4.5);
      expect(contrast(tokens['accent-subtle-text'], tokens['accent-subtle'])).toBeGreaterThanOrEqual(4.5);
      expect(contrast(tokens['text-primary'], tokens['bg-surface'])).toBeGreaterThanOrEqual(4.5);
      expect(contrast(tokens['text-secondary'], tokens['bg-surface'])).toBeGreaterThanOrEqual(4.5);
    });

    it('passes WCAG 3:1 for countdown ring strokes on grouped field surface', () => {
      expect(contrast(tokens['accent'], tokens['bg-surface-2'])).toBeGreaterThanOrEqual(3);
      expect(contrast(tokens['warning'], tokens['bg-surface-2'])).toBeGreaterThanOrEqual(3);
    });
  });
}

describe('popup stylesheet spacing, RTL and motion guardrails', () => {
  const ALLOWED_SPACING = new Set([0, 2, 4, 6, 8, 12, 16, 20, 24]);

  it('uses only 2/4/6/8/12/16/20/24 px values for margins, paddings and gaps', () => {
    const stripped = popupCss.replace(/\/\*[\s\S]*?\*\//g, '');
    const offenders: string[] = [];
    const propRegex = /\b(?:margin|padding)(?:-(?:top|bottom|inline|block|inline-start|inline-end|block-start|block-end))?\s*:\s*([^;]+);|\b(?:row-|column-)?gap\s*:\s*([^;]+);/g;
    for (const match of stripped.matchAll(propRegex)) {
      const value = (match[1] ?? match[2] ?? '').trim();
      for (const pxMatch of value.matchAll(/(-?\d+(?:\.\d+)?)px\b/g)) {
        const px = Math.abs(Number(pxMatch[1]));
        if (!ALLOWED_SPACING.has(px)) offenders.push(`${match[0].trim()} (${px}px)`);
      }
    }
    expect(offenders).toEqual([]);
  });

  it('uses logical directional properties instead of physical left/right spacing or borders', () => {
    const stripped = popupCss.replace(/\/\*[\s\S]*?\*\//g, '');
    expect(stripped).not.toMatch(/\b(?:margin|padding|border)-(?:left|right)\s*:/);
  });

  it('enforces fixed 680 x 500 px geometry, 288 px list pane, and prefers-reduced-motion', () => {
    expect(popupCss).toContain('width: 680px;');
    expect(popupCss).toContain('height: 500px;');
    expect(popupCss).toContain('width: 288px;');
    expect(popupCss).toContain('@media (prefers-reduced-motion: reduce)');
  });
});

describe('popup bilingual strings parity', () => {
  it('provides non-empty English and Arabic strings with matching placeholders for every key', () => {
    const enKeys = Object.keys(en) as (keyof typeof en)[];
    const arKeys = Object.keys(ar) as (keyof typeof ar)[];
    expect(arKeys.sort()).toEqual([...enKeys].sort());
    const placeholders = (text: string) => [...text.matchAll(/\{(\w+)\}/g)].map(m => m[1]).sort();
    for (const key of enKeys) {
      expect(en[key].trim().length, `en.${key}`).toBeGreaterThan(0);
      expect(ar[key].trim().length, `ar.${key}`).toBeGreaterThan(0);
      expect(placeholders(ar[key]), `placeholders for ${key}`).toEqual(placeholders(en[key]));
    }
  });
});
