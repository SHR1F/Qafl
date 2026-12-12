import { afterEach, describe, expect, it, vi } from 'vitest';
import type { SessionState } from '../src/shared/contract';

const fixture = vi.hoisted(() => {
  const state: SessionState = {
    connection: { kind: 'unlocked', databases: ['Vault'] },
    desktopVersion: '1.2.1',
    protocol: 2,
    compatibility: 'ok',
  };
  const summary = {
    uuid: 'fixture-id', title: 'Example', username: 'alice', url: 'https://site.example/sign-in',
    group: '', database: 'Vault', hasTotp: false, hasPasskey: false, favorite: false, expired: false,
  };
  return {
    state,
    summary,
    siteLogins: vi.fn(async () => [summary]),
    locked: false,
    unlocks: 0,
  };
});

vi.mock('../src/background/session', () => ({
  Session: class {
    clipboardClearSeconds = 30;
    constructor() {}
    async init() {
      return fixture.state;
    }
    async refresh() {
      return fixture.state;
    }
    async associate() {
      return fixture.state;
    }
    async unlock() {
      fixture.unlocks += 1;
      fixture.state = { ...fixture.state, connection: { kind: 'unlocked', databases: ['Vault'] } };
      return fixture.state;
    }
    siteLogins = fixture.siteLogins;
    summaryFor = () => fixture.summary;
    async entrySecrets(uuid: string) {
      return { uuid, username: 'alice', password: 'fixture-secret' };
    }
    async search() {
      return [fixture.summary];
    }
    async popupHome() {
      return { forSite: [fixture.summary], favorites: [], recent: [] };
    }
    async secretValue() {
      return 'fixture-secret';
    }
    async groups() {
      return [];
    }
    async saveLogin() {}
    async showEntry() {}
    async findForSave() {
      return [];
    }
    getState() {
      return fixture.state;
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
  fixture.locked = false;
  fixture.unlocks = 0;
  fixture.state = { ...fixture.state, connection: { kind: 'unlocked', databases: ['Vault'] } };
  fixture.siteLogins.mockImplementation(async () => fixture.locked ? [] : [fixture.summary]);
  let onCommand: CommandListener = () => {};
  const tabSendMessage = vi.fn(async () => true);
  const openPopup = vi.fn(async () => {});
  const storageSet = vi.fn(async () => {});
  vi.stubGlobal('chrome', {
    runtime: {
      id: 'fixture', getURL: () => extension, sendMessage: vi.fn(async () => {}),
      onMessage: { addListener: () => {} },
    },
    storage: {
      local: {
        get: async () => ({}), set: storageSet, remove: async () => {},
      },
      sync: { get: async () => ({}), set: async () => {} },
    },
    tabs: {
      query: async () => [tab],
      get: async () => tab,
      sendMessage: tabSendMessage,
      onUpdated: { addListener: () => {} },
      onRemoved: { addListener: () => {} },
    },
    action: { openPopup },
    commands: { onCommand: { addListener: (listener: CommandListener) => { onCommand = listener; } } },
  });
  vi.stubGlobal('navigator', { clipboard: { writeText: vi.fn(async () => {}), readText: vi.fn(async () => '') } });
  await import('../src/background/serviceWorker');
  tabSendMessage.mockClear();
  storageSet.mockClear();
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
  it('fill-login fills the best match for the active tab and, by default, signs in', async () => {
    const { fire, tabSendMessage } = await activateWorker();
    fire('fill-login');
    await vi.waitFor(() => expect(tabSendMessage).toHaveBeenCalled());
    // The shortcut is a pick: "Sign in automatically" (on by default) asks the page to press Sign in.
    expect(tabSendMessage).toHaveBeenCalledExactlyOnceWith(42, {
      type: 'fill', uuid: fixture.summary.uuid, username: 'alice', password: 'fixture-secret', submit: true,
    }, { frameId: 0 });
  });

  it('fill-login does nothing when there is no match', async () => {
    const { fire, tabSendMessage } = await activateWorker();
    fixture.locked = true;
    fire('fill-login');
    await flush();
    await flush();
    expect(tabSendMessage).not.toHaveBeenCalled();
  });

  it('fill-login on a locked vault unlocks it in the desktop, then fills', async () => {
    const { fire, tabSendMessage } = await activateWorker();
    fixture.state = { ...fixture.state, connection: { kind: 'locked' } };
    fire('fill-login');
    await vi.waitFor(() => expect(tabSendMessage).toHaveBeenCalled());
    expect(fixture.unlocks).toBe(1);
    expect(tabSendMessage).toHaveBeenCalledWith(42, expect.objectContaining({ type: 'fill', uuid: fixture.summary.uuid }), { frameId: 0 });
  });

  it('generate-password sets the popupView storage flag and opens the popup', async () => {
    const { fire, storageSet, openPopup } = await activateWorker();
    fire('generate-password');
    await vi.waitFor(() => expect(openPopup).toHaveBeenCalled());
    expect(storageSet).toHaveBeenCalledWith({ popupView: 'generator' });
    expect(openPopup).toHaveBeenCalledExactlyOnceWith();
  });
});
