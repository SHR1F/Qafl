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

import type { ClipboardClearSeconds, GeneratorOptions, Settings } from './contract';
import { defaultGeneratorOptions } from './generator';

export const DEFAULT_SETTINGS: Settings = {
  language: 'auto',
  fieldIcon: true,
  openMenuOnFocus: true,
  offerToSave: true,
  autoSignIn: true,
  fieldIconOffSites: [],
  neverSaveSites: [],
  autoSignInOffSites: [],
  clipboardClearSeconds: 30,
  generator: { ...defaultGeneratorOptions },
};

export function clipboardSecondsOr(value: unknown): ClipboardClearSeconds {
  return value === 0 || value === 10 || value === 30 || value === 60 ? value : DEFAULT_SETTINGS.clipboardClearSeconds;
}

const STORAGE_KEY = 'settings';

function isObject(value: unknown): value is Record<string, unknown> {
  return typeof value === 'object' && value !== null && !Array.isArray(value);
}

function boolOr(value: unknown, fallback: boolean): boolean {
  return typeof value === 'boolean' ? value : fallback;
}

function siteList(value: unknown): string[] {
  if (!Array.isArray(value)) return [];
  const sites = value.flatMap(site => {
    if (typeof site !== 'string') return [];
    const cleaned = site.trim().toLowerCase().replace(/\/+$/, '');
    return cleaned && cleaned.length <= 253 ? [cleaned] : [];
  });
  return [...new Set(sites)];
}

function generatorOr(value: unknown): GeneratorOptions {
  const input = isObject(value) ? value : {};
  const fallback = defaultGeneratorOptions;
  return {
    mode: input.mode === 'passphrase' ? 'passphrase' : 'password',
    length: Math.min(64, Math.max(8,
      typeof input.length === 'number' && Number.isFinite(input.length) ? Math.trunc(input.length) : fallback.length)),
    letters: boolOr(input.letters, fallback.letters),
    digits: boolOr(input.digits, fallback.digits),
    symbols: boolOr(input.symbols, fallback.symbols),
    avoidLookAlikes: boolOr(input.avoidLookAlikes, fallback.avoidLookAlikes),
    words: Math.min(10, Math.max(3,
      typeof input.words === 'number' && Number.isFinite(input.words) ? Math.trunc(input.words) : fallback.words)),
    separator: typeof input.separator === 'string' && input.separator.length <= 8 ? input.separator : fallback.separator,
    capitalize: boolOr(input.capitalize, fallback.capitalize),
  };
}

/** Validate an unknown value into a complete Settings, filling defaults. */
export function normalizeSettings(value: unknown): Settings {
  const input = isObject(value) ? value : {};
  return {
    language: input.language === 'en' || input.language === 'ar' ? input.language : 'auto',
    fieldIcon: boolOr(input.fieldIcon, DEFAULT_SETTINGS.fieldIcon),
    openMenuOnFocus: boolOr(input.openMenuOnFocus, DEFAULT_SETTINGS.openMenuOnFocus),
    offerToSave: boolOr(input.offerToSave, DEFAULT_SETTINGS.offerToSave),
    autoSignIn: boolOr(input.autoSignIn, DEFAULT_SETTINGS.autoSignIn),
    fieldIconOffSites: siteList(input.fieldIconOffSites),
    neverSaveSites: siteList(input.neverSaveSites),
    autoSignInOffSites: siteList(input.autoSignInOffSites),
    clipboardClearSeconds: clipboardSecondsOr(input.clipboardClearSeconds),
    generator: generatorOr(input.generator),
  };
}

export interface SettingsStorage {
  get(key: string): Promise<Record<string, unknown>>;
  set(items: Record<string, unknown>): Promise<void>;
}

function syncStorage(): SettingsStorage {
  const sync = typeof chrome !== 'undefined' ? chrome.storage?.sync : undefined;
  if (!sync) {
    return {
      get: async () => ({}),
      set: async () => {},
    };
  }
  return {
    get: key => sync.get(key),
    set: items => sync.set(items),
  };
}

/** Settings from chrome.storage.sync (defaults when absent or unavailable). */
export async function loadSettings(storage: SettingsStorage = syncStorage()): Promise<Settings> {
  try {
    const data = await storage.get(STORAGE_KEY);
    return normalizeSettings(data[STORAGE_KEY]);
  } catch {
    return normalizeSettings(undefined);
  }
}

export type SettingsPatch = Partial<Omit<Settings, 'generator'>> & { generator?: Partial<GeneratorOptions> };

/** Merge a patch into the stored settings, persist to sync storage, return the result. */
export async function saveSettings(
  patch: SettingsPatch,
  storage: SettingsStorage = syncStorage(),
): Promise<Settings> {
  const current = await loadSettings(storage);
  const merged: Settings = {
    ...current,
    ...patch,
    generator: { ...current.generator, ...(patch.generator ?? {}) },
  };
  const normalized = normalizeSettings(merged);
  await storage.set({ [STORAGE_KEY]: normalized });
  return normalized;
}
