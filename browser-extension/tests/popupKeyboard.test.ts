// @vitest-environment jsdom

import { beforeAll, describe, expect, it, vi } from 'vitest';
import {
  entry,
  fakeBackground,
  installChrome,
  keydown,
  mountPopupDom,
  typeSearch,
  unlockedSession,
} from './popupHarness';

const alice = entry('uuid-alice', { username: 'alice@example.com' });
const bob = entry('uuid-bob', { username: 'bob@example.com', hasTotp: true });
const carol = entry('uuid-carol', { title: 'Other', username: 'carol@other.test', url: 'https://other.test/' });
const all = [alice, bob, carol];

let fake: ReturnType<typeof fakeBackground>;
let close: ReturnType<typeof vi.fn>;

function activeUuid(): string | undefined {
  return document.querySelector<HTMLElement>('.row[data-selected="true"]')?.dataset.uuid;
}

function search(): HTMLInputElement {
  return document.querySelector<HTMLInputElement>('#popup-search')!;
}

beforeAll(async () => {
  vi.resetModules();
  mountPopupDom();
  fake = fakeBackground({
    session: () => unlockedSession(),
    home: { site: 'example.com', forSite: all, favorites: [], recent: [] },
    search: needle =>
      all.filter(e => `${e.title} ${e.username}`.toLowerCase().includes(needle.toLowerCase())),
    secrets: uuid => ({ uuid, username: 'fixture-user', password: 'fixture-password', totp: '123456', totpPeriod: 30, totpRemaining: 21 }),
  });
  const installed = installChrome(fake);
  close = installed.close;
  await import('../src/popup/popup');
  await vi.waitFor(() => expect(document.querySelectorAll('.row')).toHaveLength(3));
});

