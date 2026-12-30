// @vitest-environment jsdom

import { beforeAll, describe, expect, it, vi } from 'vitest';
import type { SessionState } from '../src/shared/contract';
import {
  entry,
  fakeBackground,
  installChrome,
  mountPopupDom,
  typeSearch,
  unlockedSession,
} from './popupHarness';

const alice = entry('uuid-alice', { username: 'alice@example.com' });

let session: SessionState = { connection: { kind: 'disconnected', reason: 'noHost' }, protocol: 2, compatibility: 'unknown' };
let fake: ReturnType<typeof fakeBackground>;
let openOptionsPage: ReturnType<typeof vi.fn>;

beforeAll(async () => {
  vi.resetModules();
  mountPopupDom();
  fake = fakeBackground({
    session: () => session,
    home: { site: 'example.com', forSite: [alice], favorites: [], recent: [] },
    search: () => [alice],
    onConnect: () => {
      session = unlockedSession();
      return session;
    },
    onUnlock: () => {
      session = unlockedSession();
      return session;
    },
  });
  openOptionsPage = installChrome(fake).openOptionsPage;
  await import('../src/popup/popup');
  await vi.waitFor(() => expect(document.querySelector('#state-action')).toBeTruthy());
});

function stateAction(): HTMLButtonElement {
  return document.querySelector<HTMLButtonElement>('#state-action')!;
}

