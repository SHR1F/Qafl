// @vitest-environment jsdom

import { afterEach, describe, expect, it, vi } from 'vitest';
import { resolveLanguage, watchLanguage } from '../src/shared/language';
import { languageOf, setUiLanguage } from '../src/content/ui/strings';

afterEach(() => vi.unstubAllGlobals());

describe('one language for every surface', () => {
  it('English and العربية are used as chosen; Automatic follows the browser', () => {
    expect(resolveLanguage('en', 'ar-EG')).toBe('en');
    expect(resolveLanguage('ar', 'en-US')).toBe('ar');
    expect(resolveLanguage('auto', 'ar-EG')).toBe('ar');
    expect(resolveLanguage('auto', 'en-GB')).toBe('en');
    expect(resolveLanguage(undefined, 'fr-FR')).toBe('en');
  });

  it('the page\'s language never decides the field icon, menu or save card', () => {
    // "Why is it always in Arabic?": an Arabic page used to switch the in-page UI to Arabic.
    document.documentElement.lang = 'ar';
    setUiLanguage(resolveLanguage('auto', 'en-US'));
    expect(languageOf(document)).toBe('en');
    document.documentElement.lang = 'en';
    setUiLanguage(resolveLanguage('ar', 'en-US'));
    expect(languageOf(document)).toBe('ar');
  });

  it('a change in Settings reaches every open surface with no reload', () => {
    let listener: ((changes: Record<string, { newValue?: unknown }>, area: string) => void) | undefined;
    vi.stubGlobal('chrome', {
      i18n: { getUILanguage: () => 'en-US' },
      storage: { onChanged: { addListener: (fn: typeof listener) => { listener = fn; }, removeListener: () => {} } },
    });
    const seen: string[] = [];
    watchLanguage(language => seen.push(language), 'en');
    listener!({ settings: { newValue: { language: 'ar' } } }, 'sync');
    listener!({ settings: { newValue: { language: 'ar', fieldIcon: false } } }, 'sync');
    listener!({ settings: { newValue: { language: 'auto' } } }, 'sync');
    listener!({ other: { newValue: 1 } }, 'sync');
    expect(seen).toEqual(['ar', 'en']);
  });
});
