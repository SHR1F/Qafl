// @vitest-environment jsdom

import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import { PageScanner } from '../src/content/detect/scanner';
import { startPasskeyRelay } from '../src/content/passkeyRelay';
import { closeSavePrompt, showSavePrompt } from '../src/content/ui/savePrompt';
import { setUiLanguage } from '../src/content/ui/strings';

const EXT = 'chrome-extension://fixture';

describe('content script lifecycle and safety regressions', () => {
  const sent: Record<string, unknown>[] = [];

  beforeEach(() => {
    sent.length = 0;
    document.body.innerHTML = '';
    vi.spyOn(HTMLElement.prototype, 'getBoundingClientRect').mockImplementation(
      () => new DOMRect(10, 10, 200, 36),
    );
    vi.stubGlobal('chrome', {
      runtime: {
        id: 'fixture',
        getURL: (path: string) => EXT + '/' + path,
        sendMessage: async (message: Record<string, unknown>) => {
          sent.push(message);
          return { ok: true, value: null };
        },
      },
    });
  });

  afterEach(() => {
    closeSavePrompt({ notify: false });
    setUiLanguage('en');
    vi.restoreAllMocks();
    vi.unstubAllGlobals();
  });

  it('PageScanner: avoids duplicate visual listeners without MutationObserver and ignores callbacks after stop()', () => {
    const origMO = globalThis.MutationObserver;
    vi.stubGlobal('MutationObserver', undefined);
    try {
      const addSpy = vi.spyOn(document, 'addEventListener');
      const queued: Array<() => void> = [];
      const onScan = vi.fn();
      document.body.innerHTML = '<form><input type="password"></form>';
      const scanner = new PageScanner(document, onScan, {
        scheduleIdle: cb => { queued.push(cb); },
      });

      scanner.start();
      const listenerCountAfterFirst = addSpy.mock.calls.length;
      scanner.start();
      // Second start() must be a no-op even when MutationObserver is absent.
      expect(addSpy.mock.calls.length).toBe(listenerCountAfterFirst);

      // Schedule a visual scan then stop() before the idle callback fires.
      const input = document.querySelector('input')!;
      input.dispatchEvent(new Event('transitionend', { bubbles: true }));
      expect(queued).toHaveLength(1);
      onScan.mockClear();
      scanner.stop();
      queued[0]();
      expect(onScan).not.toHaveBeenCalled();
    } finally {
      vi.stubGlobal('MutationObserver', origMO);
    }
  });

  it('PageScanner: finds a sign-in added inside a web component, and its next step', async () => {
    const onScan = vi.fn();
    const scanner = new PageScanner(document, onScan);
    scanner.start();
    const kinds = () => scanner.snapshot?.fields.map(field => field.kind);

    const card = document.createElement('section');
    const root = card.attachShadow({ mode: 'open' });
    document.body.append(card);
    // Drawn after the component was added, as web components do.
    root.innerHTML = '<form><input type="email" autocomplete="username"><button>Next</button></form>';
    await vi.waitFor(() => expect(kinds()).toEqual(['username']));

    root.innerHTML = '<form><input type="password" autocomplete="current-password"><button>Sign in</button></form>';
    await vi.waitFor(() => expect(kinds()).toEqual(['password']));
    scanner.stop();
  });

  it('PageScanner: resumes observing mutations when restarted after stop() (bfcache pageshow)', async () => {
    const onScan = vi.fn();
    document.body.innerHTML = '<div id="app"></div>';
    const scanner = new PageScanner(document, onScan);
    scanner.start();
    scanner.stop();
    onScan.mockClear();

    scanner.start();
    expect(onScan).toHaveBeenCalledTimes(1);
    onScan.mockClear();

    const form = document.createElement('form');
    const pw = document.createElement('input');
    pw.type = 'password';
    pw.autocomplete = 'current-password';
    form.append(pw);
    document.getElementById('app')!.append(form);

    await new Promise(resolve => setTimeout(resolve, 20));
    expect(onScan).toHaveBeenCalled();
    expect(scanner.snapshot?.kinds).toContain('password');
    scanner.stop();
  });

  it('savePrompt: replacing an open prompt does not send promptDone and passes lang in iframe hash', () => {
    setUiLanguage('ar');
    showSavePrompt({ site: 'example.com', url: 'https://example.com/login', username: 'alice', password: 'p1' });
    const first = document.querySelector<HTMLIFrameElement>('iframe')!;
    expect(new URLSearchParams(first.src.split('#')[1]).get('lang')).toBe('ar');

    // Replacing with a newer draft must NOT notify promptDone (which would clear the new draft).
    showSavePrompt({ site: 'example.com', url: 'https://example.com/login', username: 'alice', password: 'p2' });
    expect(sent.some(m => m.type === 'promptDone')).toBe(false);
    expect(document.querySelectorAll('iframe')).toHaveLength(1);

    // Explicit user close DOES send promptDone.
    closeSavePrompt();
    expect(sent.some(m => m.type === 'promptDone')).toBe(true);
  });

  it('passkeyRelay: replies null instead of throwing on unserializable circular publicKey payloads', async () => {
    type Handler = ((event: MessageEvent<unknown>) => void) | null;
    class FakePort {
      onmessage: Handler = null;
      peer?: FakePort;
      postMessage(data: unknown): void {
        queueMicrotask(() => this.peer?.onmessage?.({ data } as MessageEvent<unknown>));
      }
      close(): void {}
    }
    class FakeMessageChannel {
      port1 = new FakePort();
      port2 = new FakePort();
      constructor() {
        this.port1.peer = this.port2;
        this.port2.peer = this.port1;
      }
    }
    vi.stubGlobal('MessageChannel', FakeMessageChannel);

    const postSpy = vi.spyOn(window, 'postMessage').mockImplementation(() => {});
    startPasskeyRelay();
    expect(postSpy).toHaveBeenCalledTimes(1);
    const [offer, , transfer] = postSpy.mock.calls[0] as unknown as [
      { nonce: string }, string, [FakePort],
    ];
    const port2 = transfer[0];
    const replyPromise = new Promise<{ nonce: string; id: string; credential: unknown }>(resolve => {
      port2.onmessage = event => resolve(event.data as { nonce: string; id: string; credential: unknown });
    });

    const circular: Record<string, unknown> = {
      challenge: 'AAECAwQFBgcICQoLDA0ODw',
    };
    circular.self = circular;
    const reqId = 'aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa';
    port2.postMessage({ nonce: offer.nonce, id: reqId, op: 'get', publicKey: circular });

    const reply = await replyPromise;
    expect(reply).toEqual({ nonce: offer.nonce, id: reqId, credential: null });
    port2.close();
  });
});
