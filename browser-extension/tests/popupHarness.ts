// Shared jsdom harness for the popup/options tests: a fake chrome.* surface
// whose sendMessage plays the background side of contract.ts.
import { vi } from 'vitest';
import type {
  EntrySummary,
  GeneratorOptions,
  SessionState,
  Settings,
} from '../src/shared/contract';

export const SETTINGS: Settings = {
  language: 'auto',
  fieldIcon: true,
  openMenuOnFocus: false,
  offerToSave: true,
  autoSignIn: true,
  autoSignInOffSites: [],
  fieldIconOffSites: [],
  neverSaveSites: [],
  clipboardClearSeconds: 30,
  generator: {
    mode: 'password',
    length: 20,
    letters: true,
    digits: true,
    symbols: true,
    avoidLookAlikes: true,
    words: 4,
    separator: '-',
    capitalize: true,
  },
};

export function entry(uuid: string, extra: Partial<EntrySummary> = {}): EntrySummary {
  return {
    uuid,
    title: 'Example',
    username: `${uuid}@example.com`,
    url: 'https://example.com/sign-in',
    group: 'Browser',
    database: 'Main',
    hasTotp: false,
    hasPasskey: false,
    favorite: false,
    expired: false,
    ...extra,
  };
}

export function unlockedSession(extra: Partial<SessionState> = {}): SessionState {
  return {
    connection: { kind: 'unlocked', databases: ['Main'] },
    desktopVersion: '2.8.0',
    protocol: 2,
    compatibility: 'ok',
    ...extra,
  };
}

export interface FakeBackground {
  sendMessage: ReturnType<typeof vi.fn>;
  calls: (type: string) => Record<string, unknown>[];
  dispatch: (session: SessionState) => void;
  setSession: (session: SessionState) => void;
  onConnect: () => SessionState;
  onUnlock: () => SessionState;
}

export function fakeBackground(handlers: {
  session: () => SessionState;
  settings?: Settings;
  home?: unknown;
  search?: (query: string) => EntrySummary[];
  secrets?: (uuid: string, fields: string[]) => unknown;
  generate?: (options: GeneratorOptions) => { password: string; strengthBits: number };
  onConnect?: () => SessionState;
  onUnlock?: () => SessionState;
  saveLogin?: () => Promise<{ saved: boolean }>;
}): FakeBackground {
  let currentSettings: Settings = structuredClone(handlers.settings ?? SETTINGS);
  let listener: ((message: unknown) => void) | undefined;
  const sendMessage = vi.fn(async (message: { type: string }) => {
    const reply = (value: unknown) => ({ ok: true, value });
    switch (message.type) {
      case 'getSession':
        return reply(handlers.session());
      case 'getSettings':
        return reply(structuredClone(currentSettings));
      case 'setSettings': {
        const patch = (message as unknown as { patch: Partial<Settings> }).patch;
        currentSettings = { ...currentSettings, ...patch };
        return reply(structuredClone(currentSettings));
      }
      case 'popupHome':
        return reply(handlers.home ?? { site: 'example.com', forSite: [], favorites: [], recent: [] });
      case 'search': {
        const { query } = message as unknown as { query: string };
        return reply(handlers.search ? handlers.search(query) : []);
      }
      case 'secrets': {
        const { uuid, fields } = message as unknown as { uuid: string; fields: string[] };
        return reply(handlers.secrets ? handlers.secrets(uuid, fields) : { uuid });
      }
      case 'copy':
        return reply({ clearsInSeconds: 30 });
      case 'armClipboardClear':
        return reply({ clearsInSeconds: 30 });
      case 'fillTab':
      case 'fillGenerated':
        return reply({ filled: true });
      case 'openInQafl':
        return reply({});
      case 'openAndFill':
        return reply({ opened: true });
      case 'saveLogin':
        return reply(handlers.saveLogin ? await handlers.saveLogin() : { saved: true });
      case 'connect':
        return reply(handlers.onConnect ? handlers.onConnect() : handlers.session());
      case 'lock':
        return reply({ ...handlers.session(), connection: { kind: 'locked' } });
      case 'unlock':
        return reply(handlers.onUnlock ? handlers.onUnlock() : handlers.session());
      case 'generate': {
        const { options } = message as unknown as { options: GeneratorOptions };
        return reply(
          handlers.generate
            ? handlers.generate(options)
            : { password: 'Ab3#xY9kLm2$pQ7wZx4vN8sD', strengthBits: 96 },
        );
      }
      default:
        return reply({});
    }
  });
  return {
    sendMessage,
    calls: (type: string) =>
      sendMessage.mock.calls.map(([m]) => m as Record<string, unknown>).filter(m => m.type === type),
    dispatch: session => listener?.({ type: 'sessionChanged', session }),
    setSession: () => {},
    onConnect: () => handlers.session(),
    onUnlock: () => handlers.session(),
    // onMessage capture is wired in installChrome below via a shared slot.
    ...{ __setListener: (fn: (message: unknown) => void) => { listener = fn; } },
  } as FakeBackground & { __setListener: (fn: (message: unknown) => void) => void };
}

