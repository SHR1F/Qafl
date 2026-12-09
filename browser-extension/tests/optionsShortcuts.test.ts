// @vitest-environment jsdom

import { beforeAll, describe, expect, it, vi } from 'vitest';
import { defaults } from '../src/shared/messages';

const create = vi.fn(async () => {});

beforeAll(async () => {
  vi.resetModules();
  document.body.innerHTML = '<main id="settings"></main><aside id="feedback" hidden></aside>';
  vi.stubGlobal('matchMedia', () => ({
    matches: false, media: '', onchange: null,
    addEventListener: () => {}, removeEventListener: () => {},
    addListener: () => {}, removeListener: () => {}, dispatchEvent: () => true,
  }));
  const state = { connection: 'connected', vaultName: 'Vault', id: 'pair', settings: { ...defaults } };
  vi.stubGlobal('chrome', {
    runtime: {
      id: 'fixture', getURL: (path: string) => 'chrome-extension://fixture/' + path,
      sendMessage: async () => ({ ok: true, value: state }),
      onMessage: { addListener: () => {} },
    },
    storage: { local: { get: async () => ({}), set: async () => {}, remove: async () => {} } },
    tabs: { create },
    commands: {
      getAll: async () => [
        { name: '_execute_action', shortcut: 'Ctrl+Shift+L', description: 'Open Qafl popup' },
        { name: 'fill-login', shortcut: 'Ctrl+Shift+U', description: 'Fill best matching Qafl login' },
        { name: 'generate-password', shortcut: '', description: 'Open Qafl password generator' },
      ],
    },
  });
  await import('../src/options/options');
  await vi.waitFor(() => expect(document.querySelector('.shortcut-key')?.textContent).toBe('Ctrl+Shift+L'));
});

describe('options keyboard shortcuts', () => {
  it('shows the current commands from chrome.commands.getAll', () => {
    const text = document.querySelector('#settings')?.textContent ?? '';
    expect(text).toContain('Keyboard shortcuts');
    expect(text).toContain('Open the Qafl popup');
    expect(text).toContain('Ctrl+Shift+L');
    expect(text).toContain('Fill the best matching login');
    expect(text).toContain('Ctrl+Shift+U');
    expect(text).toContain('Open the password generator');
    expect(text).toContain('Not set');
  });

  it('opens the browser shortcut settings from the manage button', () => {
    const button = [...document.querySelectorAll<HTMLButtonElement>('button')]
      .find(item => item.textContent?.includes('Open browser shortcut settings'));
    expect(button).toBeTruthy();
    button!.click();
    expect(create).toHaveBeenCalledWith({ url: 'chrome://extensions/shortcuts' });
  });
});
