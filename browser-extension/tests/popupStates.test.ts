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
  installChrome(fake);
  await import('../src/popup/popup');
  await vi.waitFor(() => expect(document.querySelector('#state-action')).toBeTruthy());
});

function stateAction(): HTMLButtonElement {
  return document.querySelector<HTMLButtonElement>('#state-action')!;
}

describe('popup connection states', () => {
  it('disconnected: card with three steps and Try again re-asking the session', async () => {
    expect(document.body.textContent).toContain('Connect Qafl for desktop');
    const steps = document.querySelectorAll('.state-steps li');
    expect(steps).toHaveLength(3);
    expect(steps[0].textContent).toContain('Install or open Qafl');
    expect(steps[1].textContent).toContain('Browser & passkeys');
    expect(steps[2].textContent).toContain('Come back here');
    const before = fake.calls('getSession').length;
    stateAction().click();
    await vi.waitFor(() => expect(fake.calls('getSession').length).toBeGreaterThan(before));
  });

  it('unassociated: asks to connect this browser to the named database', async () => {
    fake.dispatch({
      connection: { kind: 'unassociated', databaseName: 'Main.kdbx' },
      protocol: 2,
      compatibility: 'unknown',
    });
    await vi.waitFor(() => expect(document.body.textContent).toContain('Connect this browser to Main.kdbx?'));
    stateAction().click();
    await vi.waitFor(() => expect(fake.calls('connect')).toHaveLength(1));
    await vi.waitFor(() => expect(document.querySelector('.row')).toBeTruthy());
    expect(document.querySelector<HTMLInputElement>('#popup-search')?.disabled).toBe(false);
  });

  it('locked: lock glyph, title, and Unlock runs the unlock request', async () => {
    fake.dispatch({ connection: { kind: 'locked' }, protocol: 2, compatibility: 'ok' });
    await vi.waitFor(() => expect(document.body.textContent).toContain('Qafl is locked'));
    expect(document.querySelector('.state-glyph svg')).not.toBeNull();
    expect(stateAction().textContent).toContain('Unlock Qafl');
    stateAction().click();
    await vi.waitFor(() => expect(fake.calls('unlock')).toHaveLength(1));
    await vi.waitFor(() => expect(document.querySelector('.row')).toBeTruthy());
  });

  it('version mismatch cards for both directions, none for ok or unknown', async () => {
    fake.dispatch(unlockedSession({ compatibility: 'desktopTooOld' }));
    await vi.waitFor(() => expect(document.querySelector('.version-card')?.textContent).toContain('Update Qafl for desktop'));
    expect(document.querySelector('.row')).toBeTruthy();

    fake.dispatch(unlockedSession({ compatibility: 'extensionTooOld' }));
    await vi.waitFor(() => expect(document.querySelector('.version-card')?.textContent).toContain('Update this extension'));

    fake.dispatch(unlockedSession({ compatibility: 'ok' }));
    await vi.waitFor(() => expect(document.querySelector('.version-card')).toBeNull());
    expect(document.querySelector('.row')).toBeTruthy();

    fake.dispatch(unlockedSession({ compatibility: 'unknown' }));
    await vi.waitFor(() => expect(document.querySelector('#popup-search')).toBeTruthy());
    expect(document.querySelector('.version-card')).toBeNull();
  });

  it('protocol 1 shows the upgrade notice instead of searching', async () => {
    fake.dispatch(unlockedSession({ protocol: 1 }));
    await vi.waitFor(() => expect(document.querySelector('.row')).toBeTruthy());
    const searchesBefore = fake.calls('search').length;
    typeSearch('ali');
    await vi.waitFor(() =>
      expect(document.querySelector('.protocol1-notice')?.textContent)
        .toBe('Update Qafl for desktop to search your whole vault.'),
    );
    await new Promise(resolve => setTimeout(resolve, 120));
    expect(fake.calls('search').length).toBe(searchesBefore);
  });
});
