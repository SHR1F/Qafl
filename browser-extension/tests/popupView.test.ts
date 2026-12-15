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

import { describe, expect, it, vi } from 'vitest';
import { fakeBackground, installChrome, mountPopupDom, unlockedSession } from './popupHarness';

describe('the generate-password shortcut', () => {
  it('opens the popup on the generator, once', async () => {
    vi.resetModules();
    mountPopupDom();
    const fake = fakeBackground({ session: () => unlockedSession() });
    installChrome(fake);
    // The shortcut leaves this flag in storage before it opens the popup.
    const remove = vi.fn(async () => {});
    const chromeStub = (globalThis as unknown as { chrome: Record<string, unknown> }).chrome;
    chromeStub.storage = { local: { get: vi.fn(async () => ({ popupView: 'generator' })), remove } };
    await import('../src/popup/popup');
    await vi.waitFor(() =>
      expect(document.querySelector('#tab-generator')!.classList.contains('active')).toBe(true));
    expect(remove).toHaveBeenCalledWith('popupView');
    await vi.waitFor(() => expect(document.querySelector('#gen-copy')).toBeTruthy());
  });
});

describe('the first paint', () => {
  it('claims no connection state until Qafl answers', async () => {
    vi.resetModules();
    mountPopupDom();
    let answer: (() => void) | undefined;
    const fake = fakeBackground({ session: () => unlockedSession() });
    const original = fake.sendMessage.getMockImplementation()!;
    fake.sendMessage.mockImplementation(async (message: { type: string }) => {
      if (message.type === 'getSession') await new Promise<void>(resolve => { answer = resolve; });
      return original(message);
    });
    installChrome(fake);
    await import('../src/popup/popup');
    await vi.waitFor(() => expect(answer).toBeDefined());
    // Painted at once (rows-shaped placeholders), with no status claimed yet.
    expect(document.querySelector('#popup-status')!.hasAttribute('data-status')).toBe(false);
    answer!();
    await vi.waitFor(() => expect(document.querySelector('#popup-status')!.getAttribute('data-status')).toBe('unlocked'));
  });
});

