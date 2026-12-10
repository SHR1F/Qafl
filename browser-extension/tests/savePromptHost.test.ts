// @vitest-environment jsdom

import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import { showSavePrompt } from '../src/content/ui/savePrompt';
import type { SaveDraft } from '../src/shared/contract';

const EXT = 'chrome-extension://fixture';
const draft: SaveDraft = {
  site: 'example.com', url: 'https://example.com/login', username: 'alice', password: 'secret-1',
};

let sent: Record<string, unknown>[];

beforeEach(() => {
  document.body.innerHTML = '';
  sent = [];
  vi.stubGlobal('chrome', {
    runtime: {
      id: 'fixture',
      getURL: (path: string) => EXT + '/' + path,
      sendMessage: async (message: Record<string, unknown>) => { sent.push(message); return { ok: true, value: undefined }; },
    },
  });
  Object.defineProperty(window, 'innerWidth', { value: 1024, configurable: true });
  Object.defineProperty(window, 'innerHeight', { value: 768, configurable: true });
});

afterEach(() => {
  document.querySelector('iframe')?.remove();
  vi.restoreAllMocks();
});

describe('save prompt host', () => {
  it('shows a 360px prompt iframe at the top-trailing corner, 16px from edges', () => {
    showSavePrompt(draft);
    const iframe = document.querySelector<HTMLIFrameElement>('iframe')!;
    expect(iframe.src).toContain('prompt.html#');
    expect(iframe.style.width).toBe('360px');
    expect(iframe.style.top).toBe('16px');
    expect(iframe.style.left).toBe('648px'); // 1024 - 360 - 16 (LTR trailing = right)
  });

  it('sends the draft to the iframe on load, never in the URL', () => {
    showSavePrompt(draft);
    const iframe = document.querySelector<HTMLIFrameElement>('iframe')!;
    expect(iframe.src).not.toContain('alice');
    expect(iframe.src).not.toContain('secret-1');
    const post = vi.spyOn(iframe.contentWindow!, 'postMessage');
    iframe.dispatchEvent(new Event('load'));
    expect(post).toHaveBeenCalledWith(
      expect.objectContaining({ type: 'qafl:prompt-draft', draft }),
      EXT,
    );
  });

  it('closing from the prompt page removes the iframe and sends promptDone', () => {
    showSavePrompt(draft);
    const iframe = document.querySelector<HTMLIFrameElement>('iframe')!;
    const token = new URLSearchParams(iframe.src.split('#')[1]).get('token')!;
    const event = new MessageEvent('message', {
      data: { type: 'qafl:prompt-close', token }, origin: EXT,
    });
    Object.defineProperty(event, 'source', { value: iframe.contentWindow });
    window.dispatchEvent(event);
    expect(document.querySelector('iframe')).toBeNull();
    expect(sent).toContainEqual({ type: 'promptDone', token });
  });

  it('ignores close messages from other origins', () => {
    showSavePrompt(draft);
    const iframe = document.querySelector<HTMLIFrameElement>('iframe')!;
    const token = new URLSearchParams(iframe.src.split('#')[1]).get('token')!;
    const event = new MessageEvent('message', {
      data: { type: 'qafl:prompt-close', token }, origin: 'https://evil.test',
    });
    Object.defineProperty(event, 'source', { value: iframe.contentWindow });
    window.dispatchEvent(event);
    expect(document.querySelector('iframe')).toBeTruthy();
    expect(sent.some(m => m.type === 'promptDone')).toBe(false);
  });
});
