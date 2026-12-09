import { afterEach, describe, expect, it, vi } from 'vitest';
import type { Login } from '../src/shared/messages';

const fixture = vi.hoisted(() => {
  const login: Login = {
    uuid: 'fixture-id', title: 'Example', username: 'alice', password: 'fixture-secret',
    hasOtp: true, expired: false, skipAutoSubmit: false,
  };
  return {
    login, logins: vi.fn(async (_url: string) => [login]),
    otp: vi.fn(async () => '654321'), save: vi.fn(async () => {}),
    passkey: vi.fn(async (_action: string, _origin: string, _key: unknown) => ({ type: 'public-key' })),
    invalidate: (_status: 'locked' | 'disconnected') => {},
  };
});

vi.mock('../src/background/vault', () => ({
  Vault: class {
    connection = 'connected';
    pairing = { id: 'pair', idKey: 'key', dbHash: 'hash', vaultName: 'Vault' };
    logins = fixture.logins;
    otp = fixture.otp;
    save = fixture.save;
    passkey = fixture.passkey;
    constructor(change: (invalid: boolean) => void) {
      fixture.invalidate = status => {
        this.connection = status;
        change(true);
      };
    }
  },
}));

const extension = 'chrome-extension://fixture/';
const topUrl = 'https://site.example/sign-in';
const topOrigin = 'https://site.example';
const crossUrl = 'https://auth.example/sign-in';
const crossOrigin = 'https://auth.example';

type Listener = (message: unknown, sender: chrome.runtime.MessageSender, respond: (r: unknown) => void) => unknown;
type TabListener = (tabId: number, change: { url?: string; status?: string }) => void;
type CommandListener = (command: string) => unknown;

async function flushMicrotasks() {
  for (let i = 0; i < 100; i++) await Promise.resolve();
}

async function activateWorker() {
  vi.resetModules();
  vi.clearAllMocks();
  vi.useFakeTimers();
  fixture.logins.mockImplementation(async () => [fixture.login]);
  const tabObj = { id: 42, url: topUrl } as chrome.tabs.Tab;
  let handle: Listener = () => {};
  let onUpdated: TabListener = () => {};
  let onCommand: CommandListener = () => {};
  const tabSendMessage = vi.fn(async (..._args: unknown[]) => true);
  vi.stubGlobal('chrome', {
    runtime: {
      id: 'fixture', getURL: () => extension, sendMessage: async () => {},
      onMessage: { addListener: (listener: Listener) => { handle = listener; } },
    },
    storage: { local: { setAccessLevel: async () => {}, get: async () => ({}), set: async () => {}, remove: async () => {} } },
    tabs: {
      query: async () => [tabObj],
      get: async () => tabObj,
      sendMessage: tabSendMessage,
      onUpdated: { addListener: (listener: TabListener) => { onUpdated = listener; } },
      onRemoved: { addListener: () => {} },
    },
    action: { setBadgeBackgroundColor: async () => {}, setBadgeText: async () => {}, setIcon: async () => {} },
    commands: { onCommand: { addListener: (listener: CommandListener) => { onCommand = listener; } } },
  });
  await import('../src/background/serviceWorker');
  await flushMicrotasks();
  tabSendMessage.mockClear();
  fixture.logins.mockClear();

  const topSender: chrome.runtime.MessageSender = {
    id: 'fixture', documentId: 'top-doc', frameId: 0, url: topUrl + '?private=value#fragment',
    origin: topOrigin, tab: tabObj, documentLifecycle: 'active',
  };
  const sameOriginSender: chrome.runtime.MessageSender = {
    id: 'fixture', documentId: 'same-doc', frameId: 7,
    url: 'https://site.example/frame-sign-in?private=value#fragment',
    origin: topOrigin, tab: tabObj, documentLifecycle: 'active',
  };
  const crossSender: chrome.runtime.MessageSender = {
    id: 'fixture', documentId: 'cross-doc', frameId: 9, url: crossUrl + '?private=value#fragment',
    origin: crossOrigin, tab: tabObj, documentLifecycle: 'active',
  };
  const menuSender = (url: string = tabObj.url ?? topUrl): chrome.runtime.MessageSender => ({
    id: 'fixture', frameId: 99, url: 'chrome-extension://dynamic-session-id/menu.html',
    origin: 'chrome-extension://dynamic-session-id',
    tab: { id: 42, url } as chrome.tabs.Tab,
  });
  function send(message: unknown, from: chrome.runtime.MessageSender = topSender) {
    return new Promise(resolve => {
      if (handle(message, from, resolve) !== true) resolve(undefined);
    });
  }
  return {
    send, tabSendMessage, topSender, sameOriginSender, crossSender, menuSender,
    setTabUrl: (url: string) => { tabObj.url = url; },
    navigate: (url: string) => { tabObj.url = url; onUpdated(42, { url, status: 'loading' }); },
    fireCommand: (command: string) => onCommand(command),
  };
}

