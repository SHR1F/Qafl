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

import type { LanguageSetting } from './contract';

/**
 * The one place that decides the extension's language, for every surface:
 * the popup, Settings, the field icon, the inline menu and the save card.
 *
 * Settings → Language is Automatic, English or العربية. Automatic follows
 * the browser's own language. The web page's language never decides: an
 * English person reading an Arabic site still gets English, and the
 * reverse.
 */

export type UiLanguage = 'en' | 'ar';

/** The browser's UI language, as the browser reports it. */
export function browserLanguage(): string {
  try {
    const ui = (globalThis as { chrome?: { i18n?: { getUILanguage?: () => string } } }).chrome?.i18n?.getUILanguage?.();
    if (ui) return ui;
  } catch {
    // Not available in this context; fall through to navigator.
  }
  return (globalThis as { navigator?: { language?: string } }).navigator?.language ?? 'en';
}

/** The language to show, from the setting and the browser's language. */
export function resolveLanguage(setting: LanguageSetting | undefined, browser: string = browserLanguage()): UiLanguage {
  if (setting === 'en' || setting === 'ar') return setting;
  return browser.toLowerCase().startsWith('ar') ? 'ar' : 'en';
}

/** Set lang and dir on a document (or an element) for the language. */
export function applyLanguage(target: Document | HTMLElement, language: UiLanguage): void {
  const element = 'documentElement' in target ? target.documentElement : target;
  element.lang = language;
  element.dir = language === 'ar' ? 'rtl' : 'ltr';
}

/**
 * Call `onChange` with the new language whenever Settings → Language
 * changes, in any open surface, with no reload. Returns a stop function.
 */
export function watchLanguage(onChange: (language: UiLanguage) => void, current?: UiLanguage): () => void {
  const storage = (globalThis as { chrome?: typeof chrome }).chrome?.storage;
  if (!storage?.onChanged) return () => {};
  let last: UiLanguage | undefined = current;
  const listener = (changes: Record<string, chrome.storage.StorageChange>, area: string) => {
    if (area !== 'sync' || !changes.settings) return;
    const value = changes.settings.newValue as { language?: unknown } | undefined;
    const setting = value?.language === 'en' || value?.language === 'ar' ? value.language : 'auto';
    const next = resolveLanguage(setting);
    if (next === last) return;
    last = next;
    onChange(next);
  };
  storage.onChanged.addListener(listener);
  return () => storage.onChanged.removeListener(listener);
}
