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
import * as popupStrings from '../src/popup/strings';
import * as optionsStrings from '../src/options/strings';
import * as inlineStrings from '../src/inline/strings';
import * as promptStrings from '../src/prompt/strings';
import * as contentStrings from '../src/content/ui/strings';

interface StringTable {
  name: string;
  en: Record<string, string>;
  ar: Record<string, string>;
}

const tables: StringTable[] = [
  { name: 'popup', en: popupStrings.en, ar: popupStrings.ar },
  { name: 'options', en: optionsStrings.en, ar: optionsStrings.ar },
  { name: 'inline', en: inlineStrings.en, ar: inlineStrings.ar },
  { name: 'prompt', en: promptStrings.en, ar: promptStrings.ar },
  { name: 'content/ui', en: contentStrings.en, ar: contentStrings.ar },
];

const placeholders = (value: string) => [...value.matchAll(/\{\w+\}/g)].map(match => match[0]).sort();

describe('English and Arabic translations', () => {
  for (const table of tables) {
    describe(table.name, () => {
      const keys = Object.keys(table.en);

      it('provides the same keys in both languages', () => {
        expect(Object.keys(table.ar).sort()).toEqual([...keys].sort());
      });

      it('contains no empty translations', () => {
        for (const key of keys) {
          expect(table.en[key].trim(), `English ${key}`).not.toBe('');
          expect(table.ar[key].trim(), `Arabic ${key}`).not.toBe('');
        }
      });

      it('preserves every placeholder in both languages', () => {
        for (const key of keys) {
          expect(placeholders(table.ar[key]), key).toEqual(placeholders(table.en[key]));
        }
      });
    });
  }

  it('interpolates dynamic values', () => {
    expect(popupStrings.translate('en', 'genStrength', { bits: 112 })).toBe('112 bits');
    expect(optionsStrings.translate('ar', 'removeSite', { site: 'https://example.test' }))
      .toContain('https://example.test');
    expect(inlineStrings.t('en', 'signingInAs', { account: 'sara@example.com' }))
      .toBe('Signing in as sara@example.com');
    expect(promptStrings.t('ar', 'saveForSite', { site: 'example.com' }))
      .toContain('example.com');
  });
});
