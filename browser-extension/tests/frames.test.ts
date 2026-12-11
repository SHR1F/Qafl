import { afterEach, describe, expect, it, vi } from 'vitest';
import { extensionOrigin, frameOrigin, messageFromFrame } from '../src/content/ui/frames';

/**
 * Chromium serves web-accessible pages listed with use_dynamic_url from a
 * per-session dynamic URL, which is what runtime.getURL returns, but the
 * document inside runs at the extension's real origin. Messages from the
 * menu and the save card carry that real origin.
 */

const ID = 'gdnodhclpbldnmepjfikjbghfkcnkpnn';
const DYNAMIC = 'chrome-extension://507d1b75-571e-4993-8c96-0c7c52ece339';

function stubChrome(id: string, base: string): void {
  vi.stubGlobal('chrome', { runtime: { id, getURL: (path: string) => base + '/' + path } });
}

function event(origin: string, source: unknown): MessageEvent {
  return { origin, source } as unknown as MessageEvent;
}

afterEach(() => {
  vi.unstubAllGlobals();
});

describe('extension iframe origins', () => {
  it('targets the real extension origin when getURL hands out a dynamic URL', () => {
    stubChrome(ID, DYNAMIC);
    expect(extensionOrigin()).toBe(DYNAMIC);
    expect(frameOrigin()).toBe('chrome-extension://' + ID);
  });

  it('accepts messages from our own frame at the real origin, and nothing else', () => {
    stubChrome(ID, DYNAMIC);
    const contentWindow = {};
    const iframe = { contentWindow } as unknown as HTMLIFrameElement;
    expect(messageFromFrame(event('chrome-extension://' + ID, contentWindow), iframe)).toBe(true);
    expect(messageFromFrame(event(DYNAMIC, contentWindow), iframe)).toBe(true);
    expect(messageFromFrame(event('chrome-extension://' + 'b'.repeat(32), contentWindow), iframe)).toBe(false);
    expect(messageFromFrame(event('https://evil.example', contentWindow), iframe)).toBe(false);
    expect(messageFromFrame(event('chrome-extension://' + ID, {}), iframe)).toBe(false);
    expect(messageFromFrame(event('', contentWindow), iframe)).toBe(false);
  });

  it('Firefox: the moz-extension origin from getURL is the frame origin', () => {
    stubChrome('browser@qafl.app', 'moz-extension://2a1b0c3d-aaaa-4bbb-8ccc-0123456789ab');
    expect(frameOrigin()).toBe('moz-extension://2a1b0c3d-aaaa-4bbb-8ccc-0123456789ab');
  });
});
