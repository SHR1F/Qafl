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
  },
}));

const extension = 'chrome-extension://fixture/';
const signInUrl = 'https://site.example/sign-in';
const accountUrl = 'https://site.example/account';

type Listener = (message: unknown, sender: chrome.runtime.MessageSender, respond: (r: unknown) => void) => unknown;

async function activateWorker() {
  vi.resetModules();
  vi.clearAllMocks();
  vi.useFakeTimers();
  fixture.logins.mockImplementation(async () => [fixture.login]);
  const tabObj = { id: 42, url: signInUrl } as chrome.tabs.Tab;
  let handle: Listener = () => {};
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
      onUpdated: { addListener: () => {} },
      onRemoved: { addListener: () => {} },
    },
    action: { setBadgeBackgroundColor: async () => {}, setBadgeText: async () => {}, setIcon: async () => {} },
  });
  await import('../src/background/serviceWorker');
  for (let i = 0; i < 20; i++) await Promise.resolve();
  tabSendMessage.mockClear();
  fixture.logins.mockClear();

  const senderFor = (documentId: string, url: string, tabUrl: string): chrome.runtime.MessageSender => ({
    id: 'fixture', documentId, frameId: 0, url, origin: 'https://site.example',
    tab: { id: 42, url: tabUrl } as chrome.tabs.Tab, documentLifecycle: 'active',
  });
  const popupSender: chrome.runtime.MessageSender = {
    id: 'fixture', url: extension + 'popup.html', origin: extension.slice(0, -1),
  };
  function send(message: unknown, from: chrome.runtime.MessageSender) {
    return new Promise(resolve => {
      if (handle(message, from, resolve) !== true) resolve(undefined);
    });
  }
  return { send, senderFor, popupSender, tabSendMessage };
}

afterEach(() => {
  vi.useRealTimers();
  vi.unstubAllGlobals();
});

describe('save draft held until the login succeeds', () => {
  it('navigation success: the draft is held for the next page, which asks for it', async () => {
    const { send, senderFor, tabSendMessage } = await activateWorker();
    const signIn = senderFor('sign-in-doc', signInUrl, signInUrl);
    const submitted = await send({ type: 'submit', username: 'alice', password: 'fresh-fixture' }, signIn) as
      { ok: boolean; value: { token: string; username: string; password: string } };
    // Creation is unchanged: the submitting document gets the draft back and
    // is told one is available; showing it is the content script's decision
    // (submitOutcome.test.ts covers holding it until a success signal).
    expect(submitted.ok).toBe(true);
    expect(submitted.value.username).toBe('alice');
    expect(tabSendMessage).toHaveBeenCalledWith(42, { type: 'draftAvailable' }, { frameId: 0 });

    const nextPage = senderFor('account-doc', accountUrl, accountUrl);
    const draft = await send({ type: 'draft' }, nextPage) as
      { ok: boolean; value: { token: string; username: string; password: string } | null };
    expect(draft.ok).toBe(true);
    expect(draft.value?.token).toBe(submitted.value.token);
    expect(draft.value?.password).toBe(submitted.value.password);
  });

  it('save disabled: no draft is created, so no prompt can be shown', async () => {
    const { send, senderFor, popupSender } = await activateWorker();
    const prefs = await send({ type: 'preferences', patch: { save: false } }, popupSender) as
      { ok: boolean; value: { settings: { save: boolean } } };
    expect(prefs.ok).toBe(true);
    expect(prefs.value.settings.save).toBe(false);

    const signIn = senderFor('sign-in-doc', signInUrl, signInUrl);
    expect(await send({ type: 'submit', username: 'alice', password: 'fresh-fixture' }, signIn)).toEqual({ ok: false });
    expect(fixture.logins).not.toHaveBeenCalled();
    expect(await send({ type: 'draft' }, signIn)).toEqual({ ok: true, value: null });
  });

  it('an identical saved login creates no draft on submit', async () => {
    const { send, senderFor } = await activateWorker();
    const signIn = senderFor('sign-in-doc', signInUrl, signInUrl);
    // fixture login is alice/fixture-secret: resubmitting it verbatim must
    // not produce a save offer (pre-existing condition, kept).
    expect(await send({ type: 'submit', username: 'alice', password: fixture.login.password }, signIn))
      .toEqual({ ok: false });
    expect(await send({ type: 'draft' }, signIn)).toEqual({ ok: true, value: null });
  });
});
