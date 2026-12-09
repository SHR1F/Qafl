// @vitest-environment jsdom

import { beforeAll, describe, expect, it, vi } from 'vitest';
import { defaults } from '../src/shared/messages';

const entries = [
  { uuid: 'uuid-alice', title: 'Example', username: 'alice@example.test', hasOtp: false, expired: false },
  { uuid: 'uuid-bob', title: 'Example', username: 'bob@example.test', hasOtp: false, expired: false },
  { uuid: 'uuid-carol', title: 'Other', username: 'carol@example.test', hasOtp: false, expired: false },
];
const passwords: Record<string, string> = {
  'uuid-alice': 'alice-fixture-password', 'uuid-bob': 'bob-fixture-password', 'uuid-carol': 'carol-fixture-password',
};
const state = {
  connection: 'connected', vaultName: 'Vault', id: 'pair', settings: { ...defaults },
};
const sendMessage = vi.fn(async (message: { type: string; uuid?: string }) => {
  switch (message.type) {
    case 'matches':
      return { ok: true, value: { entries, url: 'https://site.example/sign-in', host: 'site.example', tabId: 42, state } };
    case 'popupFill': return { ok: true, value: true };
    case 'copyPassword': return { ok: true, value: passwords[message.uuid ?? ''] };
    case 'save': return { ok: true, value: true };
    case 'armClipboardClear': return { ok: true, value: true };
    default: return { ok: true, value: state };
  }
});
const writeText = vi.fn(async () => {});
const close = vi.fn();
let storageValues: Record<string, unknown> = {};

function keydown(target: HTMLElement, init: KeyboardEventInit) {
  target.dispatchEvent(new KeyboardEvent('keydown', { bubbles: true, cancelable: true, ...init }));
}

function activeUuid() {
  return document.querySelector<HTMLElement>('.login[data-active="true"]')?.dataset.uuid;
}

beforeAll(async () => {
  vi.resetModules();
  storageValues = {};
  document.body.innerHTML = '<header id="toolbar"></header><nav id="tabs" role="tablist"></nav>'
    + '<main id="panel"></main><div id="feedback" role="status" aria-live="polite" hidden></div>';
  vi.stubGlobal('matchMedia', () => ({
    matches: false, media: '', onchange: null,
    addEventListener: () => {}, removeEventListener: () => {},
    addListener: () => {}, removeListener: () => {}, dispatchEvent: () => true,
  }));
  Object.defineProperty(navigator, 'clipboard', { value: { writeText }, configurable: true });
  Object.defineProperty(window, 'close', { value: close, configurable: true });
  vi.stubGlobal('chrome', {
    runtime: {
      id: 'fixture', getURL: (path: string) => 'chrome-extension://fixture/' + path,
      sendMessage, onMessage: { addListener: () => {} }, openOptionsPage: async () => {},
    },
    storage: {
      local: {
        get: async (key: string) => ({ [key]: storageValues[key] }),
        remove: async (key: string) => { delete storageValues[key]; },
        set: async (values: Record<string, unknown>) => { Object.assign(storageValues, values); },
      },
    },
    tabs: {
      get: async () => ({ id: 42, title: 'Example sign in' }),
      onActivated: { addListener: () => {} }, onUpdated: { addListener: () => {} },
    },
  });
  await import('../src/popup/popup');
  await vi.waitFor(() => expect(document.querySelectorAll('.login')).toHaveLength(3));
});

describe('popup keyboard navigation', () => {
  it('starts focused in the filter with the first login selected', () => {
    const search = document.querySelector<HTMLInputElement>('#search')!;
    expect(document.activeElement).toBe(search);
    expect(activeUuid()).toBe('uuid-alice');
    expect(search.getAttribute('aria-activedescendant')).toBe('login-option-0');
  });

  it('filters while typing and moves the selection with the arrow keys', () => {
    const search = document.querySelector<HTMLInputElement>('#search')!;
    search.focus();
    search.value = 'bob';
    search.dispatchEvent(new Event('input', { bubbles: true }));
    expect(document.querySelectorAll('.login')).toHaveLength(1);
    expect(activeUuid()).toBe('uuid-bob');

    search.value = '';
    search.dispatchEvent(new Event('input', { bubbles: true }));
    expect(document.querySelectorAll('.login')).toHaveLength(3);
    expect(activeUuid()).toBe('uuid-alice');

    keydown(search, { key: 'ArrowDown' });
    expect(activeUuid()).toBe('uuid-bob');
    keydown(search, { key: 'ArrowDown' });
    expect(activeUuid()).toBe('uuid-carol');
    keydown(search, { key: 'ArrowUp' });
    expect(activeUuid()).toBe('uuid-bob');
    expect(document.querySelector<HTMLInputElement>('#search')?.getAttribute('aria-activedescendant'))
      .toBe('login-option-1');
    expect(document.activeElement?.id).toBe('search');
  });

  it('copies the selected password with Ctrl+C and arms the clipboard clear', async () => {
    const search = document.querySelector<HTMLInputElement>('#search')!;
    sendMessage.mockClear();
    writeText.mockClear();
    keydown(search, { key: 'c', ctrlKey: true });
    await vi.waitFor(() => expect(writeText).toHaveBeenCalledWith(passwords['uuid-bob']));
    await vi.waitFor(() => expect(sendMessage).toHaveBeenCalledWith({
      type: 'armClipboardClear', hash: expect.stringMatching(/^[0-9a-f]{64}$/),
    }));
    expect(sendMessage.mock.calls.some(([message]) => message.type === 'copyPassword'
      && (message as { uuid?: string }).uuid === 'uuid-bob')).toBe(true);
  });

  it('copies the selected username with Ctrl+B without arming a clear', async () => {
    const search = document.querySelector<HTMLInputElement>('#search')!;
    sendMessage.mockClear();
    writeText.mockClear();
    keydown(search, { key: 'b', ctrlKey: true });
    await vi.waitFor(() => expect(writeText).toHaveBeenCalledWith('bob@example.test'));
    await flush();
    expect(sendMessage.mock.calls.some(([message]) => message.type === 'armClipboardClear')).toBe(false);
  });

  it('fills the selected login with Enter', async () => {
    const search = document.querySelector<HTMLInputElement>('#search')!;
    sendMessage.mockClear();
    close.mockClear();
    keydown(search, { key: 'Enter' });
    await vi.waitFor(() => expect(sendMessage).toHaveBeenCalledWith(expect.objectContaining({
      type: 'popupFill', uuid: 'uuid-bob', expectedUrl: 'https://site.example/sign-in', tabId: 42,
    })));
    await vi.waitFor(() => expect(close).toHaveBeenCalled());
  });

  it('clears the filter on the first Escape and closes on the second', () => {
    const search = document.querySelector<HTMLInputElement>('#search')!;
    close.mockClear();
    search.focus();
    search.value = 'ali';
    search.dispatchEvent(new Event('input', { bubbles: true }));
    expect(document.querySelectorAll('.login')).toHaveLength(1);

    keydown(search, { key: 'Escape' });
    expect(search.value).toBe('');
    expect(document.querySelectorAll('.login')).toHaveLength(3);
    expect(close).not.toHaveBeenCalled();

    keydown(search, { key: 'Escape' });
    expect(close).toHaveBeenCalledTimes(1);
  });
});

async function flush() {
  await new Promise(resolve => setTimeout(resolve, 0));
}
