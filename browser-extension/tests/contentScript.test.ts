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

import { afterAll, beforeAll, describe, expect, it, vi } from 'vitest';
import type { BackgroundEvent } from '../src/shared/contract';

const EXT = 'chrome-extension://fixture';
type Listener = (message: BackgroundEvent, sender: { id: string }, reply: (value: unknown) => void) => unknown;

const shadows = new WeakMap<Element, ShadowRoot>();
let stored: Record<string, unknown> = {};
let onMessage: Listener | undefined;
let onStorage: ((changes: Record<string, unknown>, area: string) => void) | undefined;
let loginCount: { count: number; unavailable?: boolean } = { count: 0, unavailable: true };

const settle = async () => {
  for (let index = 0; index < 5; index++) await new Promise(resolve => setTimeout(resolve, 5));
};
const icons = () => [...document.querySelectorAll<HTMLElement>('[data-qafl-field-icon]')];
const mark = (icon: HTMLElement) => shadows.get(icon)?.querySelector<SVGSVGElement>('.live-mark');
const tell = (message: unknown) => onMessage?.(message as BackgroundEvent, { id: 'fixture' }, () => {});
const session = (kind: 'locked' | 'unlocked') => tell({
  type: 'sessionChanged',
  session: { connection: kind === 'locked' ? { kind } : { kind, databases: ['Personal'] }, protocol: 2, compatibility: 'ok' },
});

/** The page script itself, on a page that changes a saved password. */
describe('page script', () => {
  beforeAll(async () => {
    const attach = Element.prototype.attachShadow;
    vi.spyOn(Element.prototype, 'attachShadow').mockImplementation(function (this: Element, init: ShadowRootInit) {
      const root = attach.call(this, init);
      shadows.set(this, root);
      return root;
    });
    vi.spyOn(HTMLElement.prototype, 'getBoundingClientRect').mockImplementation(() => new DOMRect(10, 10, 240, 36));
    vi.stubGlobal('chrome', {
      runtime: {
        id: 'fixture',
        getURL: (path: string) => `${EXT}/${path}`,
        sendMessage: async (message: { type?: string }) =>
          (message.type === 'pageLoginCount' ? { ok: true, value: loginCount } : { ok: true, value: null }),
        onMessage: { addListener: (listener: Listener) => { onMessage = listener; } },
      },
      storage: {
        sync: { get: async () => ({ settings: stored }) },
        onChanged: { addListener: (listener: typeof onStorage) => { onStorage = listener; } },
      },
      i18n: { getUILanguage: () => 'en' },
    });
    document.body.innerHTML = `<form>
      <input id="old" type="password" autocomplete="current-password">
      <input id="new" type="password" autocomplete="new-password">
      <input id="again" type="password" autocomplete="new-password">
      <button>Change password</button></form>`;
    await import('../src/content/contentScript');
    await settle();
  });

  afterAll(() => {
    window.dispatchEvent(new Event('pagehide'));
    vi.restoreAllMocks();
    vi.unstubAllGlobals();
  });

  it('shows the vault as locked on its icons, and open once the vault opens', async () => {
    expect(icons().length).toBe(3);
    await vi.waitFor(() => expect(icons().map(icon => mark(icon)?.dataset.state)).toEqual(['locked', 'locked', 'locked']));
    loginCount = { count: 1 };
    session('unlocked');
    expect(icons().map(icon => mark(icon)?.dataset.state)).toEqual(['open', 'open', 'open']);
    session('locked');
    expect(mark(icons()[0]!)?.dataset.state).toBe('locked');
    session('unlocked');
  });

  it('tells the menu that this form changes a saved password, from its new field only', () => {
    const hash = () => new URLSearchParams(document.querySelector<HTMLIFrameElement>('iframe')!.src.split('#')[1]);
    const press = (index: number) => shadows.get(icons()[index]!)!.querySelector('button')!.click();
    press(1);
    expect(hash().get('kind')).toBe('newPassword');
    expect(hash().get('change')).toBe('1');
    press(0);
    expect(hash().get('kind')).toBe('password');
    expect(hash().has('change')).toBe(false);
  });

  it('takes the icons away at once when they are turned off for this site, and brings them back', async () => {
    stored = { fieldIconOffSites: [location.hostname] };
    onStorage?.({ settings: {} }, 'sync');
    await vi.waitFor(() => expect(icons()).toEqual([]));
    stored = {};
    onStorage?.({ settings: {} }, 'sync');
    await vi.waitFor(() => expect(icons().length).toBe(3));
  });
});
