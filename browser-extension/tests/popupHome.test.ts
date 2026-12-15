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

describe('popup home two-pane layout', () => {
  it('shows Suggestions for the site and All items below it', () => {
    const headings = [...document.querySelectorAll('.section-title')].map(h => h.textContent);
    expect(headings).toEqual(['Suggestions for example.com', 'All items']);
  });

  it('selects the first suggestion on open, focuses search, and renders its detail in the right pane', () => {
    const search = document.querySelector<HTMLInputElement>('#popup-search')!;
    expect(document.activeElement).toBe(search);
    expect(search.getAttribute('aria-activedescendant')).toBe('popup-row-0');
    expect(document.querySelector('.row[data-selected="true"]')?.id).toBe('popup-row-0');
    expect(search.getAttribute('role')).toBe('combobox');
    expect(document.querySelector('#popup-list')?.getAttribute('role')).toBe('listbox');
    expect(document.querySelector('#popup-detail .detail-title')?.textContent).toBe('Example');
    expect(document.querySelector('#popup-detail [data-field="username"]')?.textContent).toContain('alice@example.com');
  });

  it('renders clean rows with deterministic host tiles, title and username only', () => {
    const rows = [...document.querySelectorAll<HTMLElement>('.row')];
    expect(rows[0].querySelector('.site-tile-sm')?.textContent).toBe('E');
    expect(rows[0].querySelector('.row-title')?.textContent).toBe('Example');
    expect(rows[0].querySelector('.row-username')?.textContent).toBe('alice@example.com');
    expect(rows[2].querySelector('.site-tile-sm')?.textContent).toBe('B');
    expect(rows[2].querySelector('.row-username')?.textContent).toBe('alice@bank.test');
  });

  it('moves selection on row click and updates the right pane detail immediately', async () => {
    document.querySelectorAll<HTMLElement>('.row')[2].click();
    await vi.waitFor(() =>
      expect(document.querySelector<HTMLInputElement>('#popup-search')?.getAttribute('aria-activedescendant'))
        .toBe('popup-row-2'),
    );
    expect(document.querySelector('#popup-detail .detail-title')?.textContent).toBe('Bank');
    expect(document.querySelector('#popup-detail .detail-host')?.textContent).toBe('bank.test');
  });
});
