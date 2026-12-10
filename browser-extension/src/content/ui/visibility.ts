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
 * Clickjacking checks for the inline credential menu.
 *
 * The credential list renders inside an extension-origin iframe, so the page
 * cannot restyle its contents. The page can still hide or cover the iframe
 * and trick the user into clicking an entry. Before honouring a click the
 * content script walks the iframe and every ancestor (through the shadow
 * boundary up to <html>) and refuses unless the menu is visibly on top.
 */

export interface VisibilityOptions {
  /** Minimum combined opacity of the iframe and every ancestor. */
  minOpacity?: number;
  /** Fraction of sampled points that must have the iframe on top. */
  minCoverage?: number;
  /** Whether IntersectionObserver v2 tracking is active for the iframe. */
  intersectionTracked?: boolean;
  /** IntersectionObserver v2 `isVisible` as last reported, when tracked. */
  intersectionVisible?: boolean;
}

export interface HostVisibility {
  visible: boolean;
  reason?: 'disconnected' | 'no-view' | 'opacity' | 'hidden' | 'empty' | 'off-screen' | 'obscured' | 'intersection';
}

function parseOpacity(value: string): number {
  const parsed = Number.parseFloat(value);
  return Number.isFinite(parsed) ? parsed : 1;
}

function hidesSubtree(style: CSSStyleDeclaration): boolean {
  const filter = style.filter;
  if (filter && filter !== 'none'
    && /(?:blur\(|brightness\(0(?:\)|,|\s)|opacity\(0(?:\)|,|\s)|contrast\(0(?:\)|,|\s)|url\()/.test(filter)) return true;
  const clip = style.clipPath;
  if (clip && clip !== 'none' && !/^inset\((?:0|0px)(?:\s+(?:0|0px)){3}\)$/.test(clip)) return true;
  const mask = style.maskImage || style.getPropertyValue('-webkit-mask-image');
  return !!mask && mask !== 'none';
}

function pageHostOf(element: HTMLElement): HTMLElement {
  const root = element.getRootNode();
  return root instanceof ShadowRoot ? root.host as HTMLElement : element;
}

export function hostVisibility(host: HTMLElement, options: VisibilityOptions = {}): HostVisibility {
  const minOpacity = options.minOpacity ?? 0.95;
  const minCoverage = options.minCoverage ?? 0.9;
  if (!host.isConnected) return { visible: false, reason: 'disconnected' };
  const view = host.ownerDocument.defaultView;
  if (!view) return { visible: false, reason: 'no-view' };

  // Opacity accumulates down the ancestor chain, through the shadow boundary.
  let opacity = 1;
  let element: HTMLElement | null = host;
  let first = true;
  while (element) {
    const style = view.getComputedStyle(element);
    opacity *= parseOpacity(style.opacity);
    if (opacity < minOpacity) return { visible: false, reason: 'opacity' };
    if (hidesSubtree(style)) return { visible: false, reason: 'hidden' };
    if (first && (style.visibility !== 'visible' || style.display === 'none')) {
      return { visible: false, reason: 'hidden' };
    }
    first = false;
    const parent: HTMLElement | null = element.parentElement;
    if (parent) {
      element = parent;
    } else {
      const root = element.getRootNode();
      element = root instanceof ShadowRoot ? root.host as HTMLElement : null;
    }
  }

  const rect = host.getBoundingClientRect();
  if (rect.width < 2 || rect.height < 2) return { visible: false, reason: 'empty' };
  const viewportW = view.innerWidth;
  const viewportH = view.innerHeight;
  const left = Math.max(rect.left, 0);
  const top = Math.max(rect.top, 0);
  const right = Math.min(rect.right, viewportW);
  const bottom = Math.min(rect.bottom, viewportH);
  const visibleArea = Math.max(0, right - left) * Math.max(0, bottom - top);
  if (visibleArea / (rect.width * rect.height) < 0.9) return { visible: false, reason: 'off-screen' };

  // Sample points across the visible part: the iframe must be topmost at each.
  // Inside a closed shadow root the page-level hit target is the shadow host.
  const pageHost = pageHostOf(host);
  let covered = 0;
  let total = 0;
  for (const fx of [0.1, 0.5, 0.9]) {
    for (const fy of [0.1, 0.5, 0.9]) {
      total++;
      const stack = view.document.elementsFromPoint(left + (right - left) * fx, top + (bottom - top) * fy);
      if (stack[0] === host || stack[0] === pageHost) covered++;
    }
  }
  if (covered / total < minCoverage) return { visible: false, reason: 'obscured' };

  if (options.intersectionTracked && options.intersectionVisible === false) {
    return { visible: false, reason: 'intersection' };
  }
  return { visible: true };
}

export interface MenuGate {
  token: string;
  visibleAt: number;
  iframe: HTMLElement | null;
  intersectionTracked: boolean;
  intersectionVisible?: boolean;
}

export interface MenuClickDecision {
  allowed: boolean;
  reason?: 'token' | 'untrusted' | 'too-early' | 'visibility';
  /** Close the menu after refusing (too-early clicks are merely ignored). */
  closeMenu: boolean;
}

/** Decide whether a click relayed from the iframe menu may be honoured. */
export function authorizeMenuClick(
  gate: MenuGate,
  candidate: { token: string; isTrusted: boolean },
  now = Date.now(),
): MenuClickDecision {
  if (!gate.iframe || candidate.token !== gate.token) return { allowed: false, reason: 'token', closeMenu: true };
  if (!candidate.isTrusted) return { allowed: false, reason: 'untrusted', closeMenu: true };
  if (now - gate.visibleAt < 300) return { allowed: false, reason: 'too-early', closeMenu: false };
  const visibility = hostVisibility(gate.iframe, {
    intersectionTracked: gate.intersectionTracked,
    intersectionVisible: gate.intersectionVisible,
  });
  if (!visibility.visible) return { allowed: false, reason: 'visibility', closeMenu: true };
  return { allowed: true, closeMenu: false };
}
