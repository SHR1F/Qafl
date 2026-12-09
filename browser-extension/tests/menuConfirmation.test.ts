// @vitest-environment jsdom

import { beforeEach, describe, expect, it, vi } from 'vitest';
import { defaults } from '../src/shared/messages';
import type { MenuListing } from '../src/shared/messages';

const crossOrigin = 'https://auth.example';
const topOrigin = 'https://site.example';
const token = 'aa'.repeat(16);

const confirmedListing: MenuListing = {
  kind: 'password', entries: [{ uuid: 'fixture-id', title: 'Example', username: 'alice', hasOtp: false, expired: false }],
  url: crossOrigin + '/sign-in', host: 'auth.example', tabId: 42,
  state: { connection: 'connected', vaultName: '', id: '', settings: defaults },
};
const confirmationListing: MenuListing = {
  ...confirmedListing, entries: [],
  confirmation: { frameOrigin: crossOrigin, topOrigin },
};

let messages: { type: string }[];

async function loadMenu() {
  vi.resetModules();
  document.body.innerHTML = '<main id="menu"><div id="entries"></div><div id="status"></div></main>';
  window.location.hash = 'token=' + token;
  messages = [];
  let confirmed = false;
  vi.stubGlobal('matchMedia', () => ({
    matches: false, media: '', onchange: null,
    addEventListener: () => {}, removeEventListener: () => {},
    addListener: () => {}, removeListener: () => {}, dispatchEvent: () => true,
  }));
  vi.stubGlobal('chrome', {
    runtime: {
      id: 'fixture',
      sendMessage: async (message: { type: string }) => {
        messages.push(message);
        if (message.type === 'menuConfirm') {
          confirmed = true;
          return { ok: true, value: true };
        }
        if (message.type === 'menuRequest') {
          return { ok: true, value: confirmed ? confirmedListing : confirmationListing };
        }
        return { ok: true, value: true };
      },
    },
  });
  await import('../src/inline/menu');
  await vi.waitFor(() => expect(document.querySelector('#entries')?.textContent).toContain(crossOrigin));
}

function buttonByText(text: string): HTMLButtonElement {
  const button = Array.from(document.querySelectorAll<HTMLButtonElement>('button'))
    .find(candidate => candidate.textContent?.trim() === text);
  if (!button) throw new Error('button not found: ' + text);
  return button;
}

beforeEach(() => {
  vi.unstubAllGlobals();
});

describe('cross-origin confirmation in the inline menu', () => {
  it('shows both origins, lists no login, and does not focus Fill by default', async () => {
    await loadMenu();
    const text = document.querySelector('#entries')?.textContent ?? '';
    expect(text).toContain(`This sign-in form is from ${crossOrigin}, inside ${topOrigin}. Fill it?`);
    expect(text).not.toContain('alice');
    const fill = buttonByText('Fill');
    expect(buttonByText('Cancel')).toBeTruthy();
    expect(document.activeElement).not.toBe(fill);
  });

  // Fill/Cancel click wiring is exercised at the service-worker level in
  // frames.test.ts: jsdom cannot mint isTrusted events, and the menu rightly
  // ignores synthetic clicks (see shadowUi.test.ts).
});
