import { describe, expect, it, vi } from 'vitest';
import { clearIfUnchanged, clipboardClearSeconds, shouldClearClipboard } from '../src/shared/clipboard';
import { defaults } from '../src/shared/messages';

describe('clipboard auto-clear', () => {
  it('defaults to 30 seconds and honours the setting', () => {
    expect(clipboardClearSeconds(defaults)).toBe(30);
    expect(clipboardClearSeconds({ ...defaults, clipboardClear: 10 })).toBe(10);
    expect(clipboardClearSeconds({ ...defaults, clipboardClear: 0 })).toBe(0);
  });

  it('clears only when the clipboard still holds the written value', async () => {
    let value = 'written-secret';
    const port = {
      readText: async () => value,
      writeText: async (next: string) => { value = next; },
    };
    expect(await shouldClearClipboard('written-secret', port)).toBe(true);
    expect(await clearIfUnchanged('written-secret', port)).toBe(true);
    expect(value).toBe('');

    value = 'user-copied-something-else';
    expect(await shouldClearClipboard('written-secret', port)).toBe(false);
    expect(await clearIfUnchanged('written-secret', port)).toBe(false);
    expect(value).toBe('user-copied-something-else');
  });

  it('never clears when the clipboard cannot be read', async () => {
    const port = {
      readText: async () => { throw new Error('denied'); },
      writeText: vi.fn(async () => {}),
    };
    expect(await clearIfUnchanged('written-secret', port)).toBe(false);
    expect(port.writeText).not.toHaveBeenCalled();
  });
});
