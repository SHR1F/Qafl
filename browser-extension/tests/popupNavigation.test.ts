import { describe, expect, it } from 'vitest';
import { ar, en } from '../src/shared/i18n';
import { clampSelected, escapeAction, filterLogins, moveSelected, popupShortcut } from '../src/popup/navigation';

const entries = [
  { title: 'Example', username: 'alice@example.test' },
  { title: 'Example', username: 'bob@example.test' },
  { title: 'Other', username: 'carol@other.test' },
];

describe('popup keyboard navigation helpers', () => {
  it('filters by title and username, case-insensitively', () => {
    expect(filterLogins(entries, 'BOB').map(entry => entry.username)).toEqual(['bob@example.test']);
    expect(filterLogins(entries, 'example').map(entry => entry.username))
      .toEqual(['alice@example.test', 'bob@example.test']);
    expect(filterLogins(entries, 'no-such-login')).toEqual([]);
    expect(filterLogins(entries, '  ')).toHaveLength(3);
  });

  it('moves selection with wrapping and stays empty when there are no rows', () => {
    expect(moveSelected(0, 3, 1)).toBe(1);
    expect(moveSelected(2, 3, 1)).toBe(0);
    expect(moveSelected(0, 3, -1)).toBe(2);
    expect(moveSelected(-1, 3, 1)).toBe(0);
    expect(moveSelected(-1, 3, -1)).toBe(2);
    expect(moveSelected(0, 0, 1)).toBe(-1);
    expect(clampSelected(9, 3)).toBe(2);
    expect(clampSelected(-1, 0)).toBe(-1);
  });

  it('clears the filter on the first Escape and closes on the second', () => {
    expect(escapeAction('ali')).toBe('clear');
    expect(escapeAction('')).toBe('close');
  });

  it('maps arrows and Ctrl+C / Ctrl+B, ignoring Alt and Meta combinations', () => {
    const none = { metaKey: false, altKey: false };
    expect(popupShortcut({ key: 'ArrowDown', ctrlKey: false, ...none })).toBe('moveDown');
    expect(popupShortcut({ key: 'ArrowUp', ctrlKey: false, ...none })).toBe('moveUp');
    expect(popupShortcut({ key: 'c', ctrlKey: true, ...none })).toBe('copyPassword');
    expect(popupShortcut({ key: 'C', ctrlKey: true, ...none })).toBe('copyPassword');
    expect(popupShortcut({ key: 'b', ctrlKey: true, ...none })).toBe('copyUsername');
    expect(popupShortcut({ key: 'c', ctrlKey: false, ...none })).toBeUndefined();
    expect(popupShortcut({ key: 'c', ctrlKey: true, metaKey: false, altKey: true })).toBeUndefined();
    expect(popupShortcut({ key: 'c', ctrlKey: false, metaKey: true, altKey: false })).toBeUndefined();
  });

  it('provides every popup and shortcut string in English and Arabic', () => {
    const keys = [
      'copyUsername', 'cancel', 'saveNewLogin', 'shortcuts', 'shortcutOpenPopup',
      'shortcutFillLogin', 'shortcutGeneratePassword', 'shortcutNotSet', 'manageShortcuts',
    ] as const;
    for (const key of keys) {
      expect(en[key].trim(), 'English ' + key).not.toBe('');
      expect(ar[key].trim(), 'Arabic ' + key).not.toBe('');
    }
  });
});
