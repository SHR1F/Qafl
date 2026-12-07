import { describe, expect, it } from 'vitest';
import { ar, en, translate } from '../src/shared/i18n';
import type { MessageKey } from '../src/shared/i18n';

describe('English and Arabic translations', () => {
  const keys = Object.keys(en) as MessageKey[];

  it('provides the same keys in both languages', () => {
    expect(Object.keys(ar).sort()).toEqual([...keys].sort());
  });

  it('contains no empty translations', () => {
    for (const key of keys) {
      expect(en[key].trim(), 'English ' + key).not.toBe('');
      expect(ar[key].trim(), 'Arabic ' + key).not.toBe('');
    }
  });

  it('preserves every placeholder and interpolates dynamic values', () => {
    const placeholders = (value: string) => [...value.matchAll(/\{\w+\}/g)].map(match => match[0]).sort();
    for (const key of keys) expect(placeholders(ar[key]), key).toEqual(placeholders(en[key]));
    expect(translate('en', 'entropy', { bits: 112 })).toBe('112 bits of entropy');
    expect(translate('ar', 'removeSite', { site: 'https://example.test' })).toContain('https://example.test');
  });
});
