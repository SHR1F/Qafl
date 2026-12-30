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

import type { FieldKind } from '../../shared/contract';
import { liveInput } from '../fill';
import { extensionUrl, frameData, frameOrigin, messageFromFrame, notifyBackground, randomToken } from './frames';
import { MENU_SHADOW, overlayParent } from './layer';
import { languageOf, t } from './strings';
import { authorizeMenuClick } from './visibility';
import type { MenuGate } from './visibility';

/**
 * The inline menu iframe, as wide as its field (280 to 360 px), hung 6 px
 * under the field and flipped above it when there is no room below. The iframe asks the
 * background for its own data; selection comes back here by postMessage,
 * passes the visibility + 300 ms click-delay gate, and only then goes to
 * the background as `menuSelect`, which answers with a `fill` event.
 */

/** Width limits from the spec (§3.1): the field's own width, clamped. */
export const MENU_MIN_WIDTH = 280;
export const MENU_MAX_WIDTH = 360;

/** The menu's width for a field `fieldWidth` px wide in a `viewport` px wide window. */
export function menuWidth(fieldWidth: number, viewport: number): number {
  const wanted = Math.min(MENU_MAX_WIDTH, Math.max(MENU_MIN_WIDTH, Math.round(fieldWidth)));
  return Math.max(0, Math.min(wanted, viewport - 16));
}

export interface InlineMenuHooks {
  /**
   * Called when a choice passed the gate, before focus returns to the field
   * and before the fill arrives, so the caller can pin the field it fills.
   */
  onSelect?: (anchor: HTMLInputElement) => void;
  /**
   * Set when this frame's site differs from the page's: the menu names
   * both and asks before it fills.
   */
  crossOrigin?: { frame: string; top: string };
  /** The account the page shows on this step ('' when none). */
  account?: string;
  /** The form also asks for the current password: the new one replaces it. */
  change?: boolean;
  /** Set while the page waits for a passkey picked from the field: "Use a passkey" was chosen. */
  onPasskey?: () => void;
}

interface OpenMenu extends MenuGate {
  anchor: HTMLInputElement;
  hooks: InlineMenuHooks;
  iframe: HTMLIFrameElement;
  height: number;
  observer?: IntersectionObserver;
  pending: boolean;
  rafId?: number;
  painted: boolean;
  resizeObserver?: ResizeObserver;
}

let open: OpenMenu | undefined;

function perfMark(name: string): void {
  try { performance.mark(name); } catch {}
}

function perfMeasure(name: string, start: string, end: string): void {
  try { performance.measure(name, start, end); } catch {}
}

function deepActiveElement(doc: Document): Element | null {
  let active = doc.activeElement;
  while (active?.shadowRoot?.activeElement) active = active.shadowRoot.activeElement;
  return active;
}

/** Whether the inline menu is currently open (optionally for a specific field). */
export function isInlineMenuOpen(anchor?: HTMLInputElement): boolean {
  if (!open) return false;
  return anchor ? open.anchor === anchor : true;
}

export function openInlineMenu(
  anchor: HTMLInputElement, kind: FieldKind, url: string, hooks: InlineMenuHooks = {},
): void {
  closeInlineMenu();
  const doc = anchor.ownerDocument;
  const view = doc.defaultView;
  if (!view) return;
  perfMark('qafl:menu-open-start');
  const token = randomToken();
  notifyBackground({ type: 'menuOpen', token, kind, url, account: hooks.account ?? '' });

  const lang = languageOf(doc);
  const iframe = doc.createElement('iframe');
  iframe.title = t(lang, 'menuTitle');
  const params: Record<string, string> = { token, kind, url, lang };
  if (hooks.crossOrigin) {
    params.xframe = hooks.crossOrigin.frame;
    params.xtop = hooks.crossOrigin.top;
  }
  if (hooks.change) params.change = '1';
  if (hooks.onPasskey) params.passkey = '1';
  iframe.src = extensionUrl('menu.html', params);
  iframe.style.cssText = [
    'position: fixed !important',
    'inset: auto',
    'margin: 0 !important',
    'padding: 0 !important',
    'border: 0 !important',
    'border-radius: 14px',
    'background: transparent',
    'overflow: hidden',
    'z-index: 2147483647 !important',
    'pointer-events: auto',
    'box-shadow: ' + MENU_SHADOW,
  ].join('; ');
  iframe.style.width = menuWidth(anchor.getBoundingClientRect().width, view.innerWidth) + 'px';
  iframe.style.height = '120px';

  const menu: OpenMenu = {
    token, anchor, hooks, iframe, visibleAt: Date.now(),
    height: 120, intersectionTracked: false, pending: false, painted: false,
  };
  open = menu;
  overlayParent(anchor).append(iframe);
  trackIntersection(menu);
  if (typeof ResizeObserver !== 'undefined') {
    menu.resizeObserver = new ResizeObserver(schedulePosition);
    menu.resizeObserver.observe(anchor);
  }
  doc.addEventListener('keydown', onKeydown, true);
  doc.addEventListener('focusin', onFocusin, true);
  doc.addEventListener('pointerdown', onPointerdown, true);
  view.addEventListener('scroll', schedulePosition, { passive: true, capture: true });
  view.addEventListener('resize', schedulePosition, { passive: true });
  window.addEventListener('message', onMessage);
  position();
}