describe('popup connection states', () => {
  it('not running: the locked door, one button that tries again, and setup help', async () => {
    expect(document.body.dataset.state).toBe('disconnected');
    expect(document.querySelector<HTMLElement>('#popup-shell')?.hidden).toBe(true);
    expect(document.querySelector<HTMLElement>('#popup-state')?.hidden).toBe(false);
    expect(document.querySelector<SVGSVGElement>('.door .door-lock')?.dataset.state).toBe('locked');
    expect(document.querySelector('.state-title')?.textContent).toBe('Qafl is not running');
    expect(document.querySelector('.state-body')?.textContent)
      .toBe('Start the app on this computer. The passwords live there, not in the browser.');
    expect(document.querySelectorAll('#popup-state button.primary')).toHaveLength(1);
    expect(stateAction().textContent).toBe('Try again');

    const help = document.querySelector<HTMLButtonElement>('#state-help')!;
    expect(help.textContent).toBe('Setup help');
    help.click();
    expect(openOptionsPage).toHaveBeenCalledTimes(1);

    const before = fake.calls('connect').length;
    stateAction().click();
    await vi.waitFor(() => expect(fake.calls('connect').length).toBeGreaterThan(before));
    await vi.waitFor(() => expect(document.querySelector('.site-card')).toBeTruthy());
  });

  it('unassociated: asks to connect this browser to the named database', async () => {
    fake.dispatch({
      connection: { kind: 'unassociated', databaseName: 'Main.kdbx' },
      protocol: 2,
      compatibility: 'unknown',
    });
    await vi.waitFor(() => expect(document.querySelector('.state-title')?.textContent).toBe('Connect to Main.kdbx?'));
    const before = fake.calls('connect').length;
    stateAction().click();
    await vi.waitFor(() => expect(fake.calls('connect').length).toBeGreaterThan(before));
    await vi.waitFor(() => expect(document.querySelector('.site-card')).toBeTruthy());
    expect(document.querySelector<HTMLInputElement>('#popup-search')?.disabled).toBe(false);
  });

  it('locked: one sentence and one button, which asks the app and then shows the vault', async () => {
    fake.dispatch({ connection: { kind: 'locked' }, protocol: 2, compatibility: 'ok' });
    await vi.waitFor(() => expect(document.querySelector('.state-title')?.textContent).toBe('Your vault is locked'));
    expect(document.querySelector<HTMLElement>('#state-help')?.hidden).toBe(true);
    expect(stateAction().textContent).toBe('Open the vault');
    stateAction().click();
    await vi.waitFor(() => expect(fake.calls('unlock')).toHaveLength(1));
    await vi.waitFor(() => expect(document.querySelector('.site-card')).toBeTruthy());
  });

  it('the door keeps folding when the app says "open" twice, and is gone at once when it locks', async () => {
    const frames: FrameRequestCallback[] = [];
    const nextFrame = vi.spyOn(globalThis, 'requestAnimationFrame').mockImplementation(callback => frames.push(callback));
    const box = vi.spyOn(Element.prototype, 'getBoundingClientRect').mockReturnValue(new DOMRect(100, 60, 128, 128));
    const folding = () => document.querySelector('.door-layer');
    const lock = async () => {
      fake.dispatch({ connection: { kind: 'locked' }, protocol: 2, compatibility: 'ok' });
      await vi.waitFor(() => expect(document.querySelector('.state-title')?.textContent).toBe('Your vault is locked'));
    };
    await lock();
    fake.dispatch(unlockedSession());
    await vi.waitFor(() => expect(folding()).not.toBeNull());
    fake.dispatch(unlockedSession());
    fake.dispatch(unlockedSession());
    await new Promise(resolve => setTimeout(resolve, 30));
    expect(folding()).not.toBeNull();
    await lock();
    expect(folding()).toBeNull();
    fake.dispatch(unlockedSession());
    await vi.waitFor(() => expect(document.querySelector('.site-card')).toBeTruthy());
    document.dispatchEvent(new KeyboardEvent('keydown', { key: 'Shift', bubbles: true }));
    expect(folding()).toBeNull();
    nextFrame.mockRestore();
    box.mockRestore();
  });

  it('version mismatch cards for both directions, none for ok or unknown', async () => {
    fake.dispatch(unlockedSession({ compatibility: 'desktopTooOld' }));
    await vi.waitFor(() => expect(document.querySelector('.version-card')?.textContent).toContain('Update the Qafl app'));
    expect(document.querySelector('.site-card')).toBeTruthy();

    fake.dispatch(unlockedSession({ compatibility: 'extensionTooOld' }));
    await vi.waitFor(() => expect(document.querySelector('.version-card')?.textContent).toContain('Update this add-on'));

    fake.dispatch(unlockedSession({ compatibility: 'ok' }));
    await vi.waitFor(() => expect(document.querySelector('.version-card')).toBeNull());
    expect(document.querySelector('.site-card')).toBeTruthy();

    fake.dispatch(unlockedSession({ compatibility: 'unknown' }));
    await vi.waitFor(() => expect(document.querySelector('#popup-search')).toBeTruthy());
    expect(document.querySelector('.version-card')).toBeNull();
  });

  it('protocol 1 shows the upgrade notice instead of searching', async () => {
    fake.dispatch(unlockedSession({ protocol: 1 }));
    await vi.waitFor(() => expect(document.querySelector('.site-card')).toBeTruthy());
    const searchesBefore = fake.calls('search').length;
    typeSearch('ali');
    await vi.waitFor(() =>
      expect(document.querySelector('.protocol1-notice')?.textContent)
        .toBe('Update the Qafl app to search your whole vault.'),
    );
    await new Promise(resolve => setTimeout(resolve, 120));
    expect(fake.calls('search').length).toBe(searchesBefore);
  });

  it('stays on the same door with a word about it when there is still no answer', async () => {
    const answer = fake.sendMessage.getMockImplementation()!;
    const gone: SessionState = { connection: { kind: 'disconnected', reason: 'noHost' }, protocol: 2, compatibility: 'unknown' };
    fake.dispatch(gone);
    await vi.waitFor(() => expect(document.body.dataset.state).toBe('disconnected'));
    fake.sendMessage.mockImplementation(async (message: { type: string }) =>
      (message.type === 'connect' ? { ok: true, value: gone } : answer(message)));
    stateAction().click();
    await vi.waitFor(() => expect(document.querySelector('#state-message')?.textContent)
      .toBe('Still no answer. Check that the app is open.'));
    expect(stateAction().hidden).toBe(false);
    expect(document.activeElement).toBe(stateAction());
    fake.sendMessage.mockImplementation(answer);
  });

  it('not connected yet: a refusal in the app is said as one', async () => {
    const answer = fake.sendMessage.getMockImplementation()!;
    const asked: SessionState = {
      connection: { kind: 'unassociated', databaseName: 'Main.kdbx' }, protocol: 2, compatibility: 'unknown',
    };
    fake.dispatch(asked);
    await vi.waitFor(() => expect(document.body.dataset.state).toBe('unassociated'));
    fake.sendMessage.mockImplementation(async (message: { type: string }) =>
      (message.type === 'connect' ? { ok: true, value: asked } : answer(message)));
    stateAction().click();
    await vi.waitFor(() => expect(document.querySelector('#state-message')?.textContent)
      .toBe('Not connected. Agree in the Qafl app, then try again.'));
    fake.sendMessage.mockImplementation(answer);
  });
});
