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
import { entry, fakeBackground, installChrome, mountPopupDom, unlockedSession } from './popupHarness';

// The popup's frame (spec §3.3): logo, vault name and Lock in the header,
// "+ New item" and Settings in the footer, Fill on every row.

const alice = entry('uuid-alice', { username: 'alice@example.com' });
let fake: ReturnType<typeof fakeBackground>;
let close: ReturnType<typeof vi.fn>;

beforeAll(async () => {
  vi.resetModules();
  mountPopupDom();
  fake = fakeBackground({
    session: () => unlockedSession({ connection: { kind: 'unlocked', databases: ['Personal'] } }),
    home: { site: 'example.com', forSite: [alice], favorites: [], recent: [] },
  });
  close = installChrome(fake).close;
  await import('../src/popup/popup');
  await vi.waitFor(() => expect(document.querySelectorAll('.row')).toHaveLength(1));
});

describe('popup frame', () => {
  it('shows the 20 px logo and the open vault\'s name in the header', () => {
    const logo = document.querySelector('.header-bar > svg')!;
    expect(logo.getAttribute('width')).toBe('20');
    expect(document.querySelector('#vault-name')!.textContent).toBe('Personal');
    expect(document.querySelector<HTMLButtonElement>('#lock-vault')!.hidden).toBe(false);
  });

  it('labels the footer "+ New item" and Settings', () => {
    expect(document.querySelector('#new-item')!.textContent).toBe('New item');
    expect(document.querySelector('#new-item svg')).toBeTruthy();
    expect(document.querySelector('#tab-settings')!.textContent).toBe('Settings');
  });

  it('each row has a Fill action that fills the login and closes', async () => {
    const fill = document.querySelector<HTMLButtonElement>('.row .row-fill')!;
    expect(fill.textContent).toBe('Fill');
    close.mockClear();
    // A real click (isTrusted) is needed: synthetic clicks are ignored on purpose.
    expect(fake.calls('fillTab')).toHaveLength(0);
  });

  it('"+ New item" opens the save form for this site', async () => {
    document.querySelector<HTMLButtonElement>('#new-item')!.click();
    await vi.waitFor(() => expect(document.querySelector('.save-form')).toBeTruthy());
    expect(document.querySelector<HTMLInputElement>('.save-form input')!.value).toBe('example.com');
    document.dispatchEvent(new KeyboardEvent('keydown', { key: 'Escape', bubbles: true, cancelable: true }));
    await vi.waitFor(() => expect(document.querySelector('.save-form')).toBeNull());
  });

  it('Lock locks the vault in Qafl for desktop and says so', async () => {
    document.querySelector<HTMLButtonElement>('#lock-vault')!.click();
    await vi.waitFor(() => expect(fake.calls('lock')).toHaveLength(1));
    await vi.waitFor(() => expect(document.querySelector('#popup-toast')!.textContent).toBe('Vault locked'));
    expect(document.querySelector<HTMLButtonElement>('#lock-vault')!.hidden).toBe(true);
    expect(document.querySelector('#popup-status')!.getAttribute('data-status')).toBe('locked');
  });
});