afterEach(() => {
  vi.useRealTimers();
  vi.unstubAllGlobals();
});

const tokenA = 'aa'.repeat(16);
const tokenB = 'bb'.repeat(16);

describe('logins inside frames', () => {
  it('same-origin frame fill works through its own frame context', async () => {
    const { send, tabSendMessage, sameOriginSender, menuSender } = await activateWorker();
    const listed = await send({ type: 'matches' }, sameOriginSender) as { ok: boolean; value: { url: string; entries: unknown[] } };
    expect(listed.ok).toBe(true);
    expect(listed.value.url).toBe('https://site.example/frame-sign-in');
    expect(listed.value.entries).toHaveLength(1);
    expect(fixture.logins).toHaveBeenCalledExactlyOnceWith('https://site.example/frame-sign-in');

    expect(await send({ type: 'menuOpen', token: tokenA, kind: 'password' }, sameOriginSender))
      .toEqual({ ok: true, value: true });
    const menuPage = menuSender();
    const listing = await send({ type: 'menuRequest', token: tokenA }, menuPage) as
      { ok: boolean; value: { confirmation?: unknown; entries: unknown[] } };
    expect(listing.ok).toBe(true);
    expect(listing.value.confirmation).toBeUndefined();
    expect(listing.value.entries).toHaveLength(1);

    expect(await send({ type: 'menuSelect', token: tokenA, uuid: fixture.login.uuid, isTrusted: true }, menuPage))
      .toEqual({ ok: true, value: true });
    expect(tabSendMessage).toHaveBeenCalledWith(42, {
      type: 'menuSelect', token: tokenA, uuid: fixture.login.uuid, isTrusted: true,
    }, { frameId: 7, documentId: 'same-doc' });

    const fill = await send({ type: 'fill', uuid: fixture.login.uuid, kind: 'login' }, sameOriginSender) as
      { ok: boolean; value: { username: string; autoSubmit: boolean } };
    expect(fill.ok).toBe(true);
    expect(fill.value.username).toBe('alice');
    expect(fill.value.autoSubmit).toBe(false);
  });

  it('lookups use the frame URL, never the top page URL', async () => {
    const { send, crossSender } = await activateWorker();
    const result = await send({ type: 'matches' }, crossSender) as { ok: boolean; value: { url: string; host: string } };
    expect(result.ok).toBe(true);
    expect(result.value.url).toBe(crossUrl);
    expect(result.value.host).toBe('auth.example');
    expect(fixture.logins).toHaveBeenCalledExactlyOnceWith(crossUrl);
    expect(fixture.logins).not.toHaveBeenCalledWith(topUrl);
  });

  it('cross-origin frame never fills without confirmation', async () => {
    const { send, tabSendMessage, crossSender, menuSender } = await activateWorker();
    const menuPage = menuSender();
    await send({ type: 'menuOpen', token: tokenA, kind: 'password' }, crossSender);

    const listing = await send({ type: 'menuRequest', token: tokenA }, menuPage) as
      { ok: boolean; value: { entries: unknown[]; confirmation?: unknown } };
    expect(listing.value.entries).toEqual([]);
    expect(await send({ type: 'fill', uuid: fixture.login.uuid, kind: 'login' }, crossSender))
      .toEqual({ ok: false });
    expect(await send({ type: 'fill', uuid: fixture.login.uuid, kind: 'otp' }, crossSender))
      .toEqual({ ok: false });
    expect(await send({ type: 'menuSelect', token: tokenA, uuid: fixture.login.uuid, isTrusted: true }, menuPage))
      .toEqual({ ok: false });

    await send({ type: 'menuOpen', token: tokenB, kind: 'new-password' }, crossSender);
    expect(await send(
      { type: 'menuGenerated', token: tokenB, password: 'generated-fixture-pass', isTrusted: true }, menuPage,
    )).toEqual({ ok: false });

    const relayed = tabSendMessage.mock.calls.map(call => (call[1] as { type?: string })?.type);
    expect(relayed).not.toContain('menuSelect');
    expect(relayed).not.toContain('menuGenerated');
  });

  it('confirmation shows both origins and lists nothing before it', async () => {
    const { send, crossSender, menuSender } = await activateWorker();
    await send({ type: 'menuOpen', token: tokenA, kind: 'password' }, crossSender);
    const result = await send({ type: 'menuRequest', token: tokenA }, menuSender()) as
      { ok: boolean; value: { confirmation?: { frameOrigin: string; topOrigin: string }; entries: unknown[] } };
    expect(result.ok).toBe(true);
    expect(result.value.confirmation).toEqual({ frameOrigin: crossOrigin, topOrigin });
    expect(result.value.entries).toEqual([]);
    expect(JSON.stringify(result)).toContain(crossOrigin);
    expect(JSON.stringify(result)).toContain(topOrigin);
  });

  it('confirmation is cached per tab until the tab navigates', async () => {
    const { send, crossSender, menuSender, navigate } = await activateWorker();
    const menuPage = menuSender();
    await send({ type: 'menuOpen', token: tokenA, kind: 'password' }, crossSender);
    // An untrusted confirmation click grants nothing.
    expect(await send({ type: 'menuConfirm', token: tokenA, isTrusted: false }, menuPage)).toEqual({ ok: false });
    expect(await send({ type: 'fill', uuid: fixture.login.uuid, kind: 'login' }, crossSender)).toEqual({ ok: false });

    expect(await send({ type: 'menuConfirm', token: tokenA, isTrusted: true }, menuPage)).toEqual({ ok: true, value: true });
    const listing = await send({ type: 'menuRequest', token: tokenA }, menuPage) as
      { ok: boolean; value: { confirmation?: unknown; entries: unknown[] } };
    expect(listing.value.confirmation).toBeUndefined();
    expect(listing.value.entries).toHaveLength(1);
    const fill = await send({ type: 'fill', uuid: fixture.login.uuid, kind: 'login' }, crossSender) as
      { ok: boolean; value: { username: string } };
    expect(fill.ok).toBe(true);
    expect(fill.value.username).toBe('alice');

    navigate('https://site.example/other');
    await send({ type: 'menuOpen', token: tokenB, kind: 'password' }, crossSender);
    const again = await send({ type: 'menuRequest', token: tokenB }, menuSender()) as
      { ok: boolean; value: { confirmation?: unknown; entries: unknown[] } };
    expect(again.value.confirmation).toEqual({ frameOrigin: crossOrigin, topOrigin });
    expect(again.value.entries).toEqual([]);
    expect(await send({ type: 'fill', uuid: fixture.login.uuid, kind: 'login' }, crossSender)).toEqual({ ok: false });
  });

  it('opaque, sandboxed and data: frames are rejected', async () => {
    const { send, crossSender } = await activateWorker();
    const rejected: chrome.runtime.MessageSender[] = [
      { ...crossSender, origin: 'null' },                                            // opaque origin
      { ...crossSender, origin: 'null', url: 'null' },                               // sandboxed (origin serialises as null)
      { ...crossSender, origin: 'null', url: 'data:text/html;base64,PHNjcmlwdD4=' }, // data:
      { ...crossSender, url: 'blob:https://auth.example/1234' },                     // blob:
      { ...crossSender, origin: topOrigin, url: 'about:blank' },                     // about:
      { ...crossSender, origin: 'http://auth.example', url: 'http://auth.example/sign-in' }, // cross-origin http:
    ];
    for (const from of rejected) {
      expect(await send({ type: 'matches' }, from)).toBeUndefined();
    }
    expect(fixture.logins).not.toHaveBeenCalled();
  });

  it('fill-login targets only the top frame', async () => {
    const { tabSendMessage, fireCommand } = await activateWorker();
    fireCommand('fill-login');
    await flushMicrotasks();
    expect(tabSendMessage).toHaveBeenCalledExactlyOnceWith(42, {
      type: 'frameFill', expectedUrl: topUrl, uuid: fixture.login.uuid,
    }, { frameId: 0 });
    expect(fixture.logins).toHaveBeenCalledWith(topUrl);
    expect(fixture.logins).not.toHaveBeenCalledWith(crossUrl);
  });

  it('fill-login ignores cross-origin frames when only the frame has a login', async () => {
    const { tabSendMessage, fireCommand } = await activateWorker();
    fixture.logins.mockImplementation(async (url: string) => url === crossUrl ? [fixture.login] : []);
    fireCommand('fill-login');
    await flushMicrotasks();
    expect(tabSendMessage).not.toHaveBeenCalled();
    expect(fixture.logins).toHaveBeenCalledWith(topUrl);
    expect(fixture.logins).not.toHaveBeenCalledWith(crossUrl);
  });

  it('menuDismiss (confirmation Cancel) closes the menu in its exact frame', async () => {
    const { send, tabSendMessage, crossSender, menuSender } = await activateWorker();
    await send({ type: 'menuOpen', token: tokenA, kind: 'password' }, crossSender);
    tabSendMessage.mockClear();
    expect(await send({ type: 'menuDismiss', token: tokenA }, menuSender())).toEqual({ ok: true, value: true });
    expect(tabSendMessage).toHaveBeenCalledWith(42, {
      type: 'menuControl', token: tokenA, control: 'dismiss',
    }, { frameId: 9, documentId: 'cross-doc' });
  });

  it('a message from a different frame than the stored context is rejected', async () => {
    const { send, topSender, sameOriginSender, menuSender } = await activateWorker();
    // Menu bound to the top frame's context: a menu page under another top
    // origin in the same tab id is refused.
    await send({ type: 'menuOpen', token: tokenA, kind: 'password' }, topSender);
    expect((await send({ type: 'menuRequest', token: tokenA }, menuSender('https://other.example/page')) as { ok?: boolean } | undefined)?.ok)
      .not.toBe(true);

    // Draft created by the top frame: another frame in the same tab and
    // origin cannot read, dismiss or save it.
    const submitted = await send({ type: 'submit', username: 'alice', password: 'fresh-fixture' }, topSender) as
      { ok: boolean; value: { token: string } };
    expect(submitted.ok).toBe(true);
    const token = submitted.value.token;
    expect(await send({ type: 'draft' }, sameOriginSender)).toEqual({ ok: true, value: null });
    expect(await send({ type: 'dismiss', token }, sameOriginSender)).toEqual({ ok: true, value: null });
    expect(await send(
      { type: 'save', token, title: 'Example', username: 'alice', password: 'fresh-fixture' }, sameOriginSender,
    )).toEqual({ ok: true, value: null });
    expect(fixture.save).not.toHaveBeenCalled();
    // The owning frame can still read it afterwards.
    const own = await send({ type: 'draft' }, topSender) as { ok: boolean; value: { token: string } | null };
    expect(own.value?.token).toBe(token);
  });
});
