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

import { clearIfHashMatches, clipboardDigest } from '../shared/clipboard';
import type { ClipboardPort, DigestFn } from '../shared/clipboard';

/**
 * Offscreen clipboard document. The service worker sends a value to write
 * (`clipboardCopy`) or just a digest to arm (`armClipboardClear`); the
 * timer keeps only the digest and clears the clipboard only if its
 * contents still hash to it.
 */

const HASH_PATTERN = /^[0-9a-f]{64}$/;

// An offscreen document never has focus, so the async Clipboard API rejects here. Chrome's documented route for
// offscreen CLIPBOARD documents is execCommand: 'paste' (needs the clipboardRead permission) and 'copy'.
function execClipboard(): ClipboardPort {
  return {
    readText: async () => {
      const area = document.createElement('textarea');
      document.body.append(area);
      try {
        area.focus();
        if (!document.execCommand('paste')) throw new Error('Clipboard unreadable');
        return area.value;
      } finally {
        area.value = '';
        area.remove();
      }
    },
    writeText: async value => {
      const fill = (event: ClipboardEvent) => {
        event.clipboardData?.setData('text/plain', value);
        event.preventDefault();
      };
      document.addEventListener('copy', fill, { once: true });
      try {
        if (!document.execCommand('copy')) throw new Error('Clipboard unwritable');
      } finally {
        document.removeEventListener('copy', fill);
      }
    },
  };
}

let clearTimer: ReturnType<typeof setTimeout> | undefined;

export function armClear(
  hash: string,
  delayMs: number,
  port: ClipboardPort = execClipboard(),
  digest: DigestFn = clipboardDigest,
): boolean {
  if (!HASH_PATTERN.test(hash) || !(delayMs > 0)) return false;
  if (clearTimer !== undefined) clearTimeout(clearTimer);
  clearTimer = setTimeout(() => {
    clearTimer = undefined;
    void clearIfHashMatches(hash, port, digest).finally(() => {
      try {
        void chrome.runtime?.sendMessage?.({ type: 'clipboardCleared', hash })?.catch?.(() => {});
      } catch {
        // Service worker may be asleep; nothing to notify.
      }
    });
  }, delayMs);
  return true;
}

interface OffscreenMessage {
  target?: string;
  type?: string;
  value?: string;
  hash?: string;
  delayMs?: number;
}

export function handleOffscreenMessage(
  message: OffscreenMessage,
  sender: chrome.runtime.MessageSender,
  respond: (response: { ok: boolean }) => void,
  portFactory: () => ClipboardPort = execClipboard,
  digest: DigestFn = clipboardDigest,
): boolean {
  // Only service-worker messages explicitly targeted at this offscreen document
  // are handled here; popup/options armClipboardClear messages go to the router.
  if (sender.id !== chrome.runtime?.id || sender.tab || message?.target !== 'offscreen') return false;
  if (message.type === 'clipboardCopy') {
    const { value, hash, delayMs } = message;
    const valid = typeof value === 'string' && value.length <= 16384
      && typeof delayMs === 'number' && delayMs >= 0 && delayMs <= 600_000
      && (delayMs === 0 || (typeof hash === 'string' && HASH_PATTERN.test(hash)));
    if (!valid) {
      respond({ ok: false });
      return true;
    }
    void (async () => {
      try {
        const port = portFactory();
        await port.writeText(value);
        if (delayMs > 0) armClear(hash!, delayMs, port, digest);
        else if (clearTimer !== undefined) {
          clearTimeout(clearTimer);
          clearTimer = undefined;
        }
        respond({ ok: true });
      } catch {
        respond({ ok: false });
      }
    })();
    return true;
  }
  if (message.type === 'armClipboardClear') {
    const armed = typeof message.hash === 'string' && typeof message.delayMs === 'number'
      && armClear(message.hash, message.delayMs, portFactory(), digest);
    respond({ ok: armed });
    return true;
  }
  if (message.type === 'clearClipboardNow') {
    if (typeof message.hash !== 'string' || !HASH_PATTERN.test(message.hash)) {
      respond({ ok: false });
      return true;
    }
    const hash = message.hash;
    if (clearTimer !== undefined) {
      clearTimeout(clearTimer);
      clearTimer = undefined;
    }
    void clearIfHashMatches(hash, portFactory(), digest).then(
      () => respond({ ok: true }),
      () => respond({ ok: false }),
    );
    return true;
  }
  return false;
}

if (typeof chrome !== 'undefined' && chrome.runtime?.onMessage) {
  chrome.runtime.onMessage.addListener((message: OffscreenMessage, sender, respond) =>
    handleOffscreenMessage(message, sender, respond),
  );
}
