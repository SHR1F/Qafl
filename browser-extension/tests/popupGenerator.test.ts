// @vitest-environment jsdom

import { beforeAll, describe, expect, it, vi } from 'vitest';
import { defaults } from '../src/shared/messages';

const state = {
  connection: 'connected', vaultName: 'Vault', id: 'pair', settings: { ...defaults },
};
let stored: Record<string, unknown> = { popupView: 'generator' };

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
      sendMessage: async (message: { type: string }) => message.type === 'matches'
        ? { ok: true, value: { entries: [], url: 'https://site.example/sign-in', host: 'site.example', tabId: 42, state } }
        : { ok: true, value: state },
      onMessage: { addListener: () => {} }, openOptionsPage: async () => {},
    },
    storage: {
      local: {
        get: async (key: string) => ({ [key]: stored[key] }),
        remove: async (key: string) => { delete stored[key]; },
        set: async () => {},
      },
    },
    tabs: {
      get: async () => ({ id: 42, title: 'Example sign in' }),
      onActivated: { addListener: () => {} }, onUpdated: { addListener: () => {} },
    },
  });
  await import('../src/popup/popup');
  await vi.waitFor(() => expect(document.getElementById('generator-copy')).toBeTruthy());
});

describe('popup generator view', () => {
  it('opens on the generator when the generate-password command set the flag, and clears it', () => {
    expect(document.getElementById('tab-generator')?.getAttribute('aria-selected')).toBe('true');
    expect(document.querySelector('.secret-preview')?.textContent?.trim()).toBeTruthy();
    expect(document.activeElement?.id).toBe('generator-copy');
    expect(stored.popupView).toBeUndefined();
  });
});
