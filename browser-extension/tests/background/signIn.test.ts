import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import type { AccountMatch, EntrySummary } from '../../src/shared/contract';
import { DEFAULT_SETTINGS } from '../../src/shared/settings';
import { Filler, FrameRegistry } from '../../src/background/fill';
import { SavePipeline } from '../../src/background/savePipeline';
import type { Session } from '../../src/background/session';
import { commandLogin, handleMessage } from '../../src/background/router';
import type { RouterDeps } from '../../src/background/router';
import {
  resolveAccount, sameAccount, SIGN_IN_TTL_MS, SignInSessions,
} from '../../src/background/signIn';

const runtimeId = 'qafl-test';
const extensionOrigin = 'chrome-extension://' + runtimeId;
const step1 = 'https://accounts.google.com/v3/signin/identifier';
const step2 = 'https://accounts.google.com/v3/signin/challenge/pwd';

function login(uuid: string, username: string, url = step1): EntrySummary {
  return {
    uuid, title: 'Google', username, url, group: '', database: 'Vault',
    hasTotp: false, hasPasskey: false, favorite: false, expired: false,
  };
}

// The owner's case: several Google accounts saved for one site.
const work = login('g-work', 'shefo.work@gmail.com');
const home = login('g-home', 'Shefo.Home@gmail.com');
const old = login('g-old', 'shefo2009');
const google = [work, home, old];

describe('sameAccount', () => {
  it('ignores case, spaces and direction marks', () => {
    expect(sameAccount('Shefo.Home@gmail.com', ' shefo.home@GMAIL.com ')).toBe(true);
    expect(sameAccount('shefo.home@gmail.com', '‎shefo.home@gmail.com‏')).toBe(true);
    expect(sameAccount('shefo.home@gmail.com', 'shefo.work@gmail.com')).toBe(false);
  });

  it('matches a user name saved without its domain', () => {
    expect(sameAccount('shefo2009', 'shefo2009@gmail.com')).toBe(true);
    expect(sameAccount('shefo2009@gmail.com', 'shefo2009')).toBe(true);
    expect(sameAccount('shefo', 'shefo2009@gmail.com')).toBe(false);
  });

  it('matches phone numbers on their national part', () => {
    expect(sameAccount('+20 100 123 4567', '01001234567')).toBe(true);
    expect(sameAccount('(010) 0123-4567', '+201001234567')).toBe(true);
    expect(sameAccount('01001234567', '01001234568')).toBe(false);
    expect(sameAccount('123', '0123')).toBe(false);
  });

  it('never matches empty values', () => {
    expect(sameAccount('', '')).toBe(false);
    expect(sameAccount('alice', ' ')).toBe(false);
  });
});

describe('resolveAccount', () => {
  it('with no hint offers every login, as before', () => {
    expect(resolveAccount(google, {})).toMatchObject({ mode: 'open', matches: google, others: [] });
  });

  it('typed account: exactly that login, the rest folded', () => {
    const match = resolveAccount(google, { identifier: 'shefo.home@gmail.com' });
    expect(match).toMatchObject({ mode: 'exact', basis: 'typed', matches: [home] });
    expect(match.others).toEqual([work, old]);
  });

  it('no saved login for the typed account: nothing first, nothing to fill', () => {
    const match = resolveAccount(google, { identifier: 'someone.else@gmail.com' });
    expect(match.mode).toBe('none');
    expect(match.matches).toEqual([]);
    expect(match.identifier).toBe('someone.else@gmail.com');
    expect(match.others).toHaveLength(3);
  });

  it('picked item comes first when the page agrees', () => {
    const match = resolveAccount(google, { pickedUuid: 'g-work', pageAccount: 'shefo.work@gmail.com' });
    expect(match).toMatchObject({ mode: 'exact', basis: 'picked', matches: [work] });
  });

  it('page beats the session when they disagree', () => {
    const match = resolveAccount(google, {
      pickedUuid: 'g-work', identifier: 'shefo.work@gmail.com', pageAccount: 'shefo.home@gmail.com',
    });
    expect(match).toMatchObject({ mode: 'exact', basis: 'page', matches: [home] });
  });

  it('page account alone narrows the list', () => {
    expect(resolveAccount(google, { pageAccount: 'shefo2009@gmail.com' }))
      .toMatchObject({ mode: 'exact', basis: 'page', matches: [old] });
  });

  it('two logins for the same account are both offered, nothing else', () => {
    const twin = login('g-home-2', 'shefo.home@gmail.com');
    const match = resolveAccount([...google, twin], { identifier: 'shefo.home@gmail.com' });
    expect(match.mode).toBe('several');
    expect(match.matches.map(entry => entry.uuid)).toEqual(['g-home', 'g-home-2']);
  });

  it('a picked item missing from this page falls back to its account name', () => {
    const match = resolveAccount(google, { pickedUuid: 'elsewhere', pickedUsername: 'shefo.home@gmail.com' });
    expect(match).toMatchObject({ mode: 'exact', matches: [home] });
  });
});

