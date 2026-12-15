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

import { afterEach, describe, expect, it, vi } from 'vitest';
import type { SessionState } from '../src/shared/contract';
import { displayHost, hostTint, passwordStrength, siteTile, TINT_COUNT } from '../src/popup/kit';
import { UNLOCK_POLL_INTERVAL_MS, UNLOCK_POLL_TIMEOUT_MS } from '../src/popup/states';
import {
  entry,
  fakeBackground,
  installChrome,
  mountPopupDom,
  unlockedSession,
} from './popupHarness';

afterEach(() => {
  vi.useRealTimers();
});

describe('popup redesign behaviours', () => {
  it('shows skeleton rows only after 150 ms of loading and never flashes them on fast loads', async () => {
    vi.useFakeTimers();
    vi.resetModules();
    mountPopupDom();

    let releaseSession: (() => void) | undefined;
    const fake = fakeBackground({
      session: () => unlockedSession(),
      home: { site: 'example.com', forSite: [entry('uuid-1')], favorites: [], recent: [] },
    });
    const original = fake.sendMessage.getMockImplementation()!;
    fake.sendMessage.mockImplementation(async (message: { type: string }) => {
      if (message.type === 'getSession') {
        await new Promise<void>(resolve => { releaseSession = resolve; });
      }
      return original(message);
    });
    installChrome(fake);

    await import('../src/popup/popup');
    await vi.advanceTimersByTimeAsync(100);
    expect(document.querySelector('.skeleton-rows')).toBeNull();
    expect(document.querySelectorAll('#popup-header svg.qafl-mark')).toHaveLength(1);

    await vi.advanceTimersByTimeAsync(60);
    expect(document.querySelector('.skeleton-rows')).not.toBeNull();

    releaseSession!();
    await vi.advanceTimersByTimeAsync(0);
    expect(document.querySelector('.skeleton-rows')).toBeNull();
    expect(document.querySelectorAll('.row')).toHaveLength(1);
  });

  it('locked state shows spinner + "Waiting for Qafl…" and polls getSession every 700 ms until unlocked', async () => {
    vi.useFakeTimers();
    vi.resetModules();
    mountPopupDom();

    let current: SessionState = { connection: { kind: 'locked' }, protocol: 2, compatibility: 'ok' };
    let pollCount = 0;
    const fake = fakeBackground({
      session: () => {
        pollCount += 1;
        // 1st call is initial boot; unlock polls happen on calls 2, 3, 4.
        if (pollCount >= 4) {
          current = unlockedSession();
        }
        return current;
      },
      home: { site: 'example.com', forSite: [entry('uuid-unlocked')], favorites: [], recent: [] },
      onUnlock: () => current,
    });
    installChrome(fake);

    await import('../src/popup/popup');
    await vi.advanceTimersByTimeAsync(0);

    const button = document.querySelector<HTMLButtonElement>('#state-action')!;
    expect(button.textContent).toBe('Unlock Qafl');
    button.click();

    expect(button.disabled).toBe(true);
    expect(button.querySelector('.spinner')).not.toBeNull();
    expect(button.textContent).toContain('Waiting for Qafl…');

    await vi.advanceTimersByTimeAsync(UNLOCK_POLL_INTERVAL_MS);
    expect(document.body.dataset.state).toBe('locked');

    await vi.advanceTimersByTimeAsync(UNLOCK_POLL_INTERVAL_MS);
    expect(document.body.dataset.state).toBe('locked');

    await vi.advanceTimersByTimeAsync(UNLOCK_POLL_INTERVAL_MS);
    await vi.advanceTimersByTimeAsync(0);
    expect(document.body.dataset.state).toBe('unlocked');
    expect(document.querySelectorAll('.row')).toHaveLength(1);
  });

  it('stops polling and restores "Unlock Qafl" after the 2-minute timeout', async () => {
    vi.useFakeTimers();
    vi.resetModules();
    mountPopupDom();

    const locked: SessionState = { connection: { kind: 'locked' }, protocol: 2, compatibility: 'ok' };
    const fake = fakeBackground({
      session: () => locked,
      onUnlock: () => locked,
    });
    installChrome(fake);

    await import('../src/popup/popup');
    await vi.advanceTimersByTimeAsync(0);

    const button = document.querySelector<HTMLButtonElement>('#state-action')!;
    button.click();
    expect(button.disabled).toBe(true);

    await vi.advanceTimersByTimeAsync(UNLOCK_POLL_TIMEOUT_MS);
    expect(button.disabled).toBe(false);
    expect(button.textContent).toBe('Unlock Qafl');
    expect(document.querySelector('#popup-toast')?.textContent).toContain('Qafl did not unlock');

    const callsAtTimeout = fake.calls('getSession').length;
    await vi.advanceTimersByTimeAsync(UNLOCK_POLL_INTERVAL_MS * 3);
    expect(fake.calls('getSession').length).toBe(callsAtTimeout);
  });

  it('never fetches secrets on selection or hover for non-TOTP items and renders Last edited when present', async () => {
    vi.resetModules();
    mountPopupDom();

    const plain = {
      ...entry('uuid-plain', { title: 'GitHub', username: 'dev@github.test', url: 'https://github.com/login', hasTotp: false }),
      lastModified: '2026-12-01T10:00:00Z',
    };
    const fake = fakeBackground({
      session: () => unlockedSession(),
      home: { site: 'github.com', forSite: [plain], favorites: [], recent: [] },
      secrets: uuid => ({ uuid, password: 'super-secret-value' }),
    });
    installChrome(fake);

    await import('../src/popup/popup');
    await vi.waitFor(() => expect(document.querySelector('.detail-title')?.textContent).toBe('GitHub'));

    const row = document.querySelector<HTMLElement>('.row')!;
    row.dispatchEvent(new MouseEvent('mouseenter', { bubbles: true }));
    row.dispatchEvent(new MouseEvent('mouseover', { bubbles: true }));

    expect(fake.calls('secrets')).toHaveLength(0);
    expect(document.body.textContent).not.toContain('super-secret-value');
    expect(document.querySelector('.detail-meta-summary')?.textContent).toMatch(/^Last edited /);
  });

  it('classifies password strength across Weak, Fair, Good and Strong tiers', () => {
    expect(passwordStrength('12345').level).toBe('weak');
    expect(passwordStrength('aaaaaaaaaaaa').level).toBe('weak');
    expect(passwordStrength('summer2024').level).toBe('fair');
    expect(passwordStrength('Tr0ub4dor&3').level).toBe('good');
    expect(passwordStrength('K9#mP2!vX7$qR4&nL8').level).toBe('strong');
  });

  it('picks deterministic calm tints in [0, 5] from normalised hostnames', () => {
    expect(displayHost('https://WWW.GitHub.com/login')).toBe('github.com');
    const a = hostTint('github.com');
    const b = hostTint('GITHUB.COM');
    expect(a).toBe(b);
    expect(a).toBeGreaterThanOrEqual(0);
    expect(a).toBeLessThan(TINT_COUNT);

    const tile = siteTile({ title: 'GitHub', username: 'u', url: 'https://www.github.com' }, 'sm');
    expect(tile.textContent).toBe('G');
    expect(tile.classList.contains(`tint-${a}`)).toBe(true);
  });
});
