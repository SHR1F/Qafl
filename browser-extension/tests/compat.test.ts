import { describe, expect, it } from 'vitest';
import manifest from '../public/manifest.json';
import { compatibility, KNOWN_DESKTOP_MAJOR, MIN_DESKTOP_VERSION, parseVersion } from '../src/shared/compat';

describe('compatibility', () => {
  it('pins the minimum desktop and known major', () => {
    expect(MIN_DESKTOP_VERSION).toBe('1.2.1');
    expect(KNOWN_DESKTOP_MAJOR).toBe(3);
  });

  it('never calls itself too old for the app of its own release', () => {
    expect(compatibility(manifest.version)).toBe('ok');
  });

  it.each([
    [undefined, 'unknown'],
    ['', 'unknown'],
    ['   ', 'unknown'],
    ['abc', 'unknown'],
    ['1.2.x', 'unknown'],
    ['1.2.1.4', 'unknown'],
    ['0.9.9', 'desktopTooOld'],
    ['1.0.0', 'desktopTooOld'],
    ['1.2.0', 'desktopTooOld'],
    ['1.2', 'desktopTooOld'],
    ['1.2.0-beta', 'desktopTooOld'],
    ['1.2.1', 'ok'],
    ['1.2.1-beta.2', 'ok'],
    ['1.2.2', 'ok'],
    ['1.3.0', 'ok'],
    ['2.0.0', 'ok'],
    ['2.0.0-SNAPSHOT', 'ok'],
    ['2.7', 'ok'],
    ['v2.0.0', 'ok'],
    [' 1.4.2 ', 'ok'],
    ['2.0.0+build.5', 'ok'],
    ['3.0.0', 'ok'],
    ['3.9.1', 'ok'],
    ['4.0.0', 'extensionTooOld'],
    ['4.0.0-alpha', 'extensionTooOld'],
    ['10.0.0', 'extensionTooOld'],
  ] as const)('compatibility(%j) === %s', (version, expected) => {
    expect(compatibility(version)).toBe(expected);
  });

  it('ignores pre-release suffixes when parsing', () => {
    expect(parseVersion('1.2.1-beta')).toEqual([1, 2, 1]);
    expect(parseVersion('2.0.0+20130313144700')).toEqual([2, 0, 0]);
    expect(parseVersion('v1.2')).toEqual([1, 2, 0]);
    expect(parseVersion('1')).toEqual([1, 0, 0]);
    expect(parseVersion('-1.2.3')).toBeUndefined();
    expect(parseVersion('1..2')).toBeUndefined();
  });
});
