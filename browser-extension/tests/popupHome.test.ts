// @vitest-environment jsdom

import { beforeAll, describe, expect, it, vi } from 'vitest';
import {
  entry, fakeBackground, installChrome, mountPopupDom, unlockedSession, selectedUuid, said,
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
  await vi.waitFor(() => expect(document.querySelectorAll('.row')).toHaveLength(2));
});

describe('the small popup on a site with a saved login', () => {
  it('leads with this page\'s login: who it is, one green button, and its values to copy', () => {
    expect(document.body.dataset.layout).toBe('small');
    const card = document.querySelector<HTMLElement>('.site-card')!;
    expect(card.dataset.uuid).toBe('uuid-alice');
    expect(card.querySelector('.site-card-title')?.textContent).toBe('Example');
    expect(card.querySelector('.site-card-account')?.textContent).toBe('alice@example.com');
    expect(document.querySelectorAll('#popup-shell button.primary')).toHaveLength(1);
    expect(card.querySelector('#site-fill')?.textContent).toBe('Fill this page');
    expect([...card.querySelectorAll('.site-copy')].map(button => button.textContent)).toEqual(['Username', 'Password']);
  });

  it('lists the site\'s other login, then the vault, each under its own words', () => {
    const headings = [...document.querySelectorAll('.section-title')].map(h => h.textContent);
    expect(headings).toEqual(['Other accounts here', 'Favorites']);
    expect(document.querySelector('#site-options')?.textContent).toBe('Options for example.com');
    expect(document.querySelector('#all-items')?.textContent).toBe('All items');
  });

  it('starts with the search focused and this page\'s login chosen', () => {
    const search = document.querySelector<HTMLInputElement>('#popup-search')!;
    expect(document.activeElement).toBe(search);
    expect(search.getAttribute('role')).toBe('combobox');
    expect(selectedUuid()).toBe('uuid-alice');
    expect(document.querySelector('#enter-hint')?.textContent).toBe('Enter fills Example');
    for (const id of search.getAttribute('aria-controls')!.split(' ')) {
      expect(document.getElementById(id)?.getAttribute('role')).toBe('listbox');
    }
  });

  it('says what Enter does with each row: fill here, or open its own site', () => {
    const rows = [...document.querySelectorAll<HTMLElement>('.row')];
    expect(rows.map(row => row.querySelector('.row-hint')?.textContent)).toEqual(['Fill↵', 'Open↵']);
    expect(rows[1]!.querySelector('.site-tile')?.textContent).toBe('B');
    expect(rows[1]!.querySelector('.row-username')?.textContent).toBe('alice@bank.test');
  });

  it('copies from the card, and the logo says it and counts down', async () => {
    document.querySelector<HTMLButtonElement>('[data-copy="password"]')!.click();
    await vi.waitFor(() => expect(said()).toBe('Password copied, clears in 30 seconds'));
    expect(document.querySelector('#island-count')?.textContent).toBe('30');
    expect(document.querySelector<HTMLElement>('#island')?.dataset.says).toBe('info');
    expect(document.querySelector<HTMLElement>('[data-copy="password"] .copy-badge')?.dataset.copied).toBe('true');
  });

  it('a row opens its details in the wide popup, and back returns to the small one', async () => {
    document.querySelectorAll<HTMLElement>('.row')[1]!.click();
    expect(document.body.dataset.layout).toBe('wide');
    expect(document.querySelector('#popup-detail .detail-title')?.textContent).toBe('Bank');
    expect(document.querySelector('#popup-detail .detail-host')?.textContent).toBe('bank.test');
    expect(document.querySelector('#popup-search')?.getAttribute('aria-activedescendant')).toBe('popup-row-2');
    // The whole list is asked for behind it; the open item stays open.
    await vi.waitFor(() => expect(fake.calls('search')).toContainEqual({ type: 'search', query: '', limit: 50 }));
    expect(selectedUuid()).toBe(document.querySelectorAll<HTMLElement>('.row')[2]!.dataset.uuid);
    document.querySelector<HTMLButtonElement>('#popup-back')!.click();
    expect(document.body.dataset.layout).toBe('small');
    expect(selectedUuid()).toBe('uuid-alice');
  });
});

describe('the small popup elsewhere', () => {
  const open = async (home: unknown) => {
    vi.resetModules();
    mountPopupDom();
    const background = fakeBackground({ session: () => unlockedSession(), home });
    installChrome(background);
    await import('../src/popup/popup');
    await vi.waitFor(() => expect(document.body.dataset.state).toBe('unlocked'));
    return background;
  };

  it('off the web: what was used lately, with no word about a site', async () => {
    await open({ forSite: [], favorites: [], recent: [favourite], total: 28 });
    expect(document.querySelector('.site-card, .note, #site-options')).toBeNull();
    expect([...document.querySelectorAll('.section-title')].map(h => h.textContent)).toEqual(['Used lately']);
    expect(document.querySelector<HTMLInputElement>('#popup-search')?.placeholder).toBe('Search all 28 items');
    expect(document.querySelector('#all-items .line-count')?.textContent).toBe('28');
  });

  it('an empty vault says how to fill it and offers nothing to search', async () => {
    await open({ forSite: [], favorites: [], recent: [], total: 0 });
    expect(document.querySelector('.empty-state h2')?.textContent).toBe('Your vault is empty');
    expect(document.querySelector<HTMLElement>('#search-row')?.hidden).toBe(true);
  });
});

describe('the popup over an address that dresses up as a saved one', () => {
  it('warns in place of "Nothing saved", leads to the real site, and takes "This is right" for an answer', async () => {
    vi.resetModules();
    mountPopupDom();
    const background = fakeBackground({
      session: () => unlockedSession(), home: { site: 'lumen-support.help', forSite: [], favorites: [], recent: [favourite] },
    });
    const answer = background.sendMessage.getMockImplementation()!;
    background.sendMessage.mockImplementation(async (message: { type: string }) => (message.type === 'lookAlike'
      ? { ok: true, value: { uuid: 'uuid-lumen', title: 'Lumen Bank', site: 'lumen.example' } } : answer(message)));
    installChrome(background);
    await import('../src/popup/popup');
    await vi.waitFor(() => expect(document.querySelector('.look-alike')).not.toBeNull());
    const alarm = document.querySelector('.look-alike')!;
    expect(alarm.querySelector('.note-title')?.textContent).toBe('This is not Lumen Bank');
    expect(alarm.querySelector('p')?.textContent)
      .toBe('This page is lumen-support.help. Your login is for lumen.example, so Qafl does not offer it here.');
    expect(document.querySelectorAll('#popup-shell button.primary')).toHaveLength(1);
    document.querySelector<HTMLButtonElement>('#open-real')!.click();
    expect(background.calls('openAndFill')).toEqual([{ type: 'openAndFill', uuid: 'uuid-lumen' }]);
    document.querySelector<HTMLButtonElement>('#site-is-right')!.click();
    expect(background.calls('siteIsRight')).toHaveLength(1);
    expect(document.querySelector('.look-alike')).toBeNull();
    expect(document.querySelector('#add-login')).not.toBeNull();
  });
});
