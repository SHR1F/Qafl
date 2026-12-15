// @vitest-environment jsdom

import { beforeAll, describe, expect, it, vi } from 'vitest';
import {
  entry,
  fakeBackground,
  installChrome,
  mountPopupDom,
  unlockedSession,
} from './popupHarness';

const alice = entry('uuid-alice', { title: 'Example', username: 'alice@example.com' });
const bob = entry('uuid-bob', { title: 'Example', username: 'bob@example.com', hasTotp: true });
const favourite = entry('uuid-fav', { title: 'Bank', username: 'alice@bank.test', url: 'https://bank.test/', favorite: true });

let fake: ReturnType<typeof fakeBackground>;

beforeAll(async () => {
  vi.resetModules();
  mountPopupDom();
  fake = fakeBackground({
    session: () => unlockedSession(),
    home: { site: 'example.com', forSite: [alice, bob], favorites: [favourite], recent: [] },
  });
  installChrome(fake);
  await import('../src/popup/popup');
  await vi.waitFor(() => expect(document.querySelectorAll('.row')).toHaveLength(3));
});

describe('popup home sections', () => {
  it('shows Suggestions for the site, Favorites, and hides the empty Recently used section', () => {
    const headings = [...document.querySelectorAll('.section-title')].map(h => h.textContent);
    expect(headings).toEqual(['Suggestions for example.com', 'Favorites']);
    expect(document.body.textContent).not.toContain('Recently used');
  });

  it('selects the first row and points aria-activedescendant at it, focused in search', () => {
    const search = document.querySelector<HTMLInputElement>('#popup-search')!;
    expect(document.activeElement).toBe(search);
    expect(search.getAttribute('aria-activedescendant')).toBe('popup-row-0');
    expect(document.querySelector('.row[data-selected="true"]')?.id).toBe('popup-row-0');
    expect(search.getAttribute('role')).toBe('combobox');
    expect(document.querySelector('#popup-list')?.getAttribute('role')).toBe('listbox');
  });

  it('gives every row action an accessible name and a code ring only on TOTP rows', () => {
    const rows = [...document.querySelectorAll<HTMLElement>('.row')];
    const labelled = rows.flatMap(r =>
      [...r.querySelectorAll('button')].map(b => b.getAttribute('aria-label')),
    );
    expect(labelled).toContain('Copy username');
    expect(labelled).toContain('Copy password');
    expect(labelled).toContain('Copy code');
    expect(rows[0].querySelector('svg.ring')).toBeNull();
    expect(rows[1].querySelector('svg.ring')).not.toBeNull();
    expect(rows[1].querySelector('.row-tile, .tile')?.textContent).toBeTruthy();
  });

  it('moves selection on row click', async () => {
    document.querySelectorAll<HTMLElement>('.row')[2].click();
    await vi.waitFor(() =>
      expect(document.querySelector<HTMLInputElement>('#popup-search')?.getAttribute('aria-activedescendant'))
        .toBe('popup-row-2'),
    );
  });
});

