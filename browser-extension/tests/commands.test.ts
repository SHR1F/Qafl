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
const tab = { id: 42, url: target } as chrome.tabs.Tab;

type CommandListener = (command: string) => unknown;

async function activateWorker() {
  vi.resetModules();
  vi.clearAllMocks();
  let onCommand: CommandListener = () => {};
  const tabSendMessage = vi.fn(async () => true);
  const openPopup = vi.fn(async () => {});
  const storageSet = vi.fn(async () => {});
  vi.stubGlobal('chrome', {
    runtime: {
      id: 'fixture', getURL: () => extension, sendMessage: async () => {},
      onMessage: { addListener: () => {} },
    },
    storage: {
      local: {
        setAccessLevel: async () => {}, get: async () => ({}), set: storageSet, remove: async () => {},
      },
    },
    tabs: {
      query: async () => [tab],
      get: async () => tab,
      sendMessage: tabSendMessage,
      onUpdated: { addListener: () => {} },
      onRemoved: { addListener: () => {} },
    },
    action: {
      setBadgeBackgroundColor: async () => {}, setBadgeText: async () => {}, setIcon: async () => {},
      openPopup,
    },
    commands: { onCommand: { addListener: (listener: CommandListener) => { onCommand = listener; } } },
  });
  await import('../src/background/serviceWorker');
  tabSendMessage.mockClear();
  storageSet.mockClear();
  // Let the init pass settle so later assertions only cover the command.
  await flush();
  tabSendMessage.mockClear();
  storageSet.mockClear();
  return { fire: (command: string) => onCommand(command), tabSendMessage, openPopup, storageSet };
}

async function flush() {
  await new Promise(resolve => setTimeout(resolve, 0));
  await Promise.resolve();
}

afterEach(() => {
  vi.unstubAllGlobals();
});

describe('browser-wide commands', () => {
  it('fill-login sends the first match through the existing frameFill path, without the password', async () => {
    const { fire, tabSendMessage } = await activateWorker();
    fire('fill-login');
    await vi.waitFor(() => expect(tabSendMessage).toHaveBeenCalled());
    expect(tabSendMessage).toHaveBeenCalledExactlyOnceWith(42, {
      type: 'frameFill', expectedUrl: target, uuid: fixture.login.uuid,
    }, { frameId: 0 });
    expect(JSON.stringify(tabSendMessage.mock.calls)).not.toContain(fixture.login.password);
  });

  it('fill-login does nothing when the vault is locked', async () => {
    const { fire, tabSendMessage } = await activateWorker();
    fixture.invalidate('locked');
    await flush();
    tabSendMessage.mockClear();
    fixture.logins.mockClear();
    fire('fill-login');
    await flush();
    await flush();
    expect(tabSendMessage).not.toHaveBeenCalled();
    expect(fixture.logins).not.toHaveBeenCalled();
  });

  it('generate-password asks the popup to open on the generator view', async () => {
    const { fire, storageSet, openPopup } = await activateWorker();
    fire('generate-password');
    await vi.waitFor(() => expect(openPopup).toHaveBeenCalled());
    expect(storageSet).toHaveBeenCalledWith({ popupView: 'generator' });
    expect(openPopup).toHaveBeenCalledExactlyOnceWith();
  });
});
