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
  it('opens the popup with the generator in the right pane, once', async () => {
    vi.resetModules();
    mountPopupDom();
    const fake = fakeBackground({ session: () => unlockedSession() });
    installChrome(fake);
    const remove = vi.fn(async () => {});
    const chromeStub = (globalThis as unknown as { chrome: Record<string, unknown> }).chrome;
    chromeStub.storage = { local: { get: vi.fn(async () => ({ popupView: 'generator' })), remove } };
    await import('../src/popup/popup');
    await vi.waitFor(() =>
      expect(document.querySelector('#open-generator')!.getAttribute('aria-pressed')).toBe('true'),
    );
    expect(remove).toHaveBeenCalledWith('popupView');
    await vi.waitFor(() => expect(document.querySelector('#popup-detail #gen-copy')).toBeTruthy());
  });
});

describe('the first paint', () => {
  it('shows the shell immediately without flashing skeletons before 150 ms', async () => {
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
    expect(document.body.dataset.state).toBe('loading');
    expect(document.querySelector('#popup-header svg.qafl-mark')).toBeTruthy();
    expect(document.querySelector('.skeleton-rows')).toBeNull();
    answer!();
    await vi.waitFor(() => expect(document.body.dataset.state).toBe('unlocked'));
  });
});
