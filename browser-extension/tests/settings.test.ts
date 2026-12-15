import { describe, expect, it } from 'vitest';
import { DEFAULT_SETTINGS, loadSettings, normalizeSettings, saveSettings } from '../src/shared/settings';
import type { SettingsStorage } from '../src/shared/settings';

function fakeStorage(initial: Record<string, unknown> = {}): SettingsStorage & { data: Map<string, unknown> } {
  const data = new Map(Object.entries(initial));
  return {
    data,
    get: async key => ({ [key]: data.get(key) }),
    set: async items => {
      for (const [key, value] of Object.entries(items)) data.set(key, value);
    },
  };
}

describe('settings', () => {
  it('defaults: icons and menu on, offer to save, sign in automatically, clear clipboard after 30 s, generator length 20', async () => {
    const settings = await loadSettings(fakeStorage());
    expect(settings).toEqual({
      language: 'auto',
      fieldIcon: true,
      openMenuOnFocus: true,
      offerToSave: true,
      autoSignIn: true,
      fieldIconOffSites: [],
      neverSaveSites: [],
      autoSignInOffSites: [],
      clipboardClearSeconds: 30,
      generator: {
        mode: 'password', length: 20, letters: true, digits: true, symbols: true,
        avoidLookAlikes: true, words: 4, separator: '-', capitalize: false,
      },
    });
    expect(settings).toEqual(DEFAULT_SETTINGS);
  });

  it('normalizes garbage to defaults', () => {
    expect(normalizeSettings(undefined)).toEqual(DEFAULT_SETTINGS);
    expect(normalizeSettings('nope')).toEqual(DEFAULT_SETTINGS);
    expect(normalizeSettings({ fieldIcon: 'yes', neverSaveSites: 'x' })).toEqual(DEFAULT_SETTINGS);
  });

  it('clamps generator ranges and validates its fields', () => {
    const settings = normalizeSettings({
      generator: { mode: 'passphrase', length: 999, words: 99, separator: 3, letters: 'x' },
    });
    expect(settings.generator).toMatchObject({ mode: 'passphrase', length: 64, words: 10, separator: '-' });
    expect(normalizeSettings({ generator: { length: 1, words: 1 } }).generator).toMatchObject({
      length: 8, words: 3,
    });
  });

  it('cleans site lists (trim, lowercase, dedupe, strings only)', () => {
    const settings = normalizeSettings({
      neverSaveSites: [' Example.COM ', 'example.com', 42, '', 'bank.example'],
    });
    expect(settings.neverSaveSites).toEqual(['example.com', 'bank.example']);
  });

  it('saves patches merged over the stored settings', async () => {
    const storage = fakeStorage();
    await saveSettings({ fieldIcon: false, generator: { length: 32 } }, storage);
    const loaded = await loadSettings(storage);
    expect(loaded.fieldIcon).toBe(false);
    expect(loaded.openMenuOnFocus).toBe(true);
    expect(loaded.generator.length).toBe(32);
    expect(loaded.generator.mode).toBe('password');
    expect(storage.data.get('settings')).toEqual(loaded);
  });

  it('clear clipboard after: 10, 30 or 60 seconds, or never; anything else falls back to 30', async () => {
    expect((await loadSettings(fakeStorage({ settings: { clipboardClearSeconds: 10 } }))).clipboardClearSeconds).toBe(10);
    expect((await loadSettings(fakeStorage({ settings: { clipboardClearSeconds: 0 } }))).clipboardClearSeconds).toBe(0);
    expect((await loadSettings(fakeStorage({ settings: { clipboardClearSeconds: 45 } }))).clipboardClearSeconds).toBe(30);
    expect((await loadSettings(fakeStorage({ settings: { clipboardClearSeconds: '60' } }))).clipboardClearSeconds).toBe(30);
  });
});