export function installChrome(fake: FakeBackground, options: { language?: string } = {}) {
  const writeText = vi.fn(async () => {});
  const close = vi.fn();
  const createTab = vi.fn(async () => {});
  const openOptionsPage = vi.fn(async () => {});
  Object.defineProperty(navigator, 'clipboard', { value: { writeText }, configurable: true });
  Object.defineProperty(window, 'close', { value: close, configurable: true });
  vi.stubGlobal('matchMedia', (query: string) => ({
    matches: false,
    media: query,
    onchange: null,
    addEventListener: () => {},
    removeEventListener: () => {},
    addListener: () => {},
    removeListener: () => {},
    dispatchEvent: () => true,
  }));
  vi.stubGlobal('chrome', {
    runtime: {
      id: 'fixture',
      getURL: (path: string) => 'chrome-extension://fixture/' + path,
      getManifest: () => ({ version: '1.2.0' }),
      sendMessage: fake.sendMessage,
      onMessage: {
        addListener: (fn: (message: unknown) => void) => {
          (fake as unknown as { __setListener: (f: (m: unknown) => void) => void }).__setListener(fn);
        },
      },
      openOptionsPage,
    },
    i18n: { getUILanguage: () => options.language ?? 'en' },
    tabs: {
      query: async () => [{ id: 7, url: 'https://example.com/sign-in', title: 'Example' }],
      get: async () => ({ id: 7, title: 'Example', url: 'https://example.com/sign-in' }),
      create: createTab,
      onActivated: { addListener: () => {} },
      onUpdated: { addListener: () => {} },
    },
    commands: {
      getAll: async () => [
        { name: '_execute_action', shortcut: 'Ctrl+Shift+L', description: 'Open Qafl popup' },
        { name: 'fill-login', shortcut: 'Ctrl+Shift+U', description: 'Fill best matching Qafl login' },
        { name: 'generate-password', shortcut: '', description: 'Open Qafl password generator' },
      ],
    },
  });
  return { writeText, close, createTab, openOptionsPage };
}

export function mountPopupDom(): void {
  document.body.dataset.state = 'loading';
  document.body.innerHTML =
    '<div id="popup-shell" class="popup-shell">'
    + '<header id="popup-header">'
    + '<span id="popup-mark" class="popup-mark" aria-hidden="true"></span>'
    + '<div class="search-box">'
    + '<span id="search-icon" class="search-icon" aria-hidden="true"></span>'
    + '<input id="popup-search" type="search" autocomplete="off" spellcheck="false">'
    + '<kbd id="search-kbd" class="search-kbd" aria-hidden="true">/</kbd>'
    + '<button id="search-clear" type="button" class="search-clear" tabindex="-1" hidden></button>'
    + '</div>'
    + '<div class="header-actions">'
    + '<button id="open-generator" type="button" class="header-icon-btn" aria-pressed="false"></button>'
    + '<button id="new-item" type="button" class="header-add-btn"></button>'
    + '<div class="menu-anchor">'
    + '<button id="header-menu-btn" type="button" class="header-icon-btn" aria-haspopup="menu" aria-expanded="false" aria-controls="header-menu"></button>'
    + '<div id="header-menu" class="popover-menu" role="menu" hidden></div>'
    + '</div>'
    + '</div>'
    + '</header>'
    + '<div id="popup-notice" hidden></div>'
    + '<main id="popup-body">'
    + '<aside id="popup-list-pane"><div id="popup-list"></div></aside>'
    + '<section id="popup-detail"></section>'
    + '</main>'
    + '</div>'
    + '<section id="popup-state" class="popup-state" hidden></section>'
    + '<div id="popup-toast" role="status" aria-live="polite" hidden></div>';
}

export function keydown(target: HTMLElement, init: KeyboardEventInit): void {
  target.dispatchEvent(new KeyboardEvent('keydown', { bubbles: true, cancelable: true, ...init }));
}

export function typeSearch(value: string): HTMLInputElement {
  const search = document.querySelector<HTMLInputElement>('#popup-search')!;
  search.focus();
  search.value = value;
  search.dispatchEvent(new Event('input', { bubbles: true }));
  return search;
}

export async function flush(): Promise<void> {
  await new Promise(resolve => setTimeout(resolve, 0));
}
