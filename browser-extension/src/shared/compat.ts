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

import type { Compatibility } from './contract';

/** Oldest desktop version this extension works with. */
export const MIN_DESKTOP_VERSION = '1.2.1';

/** Newest desktop major version this extension understands. */
export const KNOWN_DESKTOP_MAJOR = 2;

/**
 * Parse the numeric core of a version string ("1.2.1-beta.3" -> [1, 2, 1],
 * "v2" -> [2, 0, 0]). Pre-release and build suffixes are ignored. Returns
 * undefined for missing or unparseable versions.
 */
export function parseVersion(version: string | undefined): [number, number, number] | undefined {
  if (!version) return undefined;
  const core = version.trim().replace(/^v/i, '').split(/[-+]/)[0];
  const parts = core.split('.');
  if (parts.length < 1 || parts.length > 3 || parts.some(part => !/^\d+$/.test(part))) return undefined;
  const numbers = parts.map(part => Number(part));
  while (numbers.length < 3) numbers.push(0);
  return numbers as [number, number, number];
}

function compare(a: [number, number, number], b: [number, number, number]): number {
  for (let i = 0; i < 3; i++) {
    if (a[i] !== b[i]) return a[i] - b[i];
  }
  return 0;
}

/**
 * Compatibility of a desktop version string with this extension:
 * below MIN_DESKTOP_VERSION -> 'desktopTooOld'; a major newer than
 * KNOWN_DESKTOP_MAJOR -> 'extensionTooOld'; missing/unparseable -> 'unknown'.
 */
export function compatibility(desktopVersion: string | undefined): Compatibility {
  const parsed = parseVersion(desktopVersion);
  if (!parsed) return 'unknown';
  const minimum = parseVersion(MIN_DESKTOP_VERSION)!;
  if (compare(parsed, minimum) < 0) return 'desktopTooOld';
  if (parsed[0] > KNOWN_DESKTOP_MAJOR) return 'extensionTooOld';
  return 'ok';
}
