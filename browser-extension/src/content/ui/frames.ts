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

/** Shared helpers for the extension-origin iframes hosted by the content script. */

export function randomToken(): string {
  const bytes = new Uint8Array(16);
  crypto.getRandomValues(bytes);
  return Array.from(bytes, byte => byte.toString(16).padStart(2, '0')).join('');
}

export function extensionOrigin(): string {
  try {
    const parsed = new URL(chrome.runtime.getURL('menu.html'));
    // URL.origin is 'null' for extension schemes outside Chromium; the
    // serialized origin is simply scheme + host there.
    if (parsed.origin === 'null') return parsed.protocol + '//' + parsed.host;
    return parsed.origin;
  } catch {
    return '';
  }
}

export function extensionUrl(page: string, params: Record<string, string>): string {
  const query = new URLSearchParams(params).toString();
  return chrome.runtime.getURL(page) + '#' + query;
}

/** Fire-and-forget runtime message to the background; failures are ignored. */
export function notifyBackground(message: Record<string, unknown>): void {
  try {
    const pending = chrome.runtime.sendMessage(message) as Promise<unknown> | undefined;
    pending?.catch?.(() => {});
  } catch {
    // No background listener (preview page, tests): nothing to notify.
  }
}

/**
 * A postMessage is honoured only from our own extension origin and only from
 * the iframe it claims to be. The per-open token is checked by the caller.
 */
export function messageFromFrame(event: MessageEvent, iframe: HTMLIFrameElement): boolean {
  if (event.origin !== extensionOrigin()) return false;
  return !!iframe.contentWindow && event.source === iframe.contentWindow;
}

export interface FrameMessageData {
  type?: unknown;
  token?: unknown;
  height?: unknown;
  uuid?: unknown;
  password?: unknown;
  isTrusted?: unknown;
}

export function frameData(event: MessageEvent): FrameMessageData | undefined {
  const data = event.data as FrameMessageData | null;
  if (!data || typeof data !== 'object' || typeof data.type !== 'string') return undefined;
  return data;
}
