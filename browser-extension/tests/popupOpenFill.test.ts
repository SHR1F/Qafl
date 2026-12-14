// @vitest-environment jsdom

import { beforeAll, beforeEach, describe, expect, it, vi } from 'vitest';
import { entry, fakeBackground, installChrome, keydown, mountPopupDom, unlockedSession } from './popupHarness';

// Before this change, Enter on a login for another site asked the current
// tab to fill it, which could never work, and showed "couldn't fill".
const alice = entry('uuid-alice', { username: 'alice@example.com' });
const carol = entry('uuid-carol', { title: 'Mail', username: 'carol@other.test', url: 'https://mail.other.test/', favorite: true });

let fake: ReturnType<typeof fakeBackground>;

function search(): HTMLInputElement {
  return document.querySelector<HTMLInputElement>('#popup-search')!;
}

function select(uuid: string): void {
  for (let i = 0; i < 4; i += 1) {
    if (document.querySelector<HTMLElement>('.row[data-selected="true"]')?.dataset.uuid === uuid) return;
    keydown(search(), { key: 'ArrowDown' });
  }
  throw new Error('row not found: ' + uuid);
}

beforeAll(async () => {
  vi.resetModules();
  mountPopupDom();
  fake = fakeBackground({
    session: () => unlockedSession(),
    home: { site: 'example.com', forSite: [alice], favorites: [carol], recent: [] },
    secrets: uuid => ({ uuid, username: 'fixture-user', password: 'fixture-password' }),
  });
  installChrome(fake);
  await import('../src/popup/popup');
  await vi.waitFor(() => expect(document.querySelectorAll('.row')).toHaveLength(2));
});

let mark = 0;
beforeEach(() => {
  mark = fake.sendMessage.mock.calls.length;
});

/** The requests of one type sent since the test started. */
function sent(type: string): Record<string, unknown>[] {
  return fake.sendMessage.mock.calls.slice(mark).map(([m]) => m as Record<string, unknown>).filter(m => m.type === type);
}

describe('popup: Open and fill', () => {
  it('Enter on this site\'s login fills the current tab', () => {
    select('uuid-alice');
    keydown(search(), { key: 'Enter' });
    expect(sent('fillTab')).toEqual([expect.objectContaining({ uuid: 'uuid-alice', kind: 'login' })]);
    expect(sent('openAndFill')).toHaveLength(0);
  });

  it('Enter on a login for another site opens that site and signs in there', () => {
    select('uuid-carol');
    keydown(search(), { key: 'Enter' });
    expect(sent('openAndFill')).toEqual([{ type: 'openAndFill', uuid: 'uuid-carol' }]);
    expect(sent('fillTab')).toHaveLength(0);
  });

  it('Shift+Enter always opens the login\'s site', () => {
    select('uuid-alice');
    keydown(search(), { key: 'Enter', shiftKey: true });
    expect(sent('openAndFill')).toEqual([{ type: 'openAndFill', uuid: 'uuid-alice' }]);
  });

  it('the detail view names the action: Fill here, Open and fill elsewhere', async () => {
    select('uuid-carol');
    keydown(search(), { key: 'ArrowRight' });
    await vi.waitFor(() => expect(document.querySelector('.detail-fill')).not.toBeNull());
    expect(document.querySelector('.detail-fill')!.textContent).toBe('Open and fill');
    document.querySelector<HTMLButtonElement>('.detail-fill')!.click();
    expect(sent('openAndFill')).toEqual([{ type: 'openAndFill', uuid: 'uuid-carol' }]);
  });
});