describe('popup keyboard shortcuts', () => {
  it('debounces search and replaces home with the results list', async () => {
    typeSearch('a');
    typeSearch('al');
    typeSearch('ali');
    expect(fake.calls('search')).toHaveLength(0);
    await new Promise(resolve => setTimeout(resolve, 120));
    expect(fake.calls('search')).toEqual([{ type: 'search', query: 'ali', limit: 50 }]);
    await vi.waitFor(() => expect(document.querySelectorAll('.row')).toHaveLength(1));
    expect(document.querySelector('.section-title')).toBeNull();
    expect(activeUuid()).toBe('uuid-alice');
  });

  it('moves with arrows, wrapping at the ends', async () => {
    typeSearch('');
    await vi.waitFor(() => expect(document.querySelectorAll('.row')).toHaveLength(3));
    const box = search();
    keydown(box, { key: 'ArrowDown' });
    expect(activeUuid()).toBe('uuid-bob');
    keydown(box, { key: 'ArrowDown' });
    keydown(box, { key: 'ArrowDown' });
    expect(activeUuid()).toBe('uuid-alice');
    keydown(box, { key: 'ArrowUp' });
    expect(activeUuid()).toBe('uuid-carol');
    expect(document.activeElement).toBe(box);
  });

  it('opens the detail view with ArrowRight and with Space, Esc returns', async () => {
    const box = search();
    box.value = '';
    // Previous test left carol selected; ArrowDown wraps to alice.
    keydown(box, { key: 'ArrowDown' });
    expect(activeUuid()).toBe('uuid-alice');

    keydown(box, { key: 'ArrowRight' });
    await vi.waitFor(() => expect(document.querySelector<HTMLElement>('#popup-detail')?.hidden).toBe(false));
    expect(document.activeElement?.classList.contains('detail-back')).toBe(true);

    keydown(document.activeElement as HTMLElement, { key: 'Escape' });
    await vi.waitFor(() => expect(document.querySelector<HTMLElement>('#popup-detail')?.hidden).toBe(true));
    expect(document.activeElement).toBe(box);

    keydown(box, { key: ' ' });
    await vi.waitFor(() => expect(document.querySelector<HTMLElement>('#popup-detail')?.hidden).toBe(false));
    keydown(document.activeElement as HTMLElement, { key: 'Escape' });
    await vi.waitFor(() => expect(document.querySelector<HTMLElement>('#popup-detail')?.hidden).toBe(true));
  });

  it('copies password, username and code with Ctrl+C / Ctrl+B / Ctrl+T', async () => {
    const box = search();
    keydown(box, { key: 'ArrowDown' }); // bob (has TOTP)
    expect(activeUuid()).toBe('uuid-bob');
    keydown(box, { key: 'c', ctrlKey: true });
    await vi.waitFor(() =>
      expect(fake.calls('copy')).toContainEqual({ type: 'copy', uuid: 'uuid-bob', field: 'password' }),
    );
    await vi.waitFor(() =>
      expect(document.querySelector('#popup-toast')?.textContent).toBe('Password copied · clears in 30 s'),
    );
    keydown(box, { key: 'b', ctrlKey: true });
    await vi.waitFor(() =>
      expect(fake.calls('copy')).toContainEqual({ type: 'copy', uuid: 'uuid-bob', field: 'username' }),
    );
    keydown(box, { key: 't', ctrlKey: true });
    await vi.waitFor(() =>
      expect(fake.calls('copy')).toContainEqual({ type: 'copy', uuid: 'uuid-bob', field: 'totp' }),
    );
  });

  it('fills the selected row with Enter and closes', async () => {
    close.mockClear();
    keydown(search(), { key: 'Enter' });
    await vi.waitFor(() =>
      expect(fake.calls('fillTab')).toContainEqual({ type: 'fillTab', tabId: 7, uuid: 'uuid-bob', kind: 'login' }),
    );
    await vi.waitFor(() => expect(close).toHaveBeenCalled());
  });

  it('clears the query on first Escape and closes on the second', async () => {
    close.mockClear();
    const box = typeSearch('ali');
    await vi.waitFor(() => expect(document.querySelectorAll('.row')).toHaveLength(1));
    keydown(box, { key: 'Escape' });
    expect(box.value).toBe('');
    await vi.waitFor(() => expect(document.querySelectorAll('.row')).toHaveLength(3));
    expect(close).not.toHaveBeenCalled();
    keydown(box, { key: 'Escape' });
    expect(close).toHaveBeenCalledTimes(1);
  });

  it('focuses search with / from outside a field', () => {
    const box = search();
    box.blur();
    keydown(document.querySelector('#tab-vault')!, { key: '/' });
    expect(document.activeElement).toBe(box);
  });

  it('hides the copy toast after 1.6 s', async () => {
    keydown(search(), { key: 'c', ctrlKey: true });
    const toast = document.querySelector<HTMLElement>('#popup-toast')!;
    await vi.waitFor(() => expect(toast.hidden).toBe(false));
    await vi.waitFor(() => expect(toast.hidden).toBe(true), { timeout: 3000 });
  });

  it('arrows move the highlight without rebuilding the list', async () => {
    typeSearch('');
    await vi.waitFor(() => expect(document.querySelectorAll('.row')).toHaveLength(3));
    const before = [...document.querySelectorAll('.row')];
    keydown(search(), { key: 'ArrowDown' });
    const after = [...document.querySelectorAll('.row')];
    // Same row elements: only the old and new active rows changed.
    expect(after).toEqual(before);
    expect(after.filter(row => (row as HTMLElement).dataset.selected === 'true')).toHaveLength(1);
    expect(search().getAttribute('aria-activedescendant')).toBe(`popup-row-${after.findIndex(row =>
      (row as HTMLElement).dataset.selected === 'true')}`);
    keydown(search(), { key: 'ArrowUp' });
  });

  it('Ctrl+C with text selected in the search box copies that text, not a password', async () => {
    const box = search();
    box.value = 'alice';
    box.setSelectionRange(0, 5);
    const copies = fake.calls('copy').length;
    const event = new KeyboardEvent('keydown', { key: 'c', ctrlKey: true, bubbles: true, cancelable: true });
    box.dispatchEvent(event);
    expect(fake.calls('copy')).toHaveLength(copies);
    expect(event.defaultPrevented).toBe(false);
    box.value = '';
  });
});