/**
 * Close the menu. `notify: false` is used after a choice: the background
 * consumes the menu's token when it fills, and a separate close message
 * could otherwise race the fill and cancel it.
 */
export function closeInlineMenu(options: { notify?: boolean } = {}): void {
  const menu = open;
  if (!menu) return;
  open = undefined;
  const doc = menu.anchor.ownerDocument;
  const view = doc.defaultView;
  menu.observer?.disconnect();
  menu.resizeObserver?.disconnect();
  if (menu.rafId !== undefined) {
    view?.cancelAnimationFrame(menu.rafId);
    menu.rafId = undefined;
  }
  menu.pending = false;
  doc.removeEventListener('keydown', onKeydown, true);
  doc.removeEventListener('focusin', onFocusin, true);
  doc.removeEventListener('pointerdown', onPointerdown, true);
  view?.removeEventListener('scroll', schedulePosition, { capture: true });
  view?.removeEventListener('resize', schedulePosition);
  window.removeEventListener('message', onMessage);
  const focusInMenu = doc.activeElement === menu.iframe;
  menu.iframe.remove();
  if (options.notify !== false) notifyBackground({ type: 'menuClose', token: menu.token });
  const back = liveInput(menu.anchor);
  if (focusInMenu && back) back.focus();
}

function schedulePosition(): void {
  const menu = open;
  if (!menu || menu.pending) return;
  const view = menu.anchor.ownerDocument.defaultView;
  if (!view) return;
  menu.pending = true;
  menu.rafId = view.requestAnimationFrame(() => {
    menu.rafId = undefined;
    menu.pending = false;
    position();
  });
}

function position(): void {
  const menu = open;
  if (!menu) return;
  // Frameworks replace a field on re-render (a blur validation pass is
  // enough); follow the field that took its place instead of closing.
  if (!menu.anchor.isConnected) {
    const replacement = liveInput(menu.anchor);
    if (replacement) {
      menu.resizeObserver?.disconnect();
      menu.anchor = replacement;
      menu.resizeObserver?.observe(replacement);
    }
  }
  const { anchor, iframe } = menu;
  const doc = anchor.ownerDocument;
  const view = doc.defaultView;
  if (!view) return;
  const rect = anchor.getBoundingClientRect();
  const offScreen = !anchor.isConnected || rect.width === 0
    || rect.bottom <= 0 || rect.top >= view.innerHeight || rect.left >= view.innerWidth || rect.right <= 0;
  if (offScreen) {
    closeInlineMenu();
    return;
  }
  // The menu follows the extension's language (Settings → Language), never the page's.
  const rtl = languageOf(doc) === 'ar';
  const width = menuWidth(rect.width, view.innerWidth);
  const height = Math.max(0, Math.min(menu.height, view.innerHeight - 16));
  iframe.style.width = width + 'px';
  iframe.style.height = height + 'px';
  const left = Math.max(8, Math.min(view.innerWidth - width - 8, rtl ? rect.right - width : rect.left));
  const below = rect.bottom + 6;
  const above = rect.top - height - 6;
  const top = below + height <= view.innerHeight - 8 ? below
    : above >= 8 ? above : Math.max(8, Math.min(below, view.innerHeight - height - 8));
  iframe.style.left = left + 'px';
  iframe.style.top = top + 'px';
}

