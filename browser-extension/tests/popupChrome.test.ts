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
import { entry, fakeBackground, installChrome, mountPopupDom, typeSearch, unlockedSession } from './popupHarness';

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
  await vi.waitFor(() => expect(document.querySelectorAll('.row')).toHaveLength(1));
});

describe('popup header and two-pane chrome', () => {
  it('renders exactly one 20 px Qafl mark and omits segmented tabs, status dot and footer', () => {
    const marks = document.querySelectorAll('#popup-header svg.qafl-mark');
    expect(marks).toHaveLength(1);
    expect(marks[0].getAttribute('width')).toBe('20');
    expect(document.querySelector('#tab-vault')).toBeNull();
    expect(document.querySelector('#tab-generator')).toBeNull();
    expect(document.querySelector('#popup-status')).toBeNull();
    expect(document.querySelector('.status-dot')).toBeNull();
    expect(document.querySelector('#popup-footer')).toBeNull();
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

  it('exposes Password generator, New item and 3-dot overflow menu buttons in header', () => {
    expect(document.querySelector('#open-generator')?.getAttribute('aria-label')).toBe('Password generator');
    expect(document.querySelector('#new-item')?.getAttribute('aria-label')).toBe('New item');
    expect(document.querySelector('#header-menu-btn')?.getAttribute('aria-label')).toBe('More options');
  });

  it('"+ New item" opens the save form in the right pane and Esc closes it', async () => {
    document.querySelector<HTMLButtonElement>('#new-item')!.click();
    await vi.waitFor(() => expect(document.querySelector('#popup-detail .save-form')).toBeTruthy());
    expect(document.querySelector<HTMLInputElement>('.save-form input')!.value).toBe('example.com');
    document.dispatchEvent(new KeyboardEvent('keydown', { key: 'Escape', bubbles: true, cancelable: true }));
    await vi.waitFor(() => expect(document.querySelector('.save-form')).toBeNull());
  });

  it('overflow menu has Open Qafl, Settings and Lock Qafl and each performs its action', async () => {
    const trigger = document.querySelector<HTMLButtonElement>('#header-menu-btn')!;
    trigger.click();
    const menu = document.querySelector<HTMLElement>('#header-menu')!;
    expect(menu.hidden).toBe(false);
    const labels = [...menu.querySelectorAll<HTMLButtonElement>('[role="menuitem"]')].map(b => b.textContent);
    expect(labels).toEqual(['Open Qafl', 'Settings', 'Lock Qafl']);

    document.querySelector<HTMLButtonElement>('#menu-settings')!.click();
    expect(openOptionsPage).toHaveBeenCalledTimes(1);
    expect(menu.hidden).toBe(true);

    trigger.click();
    document.querySelector<HTMLButtonElement>('#menu-open-qafl')!.click();
    await vi.waitFor(() => expect(fake.calls('openInQafl')).toContainEqual({ type: 'openInQafl', uuid: 'uuid-alice' }));

    trigger.click();
    document.querySelector<HTMLButtonElement>('#menu-lock-qafl')!.click();
    await vi.waitFor(() => expect(fake.calls('lock')).toHaveLength(1));
    await vi.waitFor(() => expect(document.querySelector('#popup-toast')!.textContent).toBe('Vault locked'));
    expect(document.body.dataset.state).toBe('locked');
    expect(document.querySelector<HTMLElement>('#popup-state')?.hidden).toBe(false);
  });
});
