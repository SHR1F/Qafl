import { readFileSync } from 'node:fs';
import { describe, expect, it } from 'vitest';

// Every surface (popup, inline menu, save card, settings) draws its corners
// from the one scale in tokens.css, so they read as one product.
// The list of style sheets comes from the glob; their text is read from disk,
// because vitest hands CSS imports to tests as empty strings.
const files = Object.keys(import.meta.glob('../src/**/*.css'));
const sheets = Object.fromEntries(files.map(file => [file, readFileSync(new URL(file, import.meta.url), 'utf8')]));

describe('one design scale', () => {
  it('every corner comes from the scale', () => {
    expect(Object.keys(sheets).length).toBeGreaterThanOrEqual(6);
    expect(Object.values(sheets).every(css => css.length > 0)).toBe(true);
    const stray = Object.entries(sheets).flatMap(([file, css]) =>
      [...css.matchAll(/border-radius:\s*([^;}]+)/g)]
        .map(match => match[1].trim())
        .filter(value => !/^var\(--radius(-xs|-sm|-lg|-pill)?\)$/.test(value) && value !== '50%' && value !== '0')
        .map(value => `${file}: ${value}`));
    expect(stray).toEqual([]);
  });

  it('the scale is defined once, in tokens.css', () => {
    const tokens = Object.entries(sheets).find(([file]) => file.endsWith('shared/tokens.css'))![1];
    for (const name of ['--radius-xs', '--radius-sm', '--radius', '--radius-lg', '--text-xs', '--text-sm', '--text-md',
      '--text-heading', '--text-lg', '--control-h', '--control-h-lg', '--row-h']) {
      expect(tokens).toMatch(new RegExp(`${name}:\\s*\\d+px`));
    }
  });
});