describe('SignInSessions', () => {
  let now = 1_000_000;
  const sessions = () => new SignInSessions(undefined, () => now);

  it('keeps a typed account for the same site across pages of a two-step sign-in', async () => {
    const store = sessions();
    await store.typed(7, step1, 'shefo.home@gmail.com');
    expect(await store.hints(7, step2)).toMatchObject({ identifier: 'shefo.home@gmail.com' });
    expect(await store.hints(8, step2)).toEqual({});
  });

  it('expires after a few minutes', async () => {
    const store = sessions();
    await store.typed(7, step1, 'shefo.home@gmail.com');
    now += SIGN_IN_TTL_MS + 1;
    expect(await store.hints(7, step2)).toEqual({});
  });

  it('ends when the tab leaves the site, but not for another page of it', async () => {
    const store = sessions();
    await store.typed(7, step1, 'shefo.home@gmail.com');
    await store.navigated(7, 'https://myaccount.google.com/');
    expect(await store.hints(7, step2)).toMatchObject({ identifier: 'shefo.home@gmail.com' });
    await store.navigated(7, 'https://www.example.com/');
    expect(await store.hints(7, step2)).toEqual({});
  });

  it('ends for every tab when the vault locks', async () => {
    const store = sessions();
    await store.typed(7, step1, 'a@gmail.com');
    await store.typed(9, 'https://github.com/login', 'octo');
    await store.endAll();
    expect(await store.hints(7, step2)).toEqual({});
    expect(await store.hints(9, 'https://github.com/session')).toEqual({});
  });

  it('typing a different account replaces an earlier pick', async () => {
    const store = sessions();
    await store.picked(7, step1, 'g-work', 'shefo.work@gmail.com');
    await store.typed(7, step1, 'shefo.home@gmail.com');
    const hints = await store.hints(7, step2);
    expect(hints.pickedUuid).toBeUndefined();
    expect(resolveAccount(google, hints).matches).toEqual([home]);
  });

  it('records the account the page shows and forgets it when the page stops showing it', async () => {
    const store = sessions();
    await store.pageAccount(7, step2, 'shefo.home@gmail.com');
    expect((await store.hints(7, step2)).pageAccount).toBe('shefo.home@gmail.com');
    await store.pageAccount(7, step2, '');
    expect((await store.hints(7, step2)).pageAccount).toBeUndefined();
  });

  it('stores no secret: only ids and account names', async () => {
    const written: Record<string, unknown>[] = [];
    const area = {
      get: async () => ({}),
      set: async (items: Record<string, unknown>) => { written.push(items); },
      remove: async () => {},
    };
    const store = new SignInSessions(area, () => now);
    await store.picked(7, step1, 'g-work', 'shefo.work@gmail.com');
    // The site's last-used item: only its id.
    expect(written[0]).toEqual({ 'lastused:google.com': 'g-work' });
    const keys = Object.keys(Object.values(written[1])[0] as object).sort();
    expect(keys).toEqual(['expiresAt', 'identifier', 'pickedUsername', 'pickedUuid', 'site', 'startedAt', 'tabId']);
  });

  it('remembers the login last used on a site and lists it first, tagged, in a new tab', async () => {
    const store = new SignInSessions(undefined, () => now);
    await store.picked(7, step1, 'g-home', 'shefo.home@gmail.com');
    const hints = await store.hints(9, 'https://accounts.google.com/');
    expect(hints).toEqual({ lastUsedUuid: 'g-home' });
    const entries = [
      login('g-work', 'shefo.work@gmail.com'),
      login('g-home', 'shefo.home@gmail.com'),
    ];
    const match = resolveAccount(entries, hints);
    expect(match.mode).toBe('open');
    expect(match.lastUsed).toBe('g-home');
    expect(match.matches.map(entry => entry.uuid)).toEqual(['g-home', 'g-work']);
  });
});

