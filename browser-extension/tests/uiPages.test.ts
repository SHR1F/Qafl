// @vitest-environment jsdom

import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';

function stubMatchMedia() {
  vi.stubGlobal('matchMedia', () => ({
    matches: false,
    media: '',
    onchange: null,
    addEventListener: vi.fn(),
    removeEventListener: vi.fn(),
    addListener: vi.fn(),
    removeListener: vi.fn(),
    dispatchEvent: vi.fn(),
  }));
}

async function flush(ticks = 6): Promise<void> {
  for (let i = 0; i < ticks; i++) await new Promise(resolve => setTimeout(resolve, 0));
}

describe('inline menu and save prompt UI regressions', () => {
  beforeEach(() => {
    vi.resetModules();
    document.body.innerHTML = '';
    document.documentElement.removeAttribute('dir');
    document.documentElement.removeAttribute('lang');
    stubMatchMedia();
  });

  afterEach(() => {
    vi.restoreAllMocks();
    vi.unstubAllGlobals();
    vi.useRealTimers();
  });

  it('inline menu (Arabic RTL): sets dir="ltr" on OTP codes, password previews, and caption bdi tokens', async () => {
    window.location.hash = '#token=tok-otp&kind=otp&url=https%3A%2F%2Fexample.com%2F2fa&lang=ar';
    document.body.innerHTML = '<div id="menu"><div id="entries"></div><p id="status"></p></div>';

    let onMessageCb: ((msg: unknown) => void) | undefined;
    const sendMessage = vi.fn(async (msg: { type: string }): Promise<unknown> => {
      if (msg.type === 'getSession') {
        return { ok: true, value: { connection: { kind: 'unlocked', databases: ['Vault'] }, protocol: 2, compatibility: 'ok' } };
      }
      if (msg.type === 'menuLogins') {
        return {
          ok: true,
          value: {
            mode: 'open',
            matches: [{
              uuid: 'u1', title: 'Example', username: 'alice@example.com', url: 'https://example.com/',
              group: '', database: 'Vault', hasTotp: true, hasPasskey: false, favorite: false, expired: false,
            }],
            others: [],
          },
        };
      }
      if (msg.type === 'secrets') {
        return { ok: true, value: { uuid: 'u1', totp: '123456', totpPeriod: 30, totpRemaining: 20 } };
      }
      return { ok: true, value: {} };
    });

    vi.stubGlobal('chrome', {
      runtime: {
        id: 'ext-1',
        sendMessage,
        onMessage: { addListener: (cb: (msg: unknown) => void) => { onMessageCb = cb; } },
      },
      storage: {
        sync: { get: async () => ({ settings: { language: 'ar' } }) },
        onChanged: { addListener: vi.fn() },
      },
    });

    await import('../src/inline/menu');
    await flush();

    expect(document.documentElement.dir).toBe('rtl');
    const otpCode = document.querySelector<HTMLElement>('.otp-code');
    expect(otpCode?.textContent).toBe('123 456');
    expect(otpCode?.dir).toBe('ltr');
    expect(document.querySelectorAll('.otp-box')).toHaveLength(1);

    // Session locking while the menu is open updates it to the locked state cleanly.
    sendMessage.mockImplementation(async (msg: { type: string }) => {
      if (msg.type === 'getSession') {
        return { ok: true, value: { connection: { kind: 'locked' }, protocol: 1, compatibility: 'ok' } };
      }
      return { ok: false, error: 'Vault is locked' };
    });
    onMessageCb?.({ type: 'sessionChanged', session: { connection: { kind: 'locked' }, protocol: 1, compatibility: 'ok' } });
    await flush();
    expect(document.querySelectorAll('.locked-row')).toHaveLength(1);
    expect(document.querySelectorAll('.otp-box')).toHaveLength(0);

    // Trigger pagehide cleanup so interval stops before test ends.
    window.dispatchEvent(new Event('pagehide'));
  });

  it('inline menu (Arabic RTL): sets dir="ltr" on generated password preview and username/host bdi elements', async () => {
    window.location.hash = '#token=tok-gen&kind=newPassword&url=https%3A%2F%2Fexample.com%2Fsignup&lang=ar';
    document.body.innerHTML = '<div id="menu"><div id="entries"></div><p id="status"></p></div>';

    vi.stubGlobal('chrome', {
      runtime: {
        id: 'ext-1',
        sendMessage: vi.fn(async (msg: { type: string }) => {
          if (msg.type === 'getSession') {
            return { ok: true, value: { connection: { kind: 'unlocked', databases: ['Vault'] }, protocol: 2, compatibility: 'ok' } };
          }
          if (msg.type === 'menuLogins') {
            return {
              ok: true,
              value: {
                mode: 'open',
                matches: [{
                  uuid: 'u1', title: 'Example', username: 'alice@example.com', url: 'https://example.com/',
                  group: '', database: 'Vault', hasTotp: false, hasPasskey: false, favorite: false, expired: false,
                }],
                others: [],
              },
            };
          }
          if (msg.type === 'generate') {
            return { ok: true, value: { password: 'Ab3!xYz9-example', strengthBits: 110 } };
          }
          return { ok: true, value: {} };
        }),
        onMessage: { addListener: vi.fn() },
      },
      storage: {
        sync: { get: async () => ({ settings: { language: 'ar' } }) },
        onChanged: { addListener: vi.fn() },
      },
    });

    await import('../src/inline/menu');
    await flush();

    const preview = document.querySelector<HTMLElement>('.password-preview');
    expect(preview?.dir).toBe('ltr');
    const bdis = Array.from(document.querySelectorAll<HTMLElement>('.entry-row small.row-caption bdi'));
    expect(bdis.map(el => el.textContent)).toEqual(['alice@example.com']);
    expect(bdis.every(el => el.dir === 'ltr')).toBe(true);
    window.dispatchEvent(new Event('pagehide'));
  });

  it('save prompt: applies Arabic RTL from hash, isolates LTR inputs, prevents duplicate render, and handles saved:false', async () => {
    window.location.hash = '#token=tok-prompt&lang=ar';
    document.body.innerHTML = '<div id="prompt"></div>';

    const posted: unknown[] = [];
    vi.spyOn(window, 'postMessage').mockImplementation(data => { posted.push(data); });

    let resolveGroups!: (val: unknown) => void;
    let groupCalls = 0;
    let onStorageChanged: ((changes: Record<string, chrome.storage.StorageChange>, area: string) => void) | undefined;
    const sendMessage = vi.fn((msg: { type: string }) => {
      if (msg.type === 'saveTargets') return Promise.resolve({ ok: true, value: [] });
      if (msg.type === 'groups') {
        groupCalls++;
        if (groupCalls === 1) {
          return new Promise(resolve => { resolveGroups = resolve; });
        }
        return Promise.resolve({ ok: true, value: [{ name: 'Browser', uuid: 'g1', path: 'Browser' }] });
      }
      if (msg.type === 'getSession') return Promise.resolve({ ok: true, value: { connection: { kind: 'unlocked', databases: ['Main'] } } });
      if (msg.type === 'saveLogin') {
        return Promise.resolve({ ok: true, value: { saved: false } });
      }
      return Promise.resolve({ ok: true, value: {} });
    });

    vi.stubGlobal('chrome', {
      runtime: { id: 'ext-1', sendMessage },
      storage: {
        sync: { get: async () => ({ settings: { language: 'ar' } }) },
        onChanged: {
          addListener: (cb: (changes: Record<string, chrome.storage.StorageChange>, area: string) => void) => {
            onStorageChanged = cb;
          },
        },
      },
    });

    await import('../src/prompt/prompt');
    // RTL applied immediately from hash param before async loadSettings finishes.
    expect(document.documentElement.dir).toBe('rtl');
    await flush(2);

    // Deliver draft from parent window (starts render #1, paused on resolveGroups).
    const draftEvent = new MessageEvent('message', {
      data: {
        type: 'qafl:prompt-draft',
        token: 'tok-prompt',
        draft: { site: 'example.com', url: 'https://example.com/login', username: 'alice', password: 'secret' },
      },
    });
    Object.defineProperty(draftEvent, 'source', { value: window });
    window.dispatchEvent(draftEvent);
    await flush(3);

    // The language changes twice while the vault's folders are still on their way.
    onStorageChanged?.({ settings: { newValue: { language: 'en' } } }, 'sync');
    onStorageChanged?.({ settings: { newValue: { language: 'ar' } } }, 'sync');
    await flush();

    // The card is drawn once, in the last language.
    resolveGroups({ ok: true, value: [{ name: 'Browser', uuid: 'g1', path: 'Browser' }] });
    await flush();

    const saveButtons = document.querySelectorAll<HTMLButtonElement>('button.primary');
    expect(saveButtons).toHaveLength(1);
    const pwInput = document.querySelector<HTMLInputElement>('input[type="password"]');
    const userInput = document.querySelector<HTMLInputElement>('input.tech[type="text"]');
    expect(pwInput?.dir).toBe('ltr');
    expect(userInput?.dir).toBe('ltr');
    const headingBdi = document.querySelector<HTMLElement>('.prompt-site');
    expect(headingBdi?.textContent).toBe('example.com');
    expect(headingBdi?.dir).toBe('ltr');

    // Clicking Save when desktop refuses ({ saved: false }) must show error and NOT close the card.
    posted.length = 0;
    saveButtons[0].click();
    await flush(8);
    expect(posted.some(m => (m as { type?: string })?.type === 'qafl:prompt-close')).toBe(false);
    expect(saveButtons[0].disabled).toBe(false);
    expect(document.querySelector('#prompt-status')?.textContent).toBeTruthy();
  });
});
