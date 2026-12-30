// @vitest-environment jsdom
// Copyright (C) 2026 Qafl contributors
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program.  If not, see <http://www.gnu.org/licenses/>.

import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import { startPasskeyRelay, type PasskeyRelay } from '../src/content/passkeyRelay';
import { base64url } from '../src/protocol/encoding';

/**
 * A page that lets the person pick a passkey from its sign-in field (conditional mediation), with
 * both halves of the bridge running: the page's own world and the content script's relay.
 */

class Port {
  onmessage: ((event: { data: unknown }) => void) | null = null;
  peer!: Port;
  postMessage(data: unknown): void {
    queueMicrotask(() => this.peer.onmessage?.({ data: structuredClone(data) }));
  }
}

const challenge = Uint8Array.of(1, 2, 3);
const native = vi.fn();
let sent: Record<string, unknown>[] = [];
let answer: unknown = null;
let relay: PasskeyRelay;
let browserSignal: AbortSignal | undefined;
let settleBrowser: { resolve(value: unknown): void; reject(error: unknown): void };

async function assertion(id = Uint8Array.of(7, 8, 9)) {
  const hash = new Uint8Array(await crypto.subtle.digest('SHA-256', new TextEncoder().encode(location.hostname)));
  const auth = new Uint8Array(37);
  auth.set(hash);
  auth[32] = 5;
  return {
    id: base64url(id), type: 'public-key', authenticatorAttachment: 'platform',
    response: {
      clientDataJSON: base64url(new TextEncoder().encode(JSON.stringify({
        type: 'webauthn.get', challenge: base64url(challenge), origin: location.origin, crossOrigin: false,
      }))),
      authenticatorData: base64url(auth), signature: 'AQ', userHandle: '', clientExtensionResults: {},
    },
  };
}

const get = (options: object = {}) => navigator.credentials.get({
  mediation: 'conditional', publicKey: { challenge, rpId: location.hostname }, ...options,
} as CredentialRequestOptions);
const settle = () => new Promise(resolve => setTimeout(resolve, 5));

beforeEach(async () => {
  vi.resetModules();
  sent = [];
  answer = null;
  native.mockReset();
  native.mockImplementation((options: CredentialRequestOptions) => new Promise((resolve, reject) => {
    browserSignal = options.signal;
    settleBrowser = { resolve, reject };
    options.signal?.addEventListener('abort', () => reject(options.signal!.reason));
  }));
  vi.stubGlobal('PublicKeyCredential', class {});
  vi.stubGlobal('AuthenticatorAssertionResponse', class {});
  vi.stubGlobal('MessageChannel', class {
    port1 = new Port();
    port2 = new Port();
    constructor() {
      this.port1.peer = this.port2;
      this.port2.peer = this.port1;
    }
  });
  vi.stubGlobal('chrome', {
    runtime: { sendMessage: async (message: Record<string, unknown>) => { sent.push(message); return { ok: true, value: answer }; } },
  });
  Object.defineProperty(window, 'isSecureContext', { value: true, configurable: true });
  Object.defineProperty(window, 'origin', { value: location.origin, configurable: true });
  Object.defineProperty(navigator, 'credentials', { value: { get: native, create: native }, configurable: true });
  let listener: ((event: unknown) => void) | undefined;
  const add = window.addEventListener.bind(window);
  vi.spyOn(window, 'addEventListener').mockImplementation(((type: string, handler: EventListener, options?: unknown) => {
    if (type === 'message') listener = handler as unknown as (event: unknown) => void;
    else add(type, handler, options as AddEventListenerOptions);
  }) as typeof window.addEventListener);
  vi.spyOn(window, 'postMessage').mockImplementation(((data: unknown, _origin: string, ports: unknown[]) => {
    listener?.({ data, ports, isTrusted: true, source: window, origin: location.origin });
  }) as unknown as typeof window.postMessage);
  await import('../src/content/passkeysMain');
  relay = startPasskeyRelay();
});

afterEach(() => {
  vi.restoreAllMocks();
  vi.unstubAllGlobals();
});

describe('a passkey picked from the field', () => {
  it('nothing is asked of the desktop until the person chooses, and the browser\'s own list keeps working', async () => {
    expect(relay.offered()).toBe(false);
    const page = get();
    await settle();
    expect(native).toHaveBeenCalledTimes(1);
    expect(relay.offered()).toBe(true);
    expect(sent).toHaveLength(0);
    settleBrowser.resolve({ id: 'from-the-browser' });
    expect(await page).toEqual({ id: 'from-the-browser' });
    await settle();
    expect(relay.offered()).toBe(false);
    expect(await relay.use()).toBe(false);
    expect(sent).toHaveLength(0);
  });

  it('choosing it answers the page with what the desktop signed, and closes the browser\'s list', async () => {
    const page = get();
    await settle();
    answer = await assertion();
    expect(await relay.use()).toBe(true);
    const credential = await page as PublicKeyCredential;
    expect(credential.id).toBe(base64url(Uint8Array.of(7, 8, 9)));
    expect(sent).toEqual([expect.objectContaining({ type: 'passkey', action: 'passkeys-get' })]);
    expect(browserSignal!.aborted).toBe(true);
    await settle();
    expect(relay.offered()).toBe(false);
  });

  it('a no in the desktop app leaves the page waiting, so it can be chosen again', async () => {
    let settled = false;
    void get().then(() => { settled = true; }, () => { settled = true; });
    await settle();
    expect(await relay.use()).toBe(false);
    await settle();
    expect(settled).toBe(false);
    expect(relay.offered()).toBe(true);
  });

  it('an answer signed for something else, or for a passkey the page did not list, never reaches the page', async () => {
    let settled = false;
    const page = get({ publicKey: { challenge, rpId: location.hostname, allowCredentials: [{ type: 'public-key', id: Uint8Array.of(1) }] } });
    void page.then(() => { settled = true; }, () => { settled = true; });
    await settle();
    answer = await assertion();
    await relay.use();
    await settle();
    expect(settled).toBe(false);
  });

  it('when the page takes its question back, the offer goes too', async () => {
    const controller = new AbortController();
    const page = get({ signal: controller.signal });
    await settle();
    controller.abort(new Error('gone'));
    await expect(page).rejects.toThrow('gone');
    await settle();
    expect(relay.offered()).toBe(false);
  });

  it('a silent question still goes to the browser alone', async () => {
    void get({ mediation: 'silent' });
    await settle();
    expect(relay.offered()).toBe(false);
    settleBrowser.resolve(null);
  });
});