// The owner's bug, end to end through the background router: on Google, the
// email typed on step one must be the only account the password step offers.
describe('two-step sign-in through the router', () => {
  function setup(entries: EntrySummary[]) {
    const session = {
      clipboardClearSeconds: 30,
      siteLogins: vi.fn(async () => entries),
      summaryFor: vi.fn((uuid: string) => entries.find(entry => entry.uuid === uuid)),
      offeredUrls: vi.fn((): string[] => []),
      entrySecrets: vi.fn(async (uuid: string) => ({ uuid, username: 'x', password: 'fixture-secret' })),
      findForSave: vi.fn(async () => []),
      popupHome: vi.fn(async () => ({ site: 'google.com', forSite: entries, favorites: [], recent: [] })),
    };
    const frames = new FrameRegistry();
    const sendToFrame = vi.fn(async () => true);
    const filler = new Filler({
      session: session as unknown as Session, frames, getTab: async () => ({ url: step2 }), sendToFrame,
    });
    const pipeline = new SavePipeline({
      session: session as unknown as Session,
      getSettings: async () => DEFAULT_SETTINGS,
      storage: { get: async () => ({}), set: async () => {}, remove: async () => {} },
      sendToTopFrame: async () => true,
    });
    const deps: RouterDeps = {
      session: session as unknown as Session, filler, frames, pipeline,
      getSettings: async () => DEFAULT_SETTINGS,
      setSettings: async () => DEFAULT_SETTINGS,
      getTab: async () => ({ url: step2 }),
      clipboardTarget: 'background',
      writeViaOffscreen: async () => true,
      writeDirect: async () => {},
      armBackgroundClear: () => {},
      armOffscreen: async () => true,
      signIns: new SignInSessions(),
    };
    return { deps, session, sendToFrame };
  }

  const content = (url: string) => ({
    id: runtimeId, url, origin: 'https://accounts.google.com', frameId: 0,
    documentId: 'doc', documentLifecycle: 'active', tab: { id: 42, url },
  });
  const menuPage = {
    id: runtimeId, url: extensionOrigin + '/menu.html', origin: extensionOrigin, frameId: 3, tab: { id: 42, url: step2 },
  };
  const popup = { id: runtimeId, url: extensionOrigin + '/popup.html', origin: extensionOrigin };

  async function menuOn(deps: RouterDeps, token: string, account?: string): Promise<AccountMatch> {
    await handleMessage({ type: 'menuOpen', token, kind: 'password', url: step2, ...(account !== undefined ? { account } : {}) },
      content(step2), deps);
    const reply = await handleMessage({ type: 'menuLogins', token }, menuPage, deps) as { ok: boolean; value: AccountMatch };
    expect(reply.ok).toBe(true);
    return reply.value;
  }

  beforeEach(() => {
    vi.stubGlobal('chrome', { runtime: { id: runtimeId } });
  });
  afterEach(() => vi.unstubAllGlobals());

  it('the password step offers only the account typed on step one', async () => {
    const { deps } = setup(google);
    await handleMessage({ type: 'identifierEntered', url: step1, username: 'shefo.home@gmail.com' }, content(step1), deps);
    const match = await menuOn(deps, 'menu-1');
    expect(match.matches.map(entry => entry.uuid)).toEqual(['g-home']);
    expect(match.mode).toBe('exact');
  });

  it('an account with no saved login is said so, and nothing is put first', async () => {
    const { deps } = setup(google);
    await handleMessage({ type: 'identifierEntered', url: step1, username: 'new.person@gmail.com' }, content(step1), deps);
    const match = await menuOn(deps, 'menu-2');
    expect(match).toMatchObject({ mode: 'none', identifier: 'new.person@gmail.com', matches: [] });
  });

  it('the account the page prints beats the remembered one', async () => {
    const { deps } = setup(google);
    await handleMessage({ type: 'identifierEntered', url: step1, username: 'shefo.work@gmail.com' }, content(step1), deps);
    const match = await menuOn(deps, 'menu-3', 'shefo.home@gmail.com');
    expect(match.matches.map(entry => entry.uuid)).toEqual(['g-home']);
    expect(match.basis).toBe('page');
  });

  it('a pick on step one carries to step two', async () => {
    const { deps } = setup(google);
    await handleMessage({ type: 'menuOpen', token: 'pick', kind: 'username', url: step1 }, content(step1), deps);
    await handleMessage({ type: 'menuSelect', token: 'pick', uuid: 'g-work', isTrusted: true }, content(step1), deps);
    const match = await menuOn(deps, 'menu-4');
    expect(match).toMatchObject({ mode: 'exact', basis: 'picked' });
    expect(match.matches.map(entry => entry.uuid)).toEqual(['g-work']);
  });

  it('the sign-in ends when it succeeds', async () => {
    const { deps } = setup(google);
    await handleMessage({ type: 'identifierEntered', url: step1, username: 'shefo.home@gmail.com' }, content(step1), deps);
    await handleMessage({ type: 'loginSucceeded', url: step2 }, content(step2), deps);
    expect((await menuOn(deps, 'menu-5')).mode).toBe('open');
  });

  it('the keyboard command never fills another account', async () => {
    const { deps } = setup(google);
    expect(await commandLogin(deps, 42, step2)).toBe('g-work');
    await handleMessage({ type: 'identifierEntered', url: step1, username: 'shefo.home@gmail.com' }, content(step1), deps);
    expect(await commandLogin(deps, 42, step2)).toBe('g-home');
    await handleMessage({ type: 'identifierEntered', url: step1, username: 'nobody@gmail.com' }, content(step1), deps);
    expect(await commandLogin(deps, 42, step2)).toBeUndefined();
  });

  it('the popup lists the signing-in account first and folds the others', async () => {
    const { deps } = setup(google);
    await handleMessage({ type: 'identifierEntered', url: step1, username: 'shefo2009@gmail.com' }, content(step1), deps);
    const reply = await handleMessage({ type: 'popupHome', tabId: 42 }, popup, deps) as { value: { forSite: EntrySummary[]; otherAccounts: EntrySummary[] } };
    expect(reply.value.forSite.map(entry => entry.uuid)).toEqual(['g-old']);
    expect(reply.value.otherAccounts).toHaveLength(2);
  });

  it('only the menu page itself can ask for its logins, from its own tab', async () => {
    const { deps } = setup(google);
    await handleMessage({ type: 'menuOpen', token: 'guard', kind: 'password', url: step2 }, content(step2), deps);
    expect(await handleMessage({ type: 'menuLogins', token: 'guard' }, popup, deps)).toMatchObject({ ok: false });
    expect(await handleMessage({ type: 'menuLogins', token: 'guard' }, { ...menuPage, tab: { id: 7, url: step2 } }, deps))
      .toMatchObject({ ok: false });
    expect(await handleMessage({ type: 'menuLogins', token: 'guard' }, content(step2), deps)).toMatchObject({ ok: false });
  });

  it('a content script learns only how many logins its site has', async () => {
    const { deps } = setup(google);
    expect(await handleMessage({ type: 'pageLoginCount' }, content(step2), deps)).toEqual({ ok: true, value: { count: 3 } });
    expect(await handleMessage({ type: 'pageLoginCount' }, popup, deps)).toMatchObject({ ok: false });
  });
});
