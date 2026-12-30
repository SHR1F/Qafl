// @vitest-environment jsdom

declare global {
  interface ImportMeta {
    glob<T>(pattern: string | string[], options?: { query?: string; import?: string; eager?: boolean }): Record<string, T>;
  }
}

import { readFileSync } from 'node:fs';
import { describe, expect, it } from 'vitest';
import { crest, liveMark, setMarkState } from '../src/shared/ui';

const artwork = import.meta.glob<string>('../../docs/design/qafl-logo/qafl-app*.svg', {
  query: '?raw', import: 'default', eager: true,
});
const file = (name: string): string => artwork[`../../docs/design/qafl-logo/${name}.svg`] ?? '';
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

  const matches = (name: string, size: number, state: 'open' | 'locked') => {
    expect(file(name)).toContain('<svg');
    const parsed = new DOMParser().parseFromString(file(name), 'image/svg+xml').documentElement;
    const drawn = crest(size, state);
    expect(drawn.getAttribute('viewBox')).toBe(parsed.getAttribute('viewBox'));
    expect(normal(shapes(drawn)), `crest(${size}, ${state})`).toEqual(normal(shapes(parsed)));
  };

  it('draws the small artwork at 24 px or less (field icon, popup, save card)', () => {
    for (const size of [16, 20, 24]) {
      matches('qafl-app-small', size, 'open');
      matches('qafl-app-locked-small', size, 'locked');
    }
  });

  it('draws the master artwork above 24 px (options header and larger marks)', () => {
    for (const size of [25, 32, 48]) {
      matches('qafl-app', size, 'open');
      matches('qafl-app-locked', size, 'locked');
    }
  });

  it('the logo that moves is the same artwork: its ring, bowl, dots and bolt sit where the file puts them', () => {
    const places = (svg: Element) => [...svg.querySelectorAll('circle, path')].map(node =>
      ['cx', 'cy', 'r', 'd'].map(key => node.getAttribute(key) ?? '').join(' '));
    for (const size of [16, 24, 32, 48]) {
      const live = liveMark(size, 'locked');
      const still = new Set(places(live));
      for (const state of ['open', 'locked'] as const) {
        const drawn = crest(size, state);
        for (const place of places(drawn)) expect(still.has(place), `${state} ${size}: ${place}`).toBe(true);
        if (state === 'open') continue;
        const bolt = live.querySelector('.bolt-bar');
        const bars = [...drawn.querySelectorAll('rect')].map(rect => rect.getAttribute('x'));
        expect(bars).toContain(bolt?.getAttribute('x'));
      }
      expect(live.dataset.state).toBe('locked');
      setMarkState(live, 'open');
      expect(live.dataset.state).toBe('open');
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
