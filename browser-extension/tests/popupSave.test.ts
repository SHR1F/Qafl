// @vitest-environment jsdom

import { beforeAll, describe, expect, it, vi } from 'vitest';
import { defaults } from '../src/shared/messages';

const state = {
  connection: 'connected', vaultName: 'Vault', id: 'pair', settings: { ...defaults },
};
const sendMessage = vi.fn(async (message: { type: string }) => {
  if (message.type === 'matches') {
    return {
      ok: true,
      value: {
        entries: [{ uuid: 'uuid-alice', title: 'Example', username: 'alice@example.test', hasOtp: false, expired: false }],
        url: 'https://site.example/sign-in', host: 'site.example', tabId: 42, state,
      },
    };
  }
  if (message.type === 'save') return { ok: true, value: true };
  return { ok: true, value: state };
});

function keydown(element: HTMLElement, key: string) {
  element.dispatchEvent(new KeyboardEvent('keydown', { bubbles: true, cancelable: true, key }));
}

function setInput(input: HTMLInputElement, value: string) {
  input.value = value;
  input.dispatchEvent(new Event('input', { bubbles: true }));
}

beforeAll(async () => {
  vi.resetModules();
  document.body.innerHTML = '<header id="toolbar"></header><nav id="tabs" role="tablist"></nav>'
    + '<main id="panel"></main><div id="feedback" role="status" aria-live="polite" hidden></div>';
  vi.stubGlobal('matchMedia', () => ({
    matches: false, media: '', onchange: null,
    addEventListener: () => {}, removeEventListener: () => {},
    addListener: () => {}, removeListener: () => {}, dispatchEvent: () => true,
  }));
  Object.defineProperty(navigator, 'clipboard', { value: { writeText: async () => {} }, configurable: true });
  Object.defineProperty(window, 'close', { value: vi.fn(), configurable: true });
  vi.stubGlobal('chrome', {
    runtime: {
      id: 'fixture', getURL: (path: string) => 'chrome-extension://fixture/' + path,
      sendMessage, onMessage: { addListener: () => {} }, openOptionsPage: async () => {},
    },
    storage: { local: { get: async () => ({}), remove: async () => {}, set: async () => {} } },
    tabs: {
      get: async () => ({ id: 42, title: 'Example sign in' }),
      onActivated: { addListener: () => {} }, onUpdated: { addListener: () => {} },
    },
  });
  await import('../src/popup/popup');
  await vi.waitFor(() => expect(document.getElementById('save-new')).toBeTruthy());
});

describe('popup save a new login', () => {
  it('prefills the site title and saves through the existing save message', async () => {
    keydown(document.getElementById('save-new')!, 'Enter');
    await vi.waitFor(() => expect(document.getElementById('save-form')).toBeTruthy());
    const title = document.querySelector<HTMLInputElement>('#save-title')!;
    const username = document.querySelector<HTMLInputElement>('#save-username')!;
    const password = document.querySelector<HTMLInputElement>('#save-password')!;
    expect(title.value).toBe('Example sign in');
    expect(document.activeElement).toBe(username);

    setInput(username, 'new-user@example.test');
    setInput(password, 'new-fixture-password');
    keydown(password, 'Enter');
    await vi.waitFor(() => expect(sendMessage).toHaveBeenCalledWith({
      type: 'save', token: '', title: 'Example sign in',
      username: 'new-user@example.test', password: 'new-fixture-password',
    }));
    await vi.waitFor(() => expect(document.getElementById('save-form')).toBeNull());
    expect(document.querySelector('#feedback')?.textContent).toContain('Login saved');
  });
});
