// @vitest-environment jsdom

import { beforeAll, describe, expect, it, vi } from 'vitest';
import { defaults } from '../src/shared/messages';
import type { FrameMessage } from '../src/shared/messages';

let connection: 'locked' | 'disconnected' = 'locked';
let stateListener: ((message: FrameMessage, sender: { id: string }) => void) | undefined;

function viewState() {
  return { connection, vaultName: 'Vault', id: 'pair', settings: { ...defaults } };
}

const sendMessage = vi.fn(async (message: { type: string }) => {
  if (message.type === 'matches') {
    return {
      ok: true,
      value: { entries: [], url: 'https://site.example/sign-in', host: 'site.example', tabId: 42, state: viewState() },
    };
  }
  return { ok: true, value: viewState() };
});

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
      sendMessage,
      onMessage: { addListener: (listener: typeof stateListener) => { stateListener = listener; } },
      openOptionsPage: async () => {},
    },
    storage: { local: { get: async () => ({}), remove: async () => {}, set: async () => {} } },
    tabs: {
      get: async () => ({ id: 42, title: 'Example sign in' }),
      onActivated: { addListener: () => {} }, onUpdated: { addListener: () => {} },
    },
  });
  await import('../src/popup/popup');
  await vi.waitFor(() => expect(document.getElementById('connection-action')).toBeTruthy());
});

describe('popup connection states', () => {
  it('focuses the single Unlock Qafl action by default while locked', () => {
    const action = document.getElementById('connection-action')!;
    expect(action.textContent).toContain('Unlock Qafl');
    expect(document.activeElement).toBe(action);
    expect(document.querySelector('#panel')?.textContent).toContain('Unlock your vault in Qafl Desktop');
  });

  it('explains how to reach the desktop app and focuses Retry while disconnected', async () => {
    connection = 'disconnected';
    stateListener?.({ type: 'stateChanged', state: viewState() }, { id: 'fixture' });
    await vi.waitFor(() => expect(document.querySelector('#panel')?.textContent)
      .toContain('Open Qafl Desktop and enable Browser Integration'));
    const action = document.getElementById('connection-action')!;
    expect(action.textContent).toContain('Retry');
    await vi.waitFor(() => expect(document.activeElement).toBe(action));
  });
});