function trackIntersection(menu: OpenMenu): void {
  if (typeof IntersectionObserver === 'undefined') return;
  const report = (entries: IntersectionObserverEntry[]) => {
    for (const entry of entries) {
      if (entry.target === menu.iframe) {
        const visible = (entry as IntersectionObserverEntry & { isVisible?: boolean }).isVisible
          ?? entry.isIntersecting;
        // Covered, then uncovered: the 300 ms a person needs to see the menu starts again.
        if (visible && menu.intersectionVisible === false) menu.visibleAt = Date.now();
        menu.intersectionVisible = visible;
      }
    }
  };
  try {
    const options = { threshold: [0, 0.5, 1], trackVisibility: true, delay: 100 } as IntersectionObserverInit;
    menu.observer = new IntersectionObserver(report, options);
    menu.intersectionTracked = true;
  } catch {
    try {
      menu.observer = new IntersectionObserver(report, { threshold: [0, 0.5, 1] });
    } catch {
      menu.observer = undefined;
      menu.intersectionTracked = false;
    }
  }
  menu.observer?.observe(menu.iframe);
}

function onKeydown(event: KeyboardEvent): void {
  const menu = open;
  if (!menu) return;
  // No isTrusted check here: this handler only moves focus into the menu or
  // closes it. Selection is gated in onMessage (trusted + delay + visibility).
  const doc = menu.anchor.ownerDocument;
  const onAnchor = deepActiveElement(doc) === menu.anchor;
  if (event.key === 'ArrowDown' && onAnchor) {
    event.preventDefault();
    event.stopPropagation();
    menu.iframe.focus();
    try {
      menu.iframe.contentWindow?.postMessage(
        { type: 'qafl:menu-focus', token: menu.token },
        frameOrigin(),
      );
    } catch {
      // The iframe has no readable origin yet (still loading); its own
      // keydown handler selects the first row, so this is only a shortcut.
    }
    return;
  }
  if (event.key === 'Escape' && onAnchor) {
    event.preventDefault();
    closeInlineMenu();
  }
}

function onFocusin(event: FocusEvent): void {
  const menu = open;
  if (!menu) return;
  const path = event.composedPath();
  if (path.includes(menu.anchor) || path.includes(menu.iframe)
    || event.target === menu.anchor || event.target === menu.iframe) return;
  closeInlineMenu();
}

function onPointerdown(event: PointerEvent): void {
  const menu = open;
  if (!menu || !event.isTrusted) return;
  if (event.composedPath().includes(menu.iframe) || event.composedPath()[0] === menu.anchor) return;
  closeInlineMenu();
}

function onMessage(event: MessageEvent): void {
  const menu = open;
  if (!menu) return;
  const data = frameData(event);
  if (!data || data.token !== menu.token) return;
  if (typeof data.type !== 'string' || !messageFromFrame(event, menu.iframe)) return;

  if (data.type === 'qafl:resize') {
    const height = typeof data.height === 'number' && Number.isFinite(data.height) ? data.height : 0;
    if (height > 0) {
      menu.height = height;
      position();
      if (!menu.painted) {
        menu.painted = true;
        perfMark('qafl:menu-first-paint');
        perfMeasure('qafl:menu-open-to-paint', 'qafl:menu-open-start', 'qafl:menu-first-paint');
      }
    }
    return;
  }
  if (data.type === 'qafl:menu-close') {
    closeInlineMenu();
    return;
  }
  if (data.type === 'qafl:menu-select' || data.type === 'qafl:menu-generated' || data.type === 'qafl:menu-passkey') {
    const isTrusted = data.isTrusted === true;
    const decision = authorizeMenuClick(
      {
        token: menu.token, visibleAt: menu.visibleAt, iframe: menu.iframe,
        intersectionTracked: menu.intersectionTracked, intersectionVisible: menu.intersectionVisible,
      },
      { token: menu.token, isTrusted },
    );
    if (!decision.allowed) {
      if (decision.closeMenu) closeInlineMenu();
      return;
    }
    if (data.type === 'qafl:menu-passkey') {
      closeInlineMenu();
      menu.hooks.onPasskey?.();
      return;
    }
    const confirmed = data.confirmed === true;
    if (data.type === 'qafl:menu-select' && typeof data.uuid === 'string') {
      menu.hooks.onSelect?.(menu.anchor);
      // A login saved for another site travels marked as such; the
      // background fills it only when confirmed, and never presses for it.
      const otherSite = data.otherSite === true;
      notifyBackground({ type: 'menuSelect', token: menu.token, uuid: data.uuid, isTrusted, confirmed, otherSite });
    } else if (data.type === 'qafl:menu-generated' && typeof data.password === 'string') {
      menu.hooks.onSelect?.(menu.anchor);
      notifyBackground({ type: 'menuUseGenerated', token: menu.token, password: data.password, isTrusted, confirmed });
    } else {
      closeInlineMenu();
      return;
    }
    closeInlineMenu({ notify: false });
  }
}
