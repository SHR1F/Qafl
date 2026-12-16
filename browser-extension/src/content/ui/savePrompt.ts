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

import type { SaveDraft } from '../../shared/contract';
import { extensionUrl, frameData, frameOrigin, messageFromFrame, notifyBackground, randomToken } from './frames';
import { MENU_SHADOW } from './layer';
import { languageOf, t } from './strings';

/**
 * The save/update prompt iframe: 360 px wide, top-trailing corner, 16 px from
 * the viewport edges. The draft reaches the iframe by postMessage (never in
 * the URL); closing the prompt for any reason sends `promptDone`.
 */

const PROMPT_WIDTH = 360;

interface OpenPrompt {
  token: string;
  draft: SaveDraft;
  iframe: HTMLIFrameElement;
  height: number;
  onLoad?: () => void;
}

let open: OpenPrompt | undefined;

export function showSavePrompt(draft: SaveDraft): void {
  // Replacing an open prompt must not send promptDone, which would race and clear the new draft.
  closeSavePrompt({ notify: false });
  const doc = document;
  const view = doc.defaultView;
  if (!view) return;
  const token = randomToken();
  const lang = languageOf(doc);
  const iframe = doc.createElement('iframe');
  iframe.title = t(lang, 'menuTitle');
  iframe.src = extensionUrl('prompt.html', { token, lang });
  iframe.style.cssText = [
    'position: fixed !important',
    'inset: auto',
    'margin: 0 !important',
    'padding: 0 !important',
    'border: 0 !important',
    'border-radius: 12px',
    'background: transparent',
    'overflow: hidden',
    'z-index: 2147483647 !important',
    'pointer-events: auto',
    'box-shadow: ' + MENU_SHADOW,
  ].join('; ');
  iframe.style.width = PROMPT_WIDTH + 'px';
  iframe.style.height = '160px';

  const prompt: OpenPrompt = { token, draft, iframe, height: 160 };
  open = prompt;
  const onLoad = () => sendDraft(prompt);
  prompt.onLoad = onLoad;
  iframe.addEventListener('load', onLoad);
  doc.documentElement.append(iframe);
  view.addEventListener('resize', position, { passive: true });
  window.addEventListener('message', onMessage);
  position();
}

export function closeSavePrompt(options: { notify?: boolean } = {}): void {
  const prompt = open;
  if (!prompt) return;
  open = undefined;
  if (prompt.onLoad) prompt.iframe.removeEventListener('load', prompt.onLoad);
  document.defaultView?.removeEventListener('resize', position);
  window.removeEventListener('message', onMessage);
  prompt.iframe.remove();
  if (options.notify !== false) notifyBackground({ type: 'promptDone', token: prompt.token });
}

function sendDraft(prompt: OpenPrompt): void {
  if (open !== prompt) return;
  try {
    prompt.iframe.contentWindow?.postMessage(
      { type: 'qafl:prompt-draft', token: prompt.token, draft: prompt.draft },
      frameOrigin(),
    );
  } catch {
    // Iframe not loaded yet; the prompt-ready handshake resends the draft.
  }
}

function position(): void {
  const prompt = open;
  if (!prompt) return;
  const view = document.defaultView;
  if (!view) return;
  // The card's corner follows the extension's language, never the page's.
  const rtl = languageOf(document) === 'ar';
  const width = Math.max(0, Math.min(PROMPT_WIDTH, view.innerWidth - 32));
  const height = Math.max(0, Math.min(prompt.height, view.innerHeight - 32));
  prompt.iframe.style.width = width + 'px';
  prompt.iframe.style.height = height + 'px';
  prompt.iframe.style.top = '16px';
  prompt.iframe.style.left = Math.max(16, rtl ? 16 : view.innerWidth - width - 16) + 'px';
}

function onMessage(event: MessageEvent): void {
  const prompt = open;
  if (!prompt) return;
  const data = frameData(event);
  if (!data || data.token !== prompt.token) return;
  if (!messageFromFrame(event, prompt.iframe)) return;
  if (data.type === 'qafl:prompt-ready') {
    sendDraft(prompt);
  } else if (data.type === 'qafl:resize') {
    const height = typeof data.height === 'number' && Number.isFinite(data.height) ? data.height : 0;
    if (height > 0) {
      prompt.height = height;
      position();
    }
  } else if (data.type === 'qafl:prompt-close') {
    closeSavePrompt();
  }
}
