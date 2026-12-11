import { afterEach, describe, expect, it, vi } from 'vitest';
import {
  armBackgroundTimer, clearIfHashMatches, clipboardClearSeconds, clipboardDigest, clipboardTarget,
  copyWithAutoClear,
} from '../src/shared/clipboard';
import type { ClipboardPort } from '../src/shared/clipboard';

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

  it('legacy ui.ts helper keeps its timeout mapping', () => {
    expect(clipboardClearSeconds({})).toBe(30);
    expect(clipboardClearSeconds({ clipboardClear: 10 })).toBe(10);
    expect(clipboardClearSeconds({ clipboardClear: 0 })).toBe(0);
    expect(clipboardClearSeconds({ clipboardClear: 99 })).toBe(30);
  });
});
