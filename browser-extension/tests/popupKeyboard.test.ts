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

const alice = entry('uuid-alice', { title: 'Alice Site', username: 'alice@example.com' });
const bob = entry('uuid-bob', { title: 'Bob Site', username: 'bob@example.com', hasTotp: true });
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
    secrets: uuid => ({ uuid, totp: '123456', totpPeriod: 30, totpRemaining: 21 }),
  });
  const installed = installChrome(fake);
  close = installed.close;
  await import('../src/popup/popup');
  await vi.waitFor(() => expect(document.querySelectorAll('.row')).toHaveLength(3));
});

describe('popup keyboard shortcuts and live search', () => {
  it('debounces search by 60 ms and replaces home with the results list', async () => {
    typeSearch('a');
    typeSearch('al');
    typeSearch('ali');
    expect(fake.calls('search')).toHaveLength(0);
    await new Promise(resolve => setTimeout(resolve, 120));
    expect(fake.calls('search')).toEqual([{ type: 'search', query: 'ali', limit: 50 }]);
    await vi.waitFor(() => expect(document.querySelectorAll('.row')).toHaveLength(1));
    expect(document.querySelector('.section-title')).toBeNull();
    expect(activeUuid()).toBe('uuid-alice');
    expect(document.querySelector('#popup-detail .detail-title')?.textContent).toBe('Alice Site');
  });

  it('shows "No items match <query>" and "Create “<query>”" when search has no results', async () => {
    typeSearch('nonexistent');
    await new Promise(resolve => setTimeout(resolve, 120));
    await vi.waitFor(() => expect(document.querySelector('.no-results-text')).toBeTruthy());
    expect(document.querySelector('.no-results-text')?.textContent).toBe('No items match nonexistent');
    const createBtn = document.querySelector<HTMLButtonElement>('.create-query-btn')!;
    expect(createBtn.textContent).toBe('Create “nonexistent”');

    createBtn.click();
    await vi.waitFor(() => expect(document.querySelector('#save-form')).toBeTruthy());
    expect(document.querySelector<HTMLInputElement>('#save-title')?.value).toBe('nonexistent');
    keydown(document.activeElement as HTMLElement, { key: 'Escape' });
    await vi.waitFor(() => expect(document.querySelector('#save-form')).toBeNull());
  });

  it('Enter while the next results are on their way fills the item typed, not the old one', async () => {
    typeSearch('alice');
    await vi.waitFor(() => expect(activeUuid()).toBe('uuid-alice'));
    const before = fake.calls('fillTab').length;
    typeSearch('carol');
    keydown(search(), { key: 'Enter' });
    expect(fake.calls('fillTab')).toHaveLength(before);
    await vi.waitFor(() => expect(fake.calls('fillTab')).toHaveLength(before + 1));
    expect(fake.calls('fillTab')[before]).toMatchObject({ uuid: 'uuid-carol', kind: 'login' });
  });

  it('moves with arrows, wrapping at the ends and syncing the right pane', async () => {
    typeSearch('');
    await vi.waitFor(() => expect(document.querySelectorAll('.row')).toHaveLength(3));
    const box = search();
    keydown(box, { key: 'ArrowDown' });
    expect(activeUuid()).toBe('uuid-bob');
    expect(document.querySelector('#popup-detail .detail-title')?.textContent).toBe('Bob Site');
    keydown(box, { key: 'ArrowDown' });
    keydown(box, { key: 'ArrowDown' });
    expect(activeUuid()).toBe('uuid-alice');
    keydown(box, { key: 'ArrowUp' });
    expect(activeUuid()).toBe('uuid-carol');
    expect(document.activeElement).toBe(box);
  });

  it('moves focus to the detail pane with ArrowRight and back to the list with ArrowLeft', () => {
    const box = search();
    box.value = '';
    keydown(box, { key: 'ArrowDown' });
    expect(activeUuid()).toBe('uuid-alice');

    keydown(box, { key: 'ArrowRight' });
    expect(document.activeElement?.classList.contains('detail-fill')).toBe(true);

    keydown(document.activeElement as HTMLElement, { key: 'ArrowLeft' });
    expect(document.activeElement?.id).toBe('popup-row-0');
  });

  it('copies password, username and code with Ctrl/Cmd+C, Ctrl+B and Ctrl+T', async () => {
    const box = search();
    box.focus();
    keydown(box, { key: 'ArrowDown' }); // bob (has TOTP)
    expect(activeUuid()).toBe('uuid-bob');
    keydown(box, { key: 'c', ctrlKey: true });
    await vi.waitFor(() =>
      expect(fake.calls('copy')).toContainEqual({ type: 'copy', uuid: 'uuid-bob', field: 'password' }),
    );
    await vi.waitFor(() =>
      expect(document.querySelector('#popup-toast')?.textContent).toBe('Copied · clears in 30s'),
    );

    const beforeMeta = fake.calls('copy').length;
    keydown(box, { key: 'c', metaKey: true });
    await vi.waitFor(() => expect(fake.calls('copy').length).toBeGreaterThan(beforeMeta));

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
    await new Promise(resolve => setTimeout(resolve, 120));
    await vi.waitFor(() => expect(document.querySelectorAll('.row')).toHaveLength(1));
    keydown(box, { key: 'Escape' });
    expect(box.value).toBe('');
    await vi.waitFor(() => expect(document.querySelectorAll('.row')).toHaveLength(3));
    expect(close).not.toHaveBeenCalled();
    keydown(box, { key: 'Escape' });
    expect(close).toHaveBeenCalledTimes(1);
  });

  it('focuses search with / from outside an editable field', () => {
    const box = search();
    box.blur();
    keydown(document.querySelector('#open-generator')!, { key: '/' });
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
    expect(after).toEqual(before);
    expect(after.filter(row => (row as HTMLElement).dataset.selected === 'true')).toHaveLength(1);
    expect(search().getAttribute('aria-activedescendant')).toBe(
      `popup-row-${after.findIndex(row => (row as HTMLElement).dataset.selected === 'true')}`,
    );
    keydown(search(), { key: 'ArrowUp' });
  });

  it('Ctrl+C with text selected in the search box copies that text, not a password', () => {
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
