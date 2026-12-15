// @vitest-environment jsdom

declare global {
  interface ImportMeta {
    glob<T>(pattern: string | string[], options?: { query?: string; import?: string; eager?: boolean }): Record<string, T>;
  }
}

import { readFileSync } from 'node:fs';
import { describe, expect, it } from 'vitest';
import { crest } from '../src/shared/ui';

const master = Object.values(import.meta.glob<string>('../../docs/design/qafl-logo/qafl-app.svg', {
  query: '?raw', import: 'default', eager: true,
}))[0] ?? '';
const small = Object.values(import.meta.glob<string>('../../docs/design/qafl-logo/qafl-app-small.svg', {
  query: '?raw', import: 'default', eager: true,
}))[0] ?? '';
// vitest hands CSS imports to tests as empty strings, so style sheets are read from disk.
const sources = {
  ...import.meta.glob<string>(['../src/**/*.ts', '../src/**/*.html'], { query: '?raw', import: 'default', eager: true }),
  ...Object.fromEntries(Object.keys(import.meta.glob('../src/**/*.css'))
    .map(file => [file, readFileSync(new URL(file, import.meta.url), 'utf8')])),
};

function shapes(svg: Element): string[] {
  return [...svg.querySelectorAll('rect, circle, path, g')].map(node =>
    node.tagName.toLowerCase() + ' ' + [...node.attributes]
      .filter(attribute => attribute.name !== 'xmlns')
      .map(attribute => `${attribute.name}=${attribute.value}`).sort().join(' '));
}

describe('the real Qafl logo in the extension', () => {
  const normal = (list: string[]) => list.map(line => line.toLowerCase());

  it('draws qafl-app-small.svg at 24 px or less (field icon, popup, save card)', () => {
    expect(small).toContain('<svg');
    const parsed = new DOMParser().parseFromString(small, 'image/svg+xml').documentElement;
    for (const size of [16, 20, 24]) {
      const drawn = crest(size);
      expect(drawn.getAttribute('viewBox')).toBe(parsed.getAttribute('viewBox'));
      expect(normal(shapes(drawn)), `crest(${size})`).toEqual(normal(shapes(parsed)));
    }
  });

  it('draws qafl-app.svg above 24 px (options header and larger marks)', () => {
    expect(master).toContain('<svg');
    const parsed = new DOMParser().parseFromString(master, 'image/svg+xml').documentElement;
    for (const size of [25, 32, 48]) {
      const drawn = crest(size);
      expect(drawn.getAttribute('viewBox')).toBe(parsed.getAttribute('viewBox'));
      expect(normal(shapes(drawn)), `crest(${size})`).toEqual(normal(shapes(parsed)));
    }
  });

  it('no extension UI draws the letter ق in a font as a logo', () => {
    const offenders: string[] = [];
    for (const [path, raw] of Object.entries(sources)) {
      // Translation tables are words, not logos.
      if (/\/(strings|i18n)\.ts$/.test(path)) continue;
      const code = raw.replace(/\/\/.*$|\/\*[\s\S]*?\*\//gm, '');
      if (/(['"`])ق\1|>\s*ق\s*<|content:\s*['"]ق['"]|textContent\s*=\s*['"`]ق/.test(code)) offenders.push(path);
    }
    expect(offenders).toEqual([]);
    expect(Object.keys(sources).length).toBeGreaterThan(30);
  });
});
