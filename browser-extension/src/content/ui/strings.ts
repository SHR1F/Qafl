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

import { resolveLanguage } from '../../shared/language';

export const en = {
  openQafl: 'Open Qafl',
  menuTitle: 'Qafl',
};

export const ar: Record<keyof typeof en, string> = {
  openQafl: 'فتح قفل',
  menuTitle: 'قفل',
};

export type UiLanguage = keyof typeof languages;
const languages = { en, ar };

let current: 'en' | 'ar' = resolveLanguage('auto');

/** Settings → Language, resolved by the content script (shared/language.ts). */
export function setUiLanguage(language: 'en' | 'ar'): void {
  current = language;
}

/**
 * The language for the in-page icon and frames: Settings → Language
 * (Automatic follows the browser). The page's own lang attribute is
 * deliberately ignored.
 */
export function languageOf(_doc?: Document): 'en' | 'ar' {
  return current;
}

export function t(language: 'en' | 'ar', key: keyof typeof en, values: Record<string, string | number> = {}): string {
  return languages[language][key].replace(/\{(\w+)\}/g, (match, name: string) =>
    Object.hasOwn(values, name) ? String(values[name]) : match);
}
