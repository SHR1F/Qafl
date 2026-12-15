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
  /** Optional hook to persist only the hash + deadline across worker restarts. */
  onArmed?(hash: string, delayMs: number): void;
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
  if (delayMs > 0 && hash) deps.onArmed?.(hash, delayMs);
  return seconds;
}

// ---------------------------------------------------------------------------
// Pending clear deadline persistence (survives MV3 worker restarts; hash only)
// ---------------------------------------------------------------------------

export const CLIPBOARD_PENDING_KEY = 'clipboard:pendingClear';
const HASH_PATTERN = /^[0-9a-f]{64}$/;

export interface PendingClipboardClear {
  hash: string;
  clearAt: number;
}

export interface ClipboardStorageLike {
  get(key: string): Promise<Record<string, unknown>>;
  set(items: Record<string, unknown>): Promise<void>;
  remove(keys: string | string[]): Promise<void>;
}

/** Persist only the SHA-256 digest and deadline (never the copied secret). */
export async function recordPendingClipboardClear(
  storage: ClipboardStorageLike | undefined,
  hash: string,
  delayMs: number,
  now: () => number = Date.now,
): Promise<void> {
  if (!storage || !HASH_PATTERN.test(hash) || !(delayMs > 0)) return;
  const record: PendingClipboardClear = { hash, clearAt: now() + delayMs };
  await storage.set({ [CLIPBOARD_PENDING_KEY]: record }).catch(() => {});
}

export async function clearPendingClipboardClear(
  storage: ClipboardStorageLike | undefined,
  expectedHash?: string,
): Promise<void> {
  if (!storage) return;
  if (expectedHash) {
    try {
      const stored = (await storage.get(CLIPBOARD_PENDING_KEY))[CLIPBOARD_PENDING_KEY] as Partial<PendingClipboardClear> | undefined;
      if (stored?.hash && stored.hash !== expectedHash) return;
    } catch {
      return;
    }
  }
  await storage.remove(CLIPBOARD_PENDING_KEY).catch(() => {});
}

export interface ReconcileClipboardDeps {
  storage?: ClipboardStorageLike;
  target: ClipboardTarget;
  armOffscreen(hash: string, delayMs: number): Promise<boolean>;
  clearViaOffscreen(hash: string): Promise<boolean>;
  armBackgroundClear(hash: string, delayMs: number): void;
  clearDirect(hash: string): Promise<boolean>;
  now?: () => number;
}

/**
 * Re-arm or immediately execute a pending clipboard clear after the service
 * worker wakes up from idle sleep.
 */
export async function reconcilePendingClipboardClear(deps: ReconcileClipboardDeps): Promise<'none' | 'cleared' | 'rearmed'> {
  if (!deps.storage) return 'none';
  let raw: unknown;
  try {
    raw = (await deps.storage.get(CLIPBOARD_PENDING_KEY))[CLIPBOARD_PENDING_KEY];
  } catch {
    return 'none';
  }
  if (!raw || typeof raw !== 'object') return 'none';
  const record = raw as Partial<PendingClipboardClear>;
  if (typeof record.hash !== 'string' || !HASH_PATTERN.test(record.hash)
    || typeof record.clearAt !== 'number' || !Number.isFinite(record.clearAt)) {
    await deps.storage.remove(CLIPBOARD_PENDING_KEY).catch(() => {});
    return 'none';
  }
  const remaining = record.clearAt - (deps.now?.() ?? Date.now());
  if (remaining <= 0) {
    if (deps.target === 'offscreen') await deps.clearViaOffscreen(record.hash).catch(() => false);
    else await deps.clearDirect(record.hash).catch(() => false);
    await clearPendingClipboardClear(deps.storage, record.hash);
    return 'cleared';
  }
  const delayMs = Math.min(remaining, 600_000);
  if (deps.target === 'offscreen') {
    await deps.armOffscreen(record.hash, delayMs).catch(() => false);
  } else {
    deps.armBackgroundClear(record.hash, delayMs);
  }
  return 'rearmed';
}

// ---------------------------------------------------------------------------
// Chromium offscreen wiring
// ---------------------------------------------------------------------------

const OFFSCREEN_PATH = 'offscreen.html';

let offscreenPromise: Promise<void> | undefined;

async function hasOffscreenDocument(): Promise<boolean> {
  const runtime = chrome.runtime as unknown as {
    getContexts?: (filter: { contextTypes: string[]; documentUrls?: string[] }) => Promise<unknown[]>;
  };
  if (typeof runtime?.getContexts !== 'function') return false;
  try {
    const contexts = await runtime.getContexts({
      contextTypes: ['OFFSCREEN_DOCUMENT'],
      documentUrls: [chrome.runtime.getURL(OFFSCREEN_PATH)],
    });
    return contexts.length > 0;
  } catch {
    return false;
  }
}

/** Ensure the offscreen document exists, recreating it if Chrome closed it while idle. */
export async function ensureOffscreen(): Promise<void> {
  if (!chrome.offscreen?.createDocument) return;
  if (await hasOffscreenDocument()) return;
  if (!offscreenPromise) {
    const creating: Promise<void> = chrome.offscreen.createDocument({
      url: chrome.runtime.getURL(OFFSCREEN_PATH),
      reasons: [chrome.offscreen.Reason.CLIPBOARD],
      justification: 'Copy from Qafl and clear the clipboard after a timeout',
    }).catch(() => undefined).finally(() => {
      if (offscreenPromise === creating) offscreenPromise = undefined;
    });
    offscreenPromise = creating;
  }
  await offscreenPromise;
}

async function sendToOffscreen(message: Record<string, unknown>): Promise<boolean> {
  const payload = { ...message, target: 'offscreen' };
  await ensureOffscreen();
  for (let attempt = 0; attempt < 5; attempt++) {
    try {
      const reply = await chrome.runtime.sendMessage(payload) as { ok?: boolean } | undefined;
      if (reply?.ok === true) return true;
    } catch {
      // The offscreen document may still be loading or may have been closed.
    }
    await new Promise(resolve => setTimeout(resolve, 100));
    if (attempt === 1) await ensureOffscreen();
  }
  return false;
}

/** Ask the offscreen document to write `value` and clear it after `delayMs` (hash-checked). */
export function offscreenCopy(value: string, hash: string, delayMs: number): Promise<boolean> {
  return sendToOffscreen({ type: 'clipboardCopy', value, hash, delayMs });
}

/** Ask the offscreen document to clear a hash-checked value after `delayMs`. */
export function armOffscreenClear(hash: string, delayMs: number): Promise<boolean> {
  if (!HASH_PATTERN.test(hash) || !(delayMs > 0)) return Promise.resolve(false);
  return sendToOffscreen({ type: 'armClipboardClear', hash, delayMs });
}

/** Ask the offscreen document to immediately clear a hash-checked value (e.g. overdue after worker wake). */
export function offscreenClearNow(hash: string): Promise<boolean> {
  if (!HASH_PATTERN.test(hash)) return Promise.resolve(false);
  return sendToOffscreen({ type: 'clearClipboardNow', hash });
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
  onCleared?: (hash: string) => void,
): void {
  if (backgroundTimer) clearTimeout(backgroundTimer);
  backgroundTimer = setTimeout(() => {
    backgroundTimer = undefined;
    void clearIfHashMatches(hash, port, digest).finally(() => onCleared?.(hash));
  }, delayMs);
}
