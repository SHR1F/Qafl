// @vitest-environment jsdom
// Copyright (C) 2026 Qafl contributors
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program.  If not, see <http://www.gnu.org/licenses/>.

import { beforeAll, describe, expect, it, vi } from 'vitest';
import {
  entry, fakeBackground, installChrome, mountPopupDom, typeSearch, unlockedSession, said,
} from './popupHarness';

const alice = entry('uuid-alice', { username: 'alice@example.com' });
let fake: ReturnType<typeof fakeBackground>;
let openOptionsPage: ReturnType<typeof vi.fn>;

beforeAll(async () => {
  vi.resetModules();
  mountPopupDom();
  fake = fakeBackground({
    session: () => unlockedSession({ connection: { kind: 'unlocked', databases: ['Personal'] } }),
    home: { site: 'example.com', forSite: [alice], favorites: [], recent: [] },
  });
  openOptionsPage = installChrome(fake).openOptionsPage;
  await import('../src/popup/popup');
  await vi.waitFor(() => expect(document.querySelector('.site-card')).toBeTruthy());
});

describe('popup header', () => {
  it('is the live logo, the vault\'s name and three quiet buttons', () => {
    const marks = document.querySelectorAll<SVGSVGElement>('#popup-header svg.live-mark');
    expect(marks).toHaveLength(1);
    expect(marks[0]!.dataset.state).toBe('open');
    expect(document.querySelector('#vault-name')?.textContent).toBe('Personal');
    expect(document.querySelector('#popup-mark')?.getAttribute('aria-label')).toBe('Lock the vault now');
    expect([...document.querySelectorAll('.header-actions button')].map(b => b.getAttribute('aria-label')))
      .toEqual(['Make a password', 'New login', 'Settings']);
    expect(document.querySelector('[role="menu"], .status-dot, #popup-footer')).toBeNull();
  });

  it('hides the / keycap while typing in search and restores it when cleared', () => {
    const kbd = document.querySelector<HTMLElement>('#search-kbd')!;
    expect(kbd.textContent).toBe('/');
    expect(kbd.hidden).toBe(false);

    typeSearch('git');
    expect(kbd.hidden).toBe(true);

    typeSearch('');
    expect(kbd.hidden).toBe(false);
  });

  it('+ opens a new login for this site, and Esc goes back', async () => {
    document.querySelector<HTMLButtonElement>('#new-item')!.click();
    expect(document.querySelector('#popup-detail #save-form')).toBeTruthy();
    expect(document.querySelector<HTMLElement>('#popup-list-pane')?.hidden).toBe(true);
    expect(document.querySelector<HTMLInputElement>('#save-url')!.value).toBe('https://example.com/sign-in');
    document.activeElement!.dispatchEvent(new KeyboardEvent('keydown', { key: 'Escape', bubbles: true, cancelable: true }));
    expect(document.querySelector('#save-form')).toBeNull();
    expect(document.querySelector('.site-card')).toBeTruthy();
  });

  it('settings open from their button, and the vault\'s name leads back to the start', async () => {
    document.querySelector<HTMLButtonElement>('#open-settings')!.click();
    expect(openOptionsPage).toHaveBeenCalledTimes(1);
    document.querySelector<HTMLButtonElement>('#new-item')!.click();
    expect(document.querySelector('#save-form')).toBeTruthy();
    document.querySelector<HTMLButtonElement>('#vault-name')!.click();
    expect(document.querySelector('#save-form')).toBeNull();
    expect(document.querySelector('.site-card')).toBeTruthy();
  });

  it('the logo locks: the door covers at once, before the app answers, and nothing of the vault stays behind it', async () => {
    document.querySelector<HTMLButtonElement>('#popup-mark')!.click();
    expect(document.querySelector<HTMLElement>('#popup-state')?.hidden).toBe(false);
    expect(document.querySelector<HTMLElement>('#popup-shell')?.hidden).toBe(true);
    expect(document.body.dataset.state).toBe('locked');
    expect(document.body.textContent).not.toContain('alice@example.com');
    await vi.waitFor(() => expect(fake.calls('lock')).toHaveLength(1));
    await vi.waitFor(() => expect(document.querySelector('.state-title')?.textContent).toBe('Your vault is locked'));
  });

  it('comes back with a word when the app could not lock', async () => {
    fake.dispatch(unlockedSession());
    await vi.waitFor(() => expect(document.querySelector('.site-card')).toBeTruthy());
    const answer = fake.sendMessage.getMockImplementation()!;
    fake.sendMessage.mockImplementation(async (message: { type: string }) =>
      (message.type === 'lock' ? { ok: false, error: 'no' } : answer(message)));
    document.querySelector<HTMLButtonElement>('#popup-mark')!.click();
    expect(document.body.dataset.state).toBe('locked');
    await vi.waitFor(() => expect(said()).toBe('Not locked. Lock it in the Qafl app.'));
    expect(document.body.dataset.state).toBe('unlocked');
    expect(document.querySelector('.site-card')).toBeTruthy();
    fake.sendMessage.mockImplementation(answer);
  });
});
