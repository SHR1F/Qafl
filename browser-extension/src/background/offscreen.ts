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

import { clearIfHashMatches } from '../shared/clipboard';
import type { ClipboardPort } from '../shared/clipboard';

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

export function armClear(hash: string, delayMs: number, port: ClipboardPort = execClipboard()): boolean {
  if (!HASH_PATTERN.test(hash) || !(delayMs > 0)) return false;
  setTimeout(() => {
    void clearIfHashMatches(hash, port);
  }, delayMs);
  return true;
}

interface OffscreenMessage {
  type?: string;
  value?: string;
  hash?: string;
  delayMs?: number;
}

chrome.runtime.onMessage.addListener((message: OffscreenMessage, sender, respond) => {
  // Only the service worker drives this document: not a content script (it has a tab) nor another extension.
  if (sender.id !== chrome.runtime.id || sender.tab) return;
  if (message?.type === 'clipboardCopy') {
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
        const port = execClipboard();
        await port.writeText(value);
        if (delayMs > 0) armClear(hash!, delayMs, port);
        respond({ ok: true });
      } catch {
        respond({ ok: false });
      }
    })();
    return true;
  }
  if (message?.type === 'armClipboardClear') {
    const armed = typeof message.hash === 'string' && typeof message.delayMs === 'number'
      && armClear(message.hash, message.delayMs);
    respond({ ok: armed });
    return true;
  }
  return false;
});
