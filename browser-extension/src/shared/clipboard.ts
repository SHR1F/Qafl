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

import type { ClipboardClear, Settings } from './messages';

/**
 * Clipboard auto-clear.
 *
 * MV3 service workers cannot touch the clipboard, so clearing runs in an
 * offscreen document (reason CLIPBOARD). The caller hands the service worker
 * a SHA-256 digest of what it wrote; the offscreen document keeps only that
 * digest and a timer. When the timer fires it reads the clipboard back and
 * clears it only if the contents still hash to the digest, so a value the
 * user copied in the meantime is never clobbered. The secret itself never
 * leaves the document that copied it.
 */

export type ClipboardClearSeconds = ClipboardClear;

export const CLIPBOARD_CLEAR_OPTIONS: readonly ClipboardClearSeconds[] = [10, 30, 60, 0];

export function clipboardClearSeconds(settings: Settings): ClipboardClearSeconds {
  const value = settings.clipboardClear;
  return value === 0 || value === 10 || value === 60 ? value : 30;
}

/** SHA-256 hex digest of a clipboard value, used for unchanged checks. */
export async function clipboardDigest(value: string): Promise<string> {
  const digest = await globalThis.crypto.subtle.digest('SHA-256', new TextEncoder().encode(value));
  return Array.from(new Uint8Array(digest), byte => byte.toString(16).padStart(2, '0')).join('');
}

export interface ClipboardPort {
  readText(): Promise<string>;
  writeText(value: string): Promise<void>;
}

/** True when the clipboard still holds exactly the value we wrote. */
export async function shouldClearClipboard(written: string, port: ClipboardPort): Promise<boolean> {
  try {
    return await port.readText() === written;
  } catch {
    return false;
  }
}

export async function clearIfUnchanged(written: string, port: ClipboardPort): Promise<boolean> {
  if (!await shouldClearClipboard(written, port)) return false;
  try {
    await port.writeText('');
    return true;
  } catch {
    return false;
  }
}

const OFFSCREEN_PATH = 'offscreen.html';
const HASH_PATTERN = /^[0-9a-f]{64}$/;

let offscreenPromise: Promise<void> | undefined;

/** Create the offscreen document once per service-worker lifetime. */
export async function ensureOffscreen(): Promise<void> {
  if (!chrome.offscreen?.createDocument) return;
  offscreenPromise ??= chrome.offscreen.createDocument({
    url: chrome.runtime.getURL(OFFSCREEN_PATH),
    reasons: [chrome.offscreen.Reason.CLIPBOARD],
    justification: 'Clear copied credentials from the clipboard after a timeout',
  }).catch(() => undefined);
  await offscreenPromise;
}

/**
 * Ask the offscreen document to clear the clipboard after `delayMs`, but only
 * if its contents still hash to `hash`. Retries briefly while the freshly
 * created document finishes loading its script.
 */
export async function armOffscreenClear(hash: string, delayMs: number): Promise<boolean> {
  if (!HASH_PATTERN.test(hash) || delayMs <= 0) return false;
  await ensureOffscreen();
  for (let attempt = 0; attempt < 5; attempt++) {
    try {
      const reply = await chrome.runtime.sendMessage({ type: 'armClipboardClear', hash, delayMs }) as
        { ok?: boolean } | undefined;
      if (reply?.ok === true) return true;
    } catch {
      // The offscreen document may still be loading; retry below.
    }
    await new Promise(resolve => setTimeout(resolve, 100));
  }
  return false;
}

/**
 * Compute the digest of a value the caller just copied and ask the service
 * worker to arm the offscreen clear timer. Fire and forget.
 */
export async function scheduleClipboardClear(value: string, seconds: ClipboardClearSeconds): Promise<void> {
  if (seconds <= 0) return;
  try {
    const hash = await clipboardDigest(value);
    await chrome.runtime.sendMessage({ type: 'armClipboardClear', hash });
  } catch {
    // Clearing is best effort; copying already succeeded.
  }
}
