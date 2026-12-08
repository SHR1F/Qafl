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

import { clearIfUnchanged } from '../shared/clipboard';
import type { ClipboardPort } from '../shared/clipboard';

/**
 * Offscreen clipboard clearer. Keeps only a SHA-256 digest of the value the
 * extension copied plus a timer; the secret itself never reaches here.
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
    void (async () => {
      let current = '';
      try {
        current = await port.readText();
      } catch {
        return;
      }
      const digest = await globalThis.crypto.subtle.digest('SHA-256', new TextEncoder().encode(current));
      const actual = Array.from(new Uint8Array(digest), byte => byte.toString(16).padStart(2, '0')).join('');
      if (actual === hash) await clearIfUnchanged(current, port).catch(() => {});
    })();
  }, delayMs);
  return true;
}

chrome.runtime.onMessage.addListener((message: { type?: string; hash?: string; delayMs?: number }, sender, respond) => {
  // Only the service worker arms a clear: not a content script (it has a tab) nor another extension.
  if (message?.type !== 'armClipboardClear' || sender.id !== chrome.runtime.id || sender.tab) return;
  const armed = typeof message.hash === 'string'
    && typeof message.delayMs === 'number'
    && armClear(message.hash, message.delayMs);
  respond({ ok: armed });
  return true;
});
