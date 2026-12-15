import { afterEach, describe, expect, it, vi } from 'vitest';
import {
  armBackgroundTimer, clearIfHashMatches, clipboardDigest, clipboardTarget,
  CLIPBOARD_PENDING_KEY, copyWithAutoClear, reconcilePendingClipboardClear,
  recordPendingClipboardClear,
} from '../src/shared/clipboard';
import type { ClipboardPort, ClipboardStorageLike } from '../src/shared/clipboard';
import { armClear, handleOffscreenMessage } from '../src/background/offscreen';

function memoryPort(initial = ''): ClipboardPort & { value: string } {
  const port = {
    value: initial,
    readText: async () => port.value,
    writeText: async (next: string) => {
      port.value = next;
    },
  };
  return port;
}

describe('clipboard auto-clear', () => {
  afterEach(() => {
    vi.useRealTimers();
    vi.unstubAllGlobals();
  });

  it('hashes values with SHA-256 hex', async () => {
    expect(await clipboardDigest('')).toBe(
      'e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855',
    );
    expect(await clipboardDigest('written-secret')).toMatch(/^[0-9a-f]{64}$/);
  });

  it('clears only when the clipboard still holds the written value', async () => {
    const port = memoryPort('written-secret');
    const hash = await clipboardDigest('written-secret');
    expect(await clearIfHashMatches(hash, port)).toBe(true);
    expect(port.value).toBe('');
  });

  it('does not clear when the user copied something else', async () => {
    const port = memoryPort('user-copied-something-else');
    const hash = await clipboardDigest('written-secret');
    expect(await clearIfHashMatches(hash, port)).toBe(false);
    expect(port.value).toBe('user-copied-something-else');
  });

  it('never clears when the clipboard cannot be read', async () => {
    const port: ClipboardPort = {
      readText: async () => {
        throw new Error('denied');
      },
      writeText: vi.fn(async () => {}),
    };
    expect(await clearIfHashMatches(await clipboardDigest('x'), port)).toBe(false);
    expect(port.writeText).not.toHaveBeenCalled();
  });

  it('background-page path (Firefox): writes directly and arms by hash', async () => {
    const writeDirect = vi.fn(async () => {});
    const armBackgroundClear = vi.fn();
    const seconds = await copyWithAutoClear('secret-value', {
      seconds: 30,
      target: 'background',
      writeViaOffscreen: vi.fn(async () => {
        throw new Error('must not be used');
      }),
      writeDirect,
      armBackgroundClear,
    });
    expect(seconds).toBe(30);
    expect(writeDirect).toHaveBeenCalledExactlyOnceWith('secret-value');
    expect(armBackgroundClear).toHaveBeenCalledExactlyOnceWith(await clipboardDigest('secret-value'), 30_000);
  });

  it('offscreen path (Chromium): writes through the offscreen document with hash and delay', async () => {
    const writeViaOffscreen = vi.fn(async (_value: string, _hash: string, _delay: number) => true);
    const seconds = await copyWithAutoClear('secret-value', {
      seconds: 45,
      target: 'offscreen',
      writeViaOffscreen,
      writeDirect: vi.fn(async () => {
        throw new Error('must not be used');
      }),
      armBackgroundClear: vi.fn(() => {
        throw new Error('must not be used');
      }),
    });
    expect(seconds).toBe(45);
    expect(writeViaOffscreen).toHaveBeenCalledExactlyOnceWith(
      'secret-value', await clipboardDigest('secret-value'), 45_000,
    );
  });

  it('fails when the offscreen write cannot be confirmed', async () => {
    await expect(copyWithAutoClear('secret-value', {
      seconds: 30,
      target: 'offscreen',
      writeViaOffscreen: async () => false,
      writeDirect: async () => {},
      armBackgroundClear: () => {},
    })).rejects.toThrow('Clipboard unavailable');
  });

  it('seconds=0 copies without arming a clear', async () => {
    const armBackgroundClear = vi.fn();
    const writeViaOffscreen = vi.fn(async () => true);
    const seconds = await copyWithAutoClear('secret-value', {
      seconds: 0,
      target: 'background',
      writeViaOffscreen,
      writeDirect: async () => {},
      armBackgroundClear,
    });
    expect(seconds).toBe(0);
    expect(armBackgroundClear).not.toHaveBeenCalled();
    await copyWithAutoClear('secret-value', {
      seconds: 0,
      target: 'offscreen',
      writeViaOffscreen,
      writeDirect: async () => {},
      armBackgroundClear,
    });
    expect(writeViaOffscreen).toHaveBeenCalledExactlyOnceWith('secret-value', '', 0);
  });

  it('background timer clears at the deadline only if unchanged', async () => {
    vi.useFakeTimers();
    const port = memoryPort('written-secret');
    // Injected digest keeps the fake-timer test on microtasks only.
    const fakeDigest = async (value: string) => 'digest:' + value;
    armBackgroundTimer(await fakeDigest('written-secret'), 1000, port, fakeDigest);
    await vi.advanceTimersByTimeAsync(999);
    expect(port.value).toBe('written-secret');
    await vi.advanceTimersByTimeAsync(1);
    expect(port.value).toBe('');
  });

  it('background timer leaves a newer user copy alone', async () => {
    vi.useFakeTimers();
    const port = memoryPort('written-secret');
    armBackgroundTimer(await clipboardDigest('written-secret'), 1000, port);
    port.value = 'copied-later-by-user';
    await vi.advanceTimersByTimeAsync(1000);
    expect(port.value).toBe('copied-later-by-user');
  });

  it('target follows offscreen availability', () => {
    expect(clipboardTarget(true)).toBe('offscreen');
    expect(clipboardTarget(false)).toBe('background');
  });

  it('persists only hash + deadline and reconciles overdue or remaining clears after worker wake', async () => {
    const data = new Map<string, unknown>();
    const storage: ClipboardStorageLike = {
      get: async key => ({ [key]: data.get(key) }),
      set: async items => { for (const [k, v] of Object.entries(items)) data.set(k, v); },
      remove: async keys => { for (const k of [keys].flat()) data.delete(k); },
    };
    const hash = await clipboardDigest('super-secret-password');
    await recordPendingClipboardClear(storage, hash, 30_000, () => 1_000);
    expect(JSON.stringify(data.get(CLIPBOARD_PENDING_KEY))).not.toContain('super-secret-password');
    expect(data.get(CLIPBOARD_PENDING_KEY)).toEqual({ hash, clearAt: 31_000 });

    // Worker wakes up with 12 s left -> re-arms for remaining 12 s.
    const armOffscreen = vi.fn(async () => true);
    const clearViaOffscreen = vi.fn(async () => true);
    expect(await reconcilePendingClipboardClear({
      storage, target: 'offscreen', armOffscreen, clearViaOffscreen,
      armBackgroundClear: vi.fn(), clearDirect: vi.fn(async () => true),
      now: () => 19_000,
    })).toBe('rearmed');
    expect(armOffscreen).toHaveBeenCalledExactlyOnceWith(hash, 12_000);
    expect(clearViaOffscreen).not.toHaveBeenCalled();

    // Worker wakes up past deadline -> clears immediately and removes pending record.
    expect(await reconcilePendingClipboardClear({
      storage, target: 'offscreen', armOffscreen, clearViaOffscreen,
      armBackgroundClear: vi.fn(), clearDirect: vi.fn(async () => true),
      now: () => 35_000,
    })).toBe('cleared');
    expect(clearViaOffscreen).toHaveBeenCalledExactlyOnceWith(hash);
    expect(data.has(CLIPBOARD_PENDING_KEY)).toBe(false);
  });

  it('offscreen handler ignores popup armClipboardClear without target and cancels prior clear timer', async () => {
    vi.useFakeTimers();
    vi.stubGlobal('chrome', { runtime: { id: 'ext-1', sendMessage: vi.fn(async () => ({})) } });
    const port = memoryPort('first-secret');
    const firstHash = await clipboardDigest('first-secret');
    const secondHash = await clipboardDigest('second-secret');
    // Injected digest keeps the fake-timer test on microtasks only (WebCrypto runs on Node's threadpool).
    const digests = new Map<string, string>([
      ['first-secret', firstHash],
      ['second-secret', secondHash],
    ]);
    const fakeDigest = async (value: string) => digests.get(value) ?? '0'.repeat(64);
    const respond = vi.fn();

    // Popup sends { type: 'armClipboardClear', hash } with no target: offscreen must NOT intercept it.
    const handledPopup = handleOffscreenMessage(
      { type: 'armClipboardClear', hash: firstHash },
      { id: 'ext-1' } as chrome.runtime.MessageSender,
      respond,
      () => port,
      fakeDigest,
    );
    expect(handledPopup).toBe(false);
    expect(respond).not.toHaveBeenCalled();

    // Service worker sends targeted offscreen messages; second armClear cancels the first timer.
    expect(armClear(firstHash, 5_000, port, fakeDigest)).toBe(true);
    port.value = 'second-secret';
    expect(armClear(secondHash, 10_000, port, fakeDigest)).toBe(true);
    await vi.advanceTimersByTimeAsync(5_000);
    expect(port.value).toBe('second-secret');
    await vi.advanceTimersByTimeAsync(5_000);
    expect(port.value).toBe('');

    // clearClipboardNow clears immediately on overdue wake.
    port.value = 'first-secret';
    let clearDone!: () => void;
    const clearSettled = new Promise<void>(resolve => { clearDone = resolve; });
    const clearRespond = vi.fn((_response: { ok: boolean }) => { clearDone(); });
    expect(handleOffscreenMessage(
      { target: 'offscreen', type: 'clearClipboardNow', hash: firstHash },
      { id: 'ext-1' } as chrome.runtime.MessageSender,
      clearRespond,
      () => port,
      fakeDigest,
    )).toBe(true);
    await clearSettled;
    expect(port.value).toBe('');
    expect(clearRespond).toHaveBeenCalledWith({ ok: true });
  });
});
