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
  it('disconnected: greyed 56 px mark, "Qafl isn\'t running", Try again calls connect, Setup help opens options', async () => {
    expect(document.body.dataset.state).toBe('disconnected');
    expect(document.querySelector<HTMLElement>('#popup-shell')?.hidden).toBe(true);
    expect(document.querySelector<HTMLElement>('#popup-state')?.hidden).toBe(false);
    const markSvg = document.querySelector('.state-mark-muted svg.qafl-mark')!;
    expect(markSvg.getAttribute('width')).toBe('56');
    expect(document.querySelector('.state-title')?.textContent).toBe("Qafl isn't running");
    expect(document.querySelector('.state-body')?.textContent).toBe('Open the Qafl app on this computer, then try again.');
    expect(stateAction().textContent).toBe('Try again');

    const help = document.querySelector<HTMLButtonElement>('#state-help')!;
    expect(help.textContent).toBe('Setup help');
    help.click();
    expect(openOptionsPage).toHaveBeenCalledTimes(1);

    const before = fake.calls('connect').length;
    stateAction().click();
    await vi.waitFor(() => expect(fake.calls('connect').length).toBeGreaterThan(before));
    await vi.waitFor(() => expect(document.querySelector('.row')).toBeTruthy());
  });

  it('unassociated: asks to connect this browser to the named database', async () => {
    fake.dispatch({
      connection: { kind: 'unassociated', databaseName: 'Main.kdbx' },
      protocol: 2,
      compatibility: 'unknown',
    });
    await vi.waitFor(() => expect(document.querySelector('.state-title')?.textContent).toBe('Connect this browser to Main.kdbx?'));
    const before = fake.calls('connect').length;
    stateAction().click();
    await vi.waitFor(() => expect(fake.calls('connect').length).toBeGreaterThan(before));
    await vi.waitFor(() => expect(document.querySelector('.row')).toBeTruthy());
    expect(document.querySelector<HTMLInputElement>('#popup-search')?.disabled).toBe(false);
  });

  it('locked: 56 px Qafl mark, title, secondary copy, and Unlock Qafl runs unlock and switches to vault', async () => {
    fake.dispatch({ connection: { kind: 'locked' }, protocol: 2, compatibility: 'ok' });
    await vi.waitFor(() => expect(document.querySelector('.state-title')?.textContent).toBe('Qafl is locked'));
    expect(document.querySelector('.state-mark svg.qafl-mark')?.getAttribute('width')).toBe('56');
    expect(document.querySelector('.state-body')?.textContent).toBe('Unlock the Qafl app to see your items.');
    expect(stateAction().textContent).toBe('Unlock Qafl');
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
