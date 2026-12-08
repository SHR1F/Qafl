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
const target = 'https://site.example/sign-in';
const origin = 'https://site.example';
const sender: chrome.runtime.MessageSender = {
  id: 'fixture', documentId: 'doc', frameId: 0, url: target + '?private=value#fragment',
  origin, tab: { id: 42, url: target } as chrome.tabs.Tab, documentLifecycle: 'active',
};

async function activateWorker() {
  vi.resetModules();
  vi.clearAllMocks();
  vi.useFakeTimers();
  let handle: (message: unknown, sender: chrome.runtime.MessageSender, respond: (response: unknown) => void) => unknown = () => {};
  const badge = vi.fn(async () => {});
  const storage = vi.fn(async () => {});
  vi.stubGlobal('chrome', {
    runtime: {
      id: 'fixture', getURL: () => extension, sendMessage: async () => {},
      onMessage: { addListener: (listener: typeof handle) => { handle = listener; } },
    },
    storage: { local: { setAccessLevel: async () => {}, get: async () => ({}), set: storage } },
    tabs: {
      query: async () => [sender.tab],
      get: async () => sender.tab,
      sendMessage: async () => true,
      onUpdated: { addListener: () => {} },
      onRemoved: { addListener: () => {} },
    },
    action: {
      setBadgeBackgroundColor: async () => {}, setBadgeText: badge, setIcon: async () => {},
    },
  });
  await import('../src/background/serviceWorker');
  function send(message: unknown, from = sender) {
    return new Promise(resolve => {
      if (handle(message, from, resolve) !== true) resolve(undefined);
    });
  }
  return { send, badge, storage };
}

afterEach(() => {
  vi.useRealTimers();
  vi.unstubAllGlobals();
});

describe('service worker trust boundaries', () => {
  it('serves the inline menu only to our own menu page, in the tab the token was issued for', async () => {
    const { send } = await activateWorker();
    const token = 'ab'.repeat(16);
    expect(await send({ type: 'menuOpen', token, kind: 'password' })).toEqual({ ok: true, value: true });
    // use_dynamic_url: the menu page reports a per-session dynamic origin, not getURL('').
    const menuPage: chrome.runtime.MessageSender = {
      id: 'fixture', frameId: 3, url: `chrome-extension://dynamic-session-id/menu.html#token=${token}`,
      origin: 'chrome-extension://dynamic-session-id', tab: { id: 42, url: target } as chrome.tabs.Tab,
    };
    const rejectedSenders: chrome.runtime.MessageSender[] = [
      sender,                                                            // the web page's content script
      { ...menuPage, tab: { id: 7, url: target } as chrome.tabs.Tab },   // our page, but another tab
      { ...menuPage, url: 'chrome-extension://dynamic-session-id/popup.html' },
      { ...menuPage, id: 'another-extension' },
    ];
    for (const from of rejectedSenders) {
      // Dropped by the router (undefined) or refused by the handler ({ ok: false }): never served.
      expect((await send({ type: 'menuRequest', token }, from) as { ok?: boolean } | undefined)?.ok).not.toBe(true);
    }
    const listing = await send({ type: 'menuRequest', token }, menuPage) as { ok: boolean; value: { kind: string } };
    expect(listing.ok).toBe(true);
    expect(listing.value.kind).toBe('password');
    expect(JSON.stringify(listing)).not.toContain(fixture.login.password);
    expect((await send({ type: 'menuRequest', token: 'cd'.repeat(16) }, menuPage) as { ok?: boolean } | undefined)?.ok)
      .not.toBe(true);
  });

  it('scopes login lookup to the trusted sender and only shows summaries', async () => {
    const { send, badge, storage } = await activateWorker();
    const result = await send({ type: 'matches', url: 'https://another.example' });
    expect(fixture.logins).toHaveBeenCalledExactlyOnceWith(target);
    expect(result).toMatchObject({
      ok: true, value: { url: target, entries: [{ username: 'alice', hasOtp: true }] },
    });
    expect(JSON.stringify(result)).not.toContain('fixture-secret');
    expect(JSON.stringify(result)).not.toContain('654321');
    expect(badge).toHaveBeenLastCalledWith({ tabId: 42, text: '1' });
    expect(storage).not.toHaveBeenCalled();
  });

  it('rejects opaque origins, cross-origin frames, non-web URLs and popup operations from content', async () => {
    const { send } = await activateWorker();
    for (const from of [
      { ...sender, origin: 'null' },
      { ...sender, frameId: 1, origin: 'https://other.example', url: 'https://other.example' },
      { ...sender, documentLifecycle: 'prerender' as const },
      { ...sender, origin: 'file://', url: 'file:///plain.html' },
      { ...sender, origin: 'http://site.example', url: 'http://site.example/sign-in' },
    ]) expect(await send({ type: 'matches' }, from)).toBeUndefined();
    expect(await send({ type: 'copyPassword', uuid: fixture.login.uuid, expectedUrl: target, tabId: 42 }))
      .toEqual({ ok: false });
    expect(fixture.logins).not.toHaveBeenCalled();
  });

  it('scopes OTP retrieval to an existing match and rejects a credential when a lock intervenes', async () => {
    const { send } = await activateWorker();
    expect(await send({ type: 'fill', uuid: 'another', kind: 'otp' })).toEqual({ ok: false });
    expect(fixture.otp).not.toHaveBeenCalled();
    expect(await send({ type: 'fill', uuid: fixture.login.uuid, kind: 'otp' }))
      .toEqual({ ok: true, value: { otp: '654321' } });
    fixture.otp.mockImplementationOnce(async () => {
      fixture.invalidate('locked');
      return '654321';
    });
    expect(await send({ type: 'fill', uuid: fixture.login.uuid, kind: 'otp' })).toEqual({ ok: false });
  });

  it('hands a submission to a same-origin document and wipes the draft and toolbar badge on lock', async () => {
    const { send, badge, storage } = await activateWorker();
    await send({ type: 'matches' });
    await send({ type: 'rememberStep', username: 'alice' });
    await send({ type: 'submit', username: '', password: 'fresh-fixture' });
    const next = { ...sender, documentId: 'next', url: origin + '/account' };
    expect(await send({ type: 'draft' }, next)).toMatchObject({
      ok: true, value: { username: 'alice', updateUsername: 'alice', password: 'fresh-fixture' },
    });
    fixture.invalidate('locked');
    expect(await send({ type: 'draft' }, next)).toEqual({ ok: true, value: null });
    expect(badge).toHaveBeenLastCalledWith({ tabId: 42, text: '' });
    expect(storage).not.toHaveBeenCalled();
  });

  it('uses the trusted WebAuthn origin and blocks cross-frame and unrelated RP requests', async () => {
    const { send } = await activateWorker();
    const message = { type: 'passkey', action: 'passkeys-get', origin: 'https://other.example', publicKey: { challenge: 'AQID' } };
    await send(message, { ...sender, frameId: 1 });
    await send({ ...message, publicKey: { ...message.publicKey, rpId: 'other.example' } });
    expect(fixture.passkey).not.toHaveBeenCalled();
    expect(await send(message)).toEqual({ ok: true, value: { type: 'public-key' } });
    expect(fixture.passkey).toHaveBeenCalledExactlyOnceWith('passkeys-get', origin, { challenge: 'AQID' });
  });
});
