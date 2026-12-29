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

import { describe, expect, it } from 'vitest';
import { MENU_SHADOW } from '../src/content/ui/layer';

/**
 * Every colour pair the extension draws text or controls with, checked
 * against WCAG 2.1: 4.5:1 for text, 3:1 for borders, focus rings and dots.
 * The values come from DESIGN.md section 18 (identity C).
 */

const css = Object.values(import.meta.glob<string>('../src/shared/tokens.css', {
  query: '?raw', import: 'default', eager: true,
}))[0];

function theme(name: string): Record<string, string> {
  const start = css.indexOf(`[data-theme="${name}"]`);
  const block = css.slice(start, css.indexOf('\n}', start));
  const tokens: Record<string, string> = {};
  for (const [, key, value] of block.matchAll(/--([\w-]+):\s*(#[0-9A-Fa-f]{6})/g)) tokens[key] = value;
  return tokens;
}

function luminance(hex: string): number {
  const [r, g, b] = [1, 3, 5].map(index => {
    const channel = parseInt(hex.slice(index, index + 2), 16) / 255;
    return channel <= 0.03928 ? channel / 12.92 : ((channel + 0.055) / 1.055) ** 2.4;
  });
  return 0.2126 * r + 0.7152 * g + 0.0722 * b;
}

function contrast(a: string, b: string): number {
  const [high, low] = [luminance(a), luminance(b)].sort((x, y) => y - x);
  return (high + 0.05) / (low + 0.05);
}

const SURFACES = ['bg-window', 'bg-shell', 'bg-surface', 'bg-surface-alt', 'bg-elevated', 'bg-control', 'bg-sunken'];
const TEXT = ['text-primary', 'text-secondary', 'text-placeholder', 'danger', 'warning',
  'accent-subtle-text', 'pw-letter', 'pw-digit', 'pw-symbol'];
const GRAPHICS = ['border-input', 'accent', 'success', 'warning-icon'];

const IDENTITY_C: Record<string, Record<string, string>> = {
  light: {
    'bg-window': '#F7F4EE', 'bg-surface': '#FFFDF9', 'bg-control': '#EFE9DF', 'bg-sunken': '#EFE9DF',
    'border-subtle': '#E8E1D5', 'border-strong': '#D3C8B6', 'border-input': '#857B6C',
    'text-primary': '#1F1B16', 'text-secondary': '#5E574D', 'text-selected-secondary': '#5E574D',
    'accent': '#007866', 'accent-on': '#FFFFFF', 'accent-subtle': '#DDF1E9', 'accent-subtle-text': '#0A5C4E',
    'warning-icon': '#A86C00', 'brass': '#8A6A28', 'danger': '#A6261C',
  },
  dark: {
    'bg-window': '#0D1919', 'bg-surface': '#122121', 'bg-control': '#1E3333', 'bg-sunken': '#1E3333',
    'border-subtle': '#223737', 'border-strong': '#2E4545', 'border-input': '#6F837F',
    'text-primary': '#E6EEEC', 'text-secondary': '#9DB1AD', 'text-selected-secondary': '#B4C7C3',
    'accent': '#2CC9A0', 'accent-on': '#04261C', 'accent-subtle': '#16382F', 'accent-subtle-text': '#A7F0D6',
    'warning-icon': '#F2C14E', 'brass': '#CDB27A', 'danger': '#F6A29A', 'bg-elevated': '#182A2A',
  },
};

for (const name of ['light', 'dark']) {
  describe(`${name} theme`, () => {
    const tokens = theme(name);

    it('uses the identity C colours from DESIGN.md', () => {
      for (const [key, value] of Object.entries(IDENTITY_C[name])) {
        expect(tokens[key]?.toUpperCase(), key).toBe(value);
      }
    });

    it('keeps every text colour at 4.5:1 or more on every surface', () => {
      for (const text of TEXT) {
        for (const surface of SURFACES) {
          expect(contrast(tokens[text], tokens[surface]), `${text} on ${surface}`).toBeGreaterThanOrEqual(4.5);
        }
      }
      for (const text of ['text-primary', 'text-secondary', 'text-selected-secondary']) {
        expect(contrast(tokens[text], tokens['accent-subtle']), `${text} on selection`).toBeGreaterThanOrEqual(4.5);
      }
      for (const text of ['text-primary', 'text-secondary']) {
        expect(contrast(tokens[text], tokens['bg-control-hover']), `${text} on hover`).toBeGreaterThanOrEqual(4.5);
      }
      expect(contrast(tokens['accent-on'], tokens['accent'])).toBeGreaterThanOrEqual(4.5);
      expect(contrast(tokens['accent-on'], tokens['accent-hover'])).toBeGreaterThanOrEqual(4.5);
      expect(contrast(tokens['accent-subtle-text'], tokens['accent-subtle'])).toBeGreaterThanOrEqual(4.5);
    });

    it('keeps borders, focus rings and status dots at 3:1 or more', () => {
      for (const graphic of GRAPHICS) {
        for (const surface of SURFACES) {
          expect(contrast(tokens[graphic], tokens[surface]), `${graphic} on ${surface}`).toBeGreaterThanOrEqual(3);
        }
      }
    });

    it('keeps the door readable: words at 4.5:1, its lock and lamp at 3:1', () => {
      for (const surface of ['door', 'door-raised']) {
        for (const text of ['door-text', 'door-title']) {
          expect(contrast(tokens[text], tokens[surface]), `${text} on ${surface}`).toBeGreaterThanOrEqual(4.5);
        }
        for (const part of ['bolt', 'pin', 'lamp']) {
          expect(contrast(tokens[part], tokens[surface]), `${part} on ${surface}`).toBeGreaterThanOrEqual(3);
        }
      }
      expect(contrast(tokens['bolt-on'], tokens['bolt'])).toBeGreaterThanOrEqual(4.5);
    });

    it('keeps amber and red notes readable on their own ground', () => {
      for (const note of ['warning', 'danger']) {
        for (const text of [note, 'text-primary', 'text-secondary']) {
          expect(contrast(tokens[text], tokens[`${note}-bg`]), `${text} on ${note}-bg`).toBeGreaterThanOrEqual(4.5);
        }
      }
    });

    it('keeps every letter tile at 4.5:1', () => {
      for (let index = 0; index < 8; index++) {
        expect(contrast(tokens[`tile-${index}-fg`], tokens[`tile-${index}-bg`]), `tile ${index}`)
          .toBeGreaterThanOrEqual(4.5);
      }
    });
  });
}

describe('fonts', () => {
  it('come packed with the extension, never from the network, and fall back to the system', () => {
    const sources = [...css.matchAll(/src:\s*([^;]+);/g)].map(match => match[1]);
    expect(sources.length).toBeGreaterThan(0);
    for (const source of sources) expect(source).toMatch(/^url\("fonts\/Qafl[A-Za-z-]+\.woff2"\) format\("woff2"\)$/);
    expect(css).not.toMatch(/https?:/);
    expect(css).toMatch(/--font-sans: "Qafl UI", "Qafl Arabic", system-ui/);
    expect(css).toMatch(/--font-mono: "Qafl Code", ui-monospace/);
  });
});

describe('menu elevation', () => {
  it('the in-page menu and save card use the light --shadow-menu token, the one copy kept in layer.ts', () => {
    expect(theme('light')['--shadow-menu'] ?? css.match(/--shadow-menu:\s*([^;]+);/)?.[1]).toBe(MENU_SHADOW);
  });
});

