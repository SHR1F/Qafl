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

/**
 * Clipboard copy with timed auto-clear.
 *
 * The background never keeps a copied secret around to compare later: it
 * keeps only the SHA-256 digest of what it wrote. When the timer fires the
 * current clipboard contents are hashed and cleared only if the digest
 * still matches, so a value the user copied in the meantime is never
 * clobbered.
 *
 * Chromium (MV3 service worker) cannot touch the clipboard, so the write
 * and the clear timer run in the offscreen document. Firefox has no
 * offscreen API; its background page writes with navigator.clipboard and
 * arms the timer there.
 */

export interface ClipboardPort {
  readText(): Promise<string>;
  writeText(value: string): Promise<void>;
}

export type DigestFn = (value: string) => Promise<string>;

/** SHA-256 hex digest of a clipboard value. */
export const clipboardDigest: DigestFn = async value => {
  const digest = await globalThis.crypto.subtle.digest('SHA-256', new TextEncoder().encode(value));
  return Array.from(new Uint8Array(digest), byte => byte.toString(16).padStart(2, '0')).join('');
};

/** Clear the clipboard only if it still holds the value with this digest. */
export async function clearIfHashMatches(
  hash: string,
  port: ClipboardPort,
  digest: DigestFn = clipboardDigest,
): Promise<boolean> {
  let current: string;
  try {
    current = await port.readText();
  } catch {
    return false;
  }
  if (await digest(current) !== hash) return false;
  try {
    await port.writeText('');
    return true;
  } catch {
    return false;
  }
}

export type ClipboardTarget = 'offscreen' | 'background';

/** Chromium when the offscreen API exists, Firefox (`background` page) otherwise. */
export function clipboardTarget(
  hasOffscreen: boolean = typeof chrome !== 'undefined' && !!chrome.offscreen?.createDocument,
): ClipboardTarget {
  return hasOffscreen ? 'offscreen' : 'background';
}

export interface CopyWithAutoClearDeps {
  /** Seconds until auto-clear; 0 means never clear. */
  seconds: number;
  target: ClipboardTarget;
  /** Chromium path: write through the offscreen document and arm its timer. */
  writeViaOffscreen(value: string, hash: string, delayMs: number): Promise<boolean>;
  /** Firefox path: navigator.clipboard.writeText in the background page. */
  writeDirect(value: string): Promise<void>;
  /** Firefox path: arm the background-page timer for `hash`. */
  armBackgroundClear(hash: string, delayMs: number): void;
  digest?: DigestFn;
}

/**
 * Write `value` to the clipboard and arm the auto-clear. Returns the
 * effective clear timeout in seconds (0 when clearing is disabled).
 */
export async function copyWithAutoClear(value: string, deps: CopyWithAutoClearDeps): Promise<number> {
  const seconds = deps.seconds > 0 ? Math.trunc(deps.seconds) : 0;
  const delayMs = seconds * 1000;
  const hash = seconds > 0 ? await (deps.digest ?? clipboardDigest)(value) : '';
  if (deps.target === 'offscreen') {
    const written = await deps.writeViaOffscreen(value, hash, delayMs);
    if (!written) throw new Error('Clipboard unavailable');
  } else {
    await deps.writeDirect(value);
    if (delayMs > 0) deps.armBackgroundClear(hash, delayMs);
  }
  return seconds;
}

// ---------------------------------------------------------------------------
// Chromium offscreen wiring
// ---------------------------------------------------------------------------

const OFFSCREEN_PATH = 'offscreen.html';

let offscreenPromise: Promise<void> | undefined;

/** Create the offscreen document once per service-worker lifetime. */
export async function ensureOffscreen(): Promise<void> {
  if (!chrome.offscreen?.createDocument) return;
  offscreenPromise ??= chrome.offscreen.createDocument({
    url: chrome.runtime.getURL(OFFSCREEN_PATH),
    reasons: [chrome.offscreen.Reason.CLIPBOARD],
    justification: 'Copy from Qafl and clear the clipboard after a timeout',
  }).catch(() => undefined);
  await offscreenPromise;
}

async function sendToOffscreen(message: Record<string, unknown>): Promise<boolean> {
  await ensureOffscreen();
  for (let attempt = 0; attempt < 5; attempt++) {
    try {
      const reply = await chrome.runtime.sendMessage(message) as { ok?: boolean } | undefined;
      if (reply?.ok === true) return true;
    } catch {
      // The offscreen document may still be loading; retry below.
    }
    await new Promise(resolve => setTimeout(resolve, 100));
  }
  return false;
}

/** Ask the offscreen document to write `value` and clear it after `delayMs` (hash-checked). */
export function offscreenCopy(value: string, hash: string, delayMs: number): Promise<boolean> {
  return sendToOffscreen({ type: 'clipboardCopy', value, hash, delayMs });
}

/** Ask the offscreen document to clear a hash-checked value after `delayMs`. */
export function armOffscreenClear(hash: string, delayMs: number): Promise<boolean> {
  if (!/^[0-9a-f]{64}$/.test(hash) || !(delayMs > 0)) return Promise.resolve(false);
  return sendToOffscreen({ type: 'armClipboardClear', hash, delayMs });
}

// ---------------------------------------------------------------------------
// Firefox background-page wiring
// ---------------------------------------------------------------------------

export function navigatorClipboardPort(): ClipboardPort {
  return {
    readText: () => navigator.clipboard.readText(),
    writeText: value => navigator.clipboard.writeText(value),
  };
}

let backgroundTimer: ReturnType<typeof setTimeout> | undefined;

/** Arm the background-page clear timer (keeps only the digest, never the secret). */
export function armBackgroundTimer(
  hash: string,
  delayMs: number,
  port: ClipboardPort = navigatorClipboardPort(),
  digest: DigestFn = clipboardDigest,
): void {
  if (backgroundTimer) clearTimeout(backgroundTimer);
  backgroundTimer = setTimeout(() => {
    backgroundTimer = undefined;
    void clearIfHashMatches(hash, port, digest);
  }, delayMs);
}

// ---------------------------------------------------------------------------
// Legacy helpers still used by shared/ui.ts copyText (current popup/inline
// surfaces). The rebuilt surfaces copy through the background `copy`
// request instead; remove these when they land.
// ---------------------------------------------------------------------------

export type ClipboardClearSeconds = 0 | 10 | 30 | 60;

export function clipboardClearSeconds(settings: { clipboardClear?: unknown }): ClipboardClearSeconds {
  const value = settings.clipboardClear;
  return value === 0 || value === 10 || value === 60 ? value : 30;
}

/** Hash a just-copied value and ask the background to arm the offscreen clear. */
export async function scheduleClipboardClear(value: string, seconds: ClipboardClearSeconds): Promise<void> {
  if (seconds <= 0) return;
  try {
    const hash = await clipboardDigest(value);
    await chrome.runtime.sendMessage({ type: 'armClipboardClear', hash });
  } catch {
    // Clearing is best effort; copying already succeeded.
  }
}
