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
import { BRAND_TEAL, LOCKED_TILE, liveMark, setMarkState } from '../../shared/ui';
import { overlayParent } from './layer';
import { languageOf, t } from './strings';

/** The mark is 16 px in a 24 px target; a field this tall has room for 20 in 28. */
const ROOMY_FIELD = 40;

/** Every mark on this page shows the same thing: whether the vault is open. */
const marks = new Set<SVGSVGElement>();
let vaultLocked = false;

/**
 * Shows the vault as locked or open on every field icon of this page. The
 * bolt slides over the two dots when that changes while an icon is on show.
 * It lives in the icon's closed shadow root, out of the page's reach.
 */
export function setFieldIconsLocked(locked: boolean): void {
  if (locked === vaultLocked) return;
  vaultLocked = locked;
  for (const mark of marks) setMarkState(mark, locked ? 'locked' : 'open');
}

/**
 * The Qafl mark shown inside the trailing edge of a detected field.
 *
 * The host element is reset with `all: initial` and every layout property is
 * set inline with `!important`, so page styles cannot move or restyle it; the
 * button itself lives in a closed shadow root. Position is refreshed through
 * a ResizeObserver on the field plus scroll/resize listeners, throttled with
 * requestAnimationFrame, and the icon hides itself when the page already has
 * an element at every spot it tries (checked with elementsFromPoint).
 */
export function attachFieldIcon(input: HTMLInputElement, kind: FieldKind, onOpen: () => void): () => void {
  const doc = input.ownerDocument;
  const view = doc.defaultView;
  const host = doc.createElement('div');
  host.setAttribute('data-qafl-field-icon', '');
  host.style.setProperty('all', 'initial', 'important');
  for (const [property, value] of [
    ['position', 'fixed'],
    ['inset', 'auto'],
    ['width', '24px'],
    ['height', '24px'],
    ['margin', '0'],
    ['padding', '0'],
    ['border', 'none'],
    ['z-index', '2147483647'],
    ['pointer-events', 'auto'],
  ] as const) {
    host.style.setProperty(property, value, 'important');
  }
  host.style.setProperty('opacity', '0', 'important');

  const shadow = host.attachShadow({ mode: 'closed' });
  const style = doc.createElement('style');
  style.textContent = `
    button {
      all: initial; display: grid; place-items: center; width: 100%; height: 100%;
      margin: 0; padding: 0; border: 0; background: transparent; cursor: pointer;
      border-radius: 6px; color: inherit; font: inherit; pointer-events: auto;
    }
    button:focus-visible { outline: 2px solid ${BRAND_TEAL}; outline-offset: 2px; }
    .live-mark { display: block; }
    .mark-tile { fill: ${BRAND_TEAL}; transition: fill 420ms; }
    .mark-bolt { transform: translateX(var(--bolt-travel)); transition: transform 420ms cubic-bezier(.4, 0, .1, 1); }
    .live-mark[data-state="locked"] .mark-tile { fill: ${LOCKED_TILE}; }
    .live-mark[data-state="locked"] .mark-bolt { transform: none; }
    @media (prefers-reduced-motion: reduce), (forced-colors: active) {
      .mark-tile, .mark-bolt { transition: none; }
    }
  `;
  const button = doc.createElement('button');
  button.type = 'button';
  const mark = liveMark(16, vaultLocked ? 'locked' : 'open');
  marks.add(mark);
  button.append(mark);
  const label = () => t(languageOf(doc), 'openQafl');
  button.setAttribute('aria-label', label());
  button.setAttribute('aria-haspopup', 'dialog');
  button.dataset.qaflKind = kind;
  shadow.append(style, button);
  overlayParent(input).append(host);

  // The field may already be under the pointer when it is detected (a step
  // of a multi-step form that just appeared), with no pointerenter to come.
  let inputHover = (() => {
    try {
      return input.matches(':hover');
    } catch {
      return false;
    }
  })();
  let iconHover = false;
  let deepActive: Element | null = doc.activeElement;
  while (deepActive?.shadowRoot?.activeElement) deepActive = deepActive.shadowRoot.activeElement;
  let focused = deepActive === input;
  // Keyboard focus on the icon itself keeps it shown (a blur of the field would hide it).
  let iconFocused = false;
  let detached = false;
  let pending = false;
  let rafId: number | undefined;

  const isRtl = () => {
    const computed = view?.getComputedStyle(input).direction;
    if (computed) return computed === 'rtl';
    const nearestDir = input.closest('[dir]')?.getAttribute('dir')?.toLowerCase();
    if (nearestDir === 'rtl' || nearestDir === 'ltr') return nearestDir === 'rtl';
    return doc.documentElement.dir.toLowerCase() === 'rtl';
  };

  // The field and the shadow hosts around it: document-level hit testing
  // reports a field inside an open shadow root as its host element.
  const fieldChain = (): Set<Element> => {
    const chain = new Set<Element>([input]);
    let root = input.getRootNode();
    while (root instanceof ShadowRoot) {
      chain.add(root.host);
      root = root.host.getRootNode();
    }
    return chain;
  };

  const overlapsPageIcon = (x: number, y: number): boolean => {
    if (!view || typeof view.document.elementsFromPoint !== 'function') return false;
    const stack = view.document.elementsFromPoint(x, y);
    const field = fieldChain();
    for (const element of stack) {
      if (element === host || field.has(element)) return false;
      // Anything stacked above the field at the icon's spot is the page's own.
      if (element === doc.documentElement || element === doc.body) return false;
      return true;
    }
    return false;
  };

  const update = () => {
    if (detached || !view) return;
    // Follow the field into or out of the top layer (a modal dialog that
    // opened or closed since the icon was attached).
    const parent = overlayParent(input);
    if (host.parentElement !== parent) parent.append(host);
    button.setAttribute('aria-label', label());
    const rect = input.getBoundingClientRect();
    const shown = input.isConnected && rect.width > 0 && rect.height >= 18
      && rect.bottom > 0 && rect.top < view.innerHeight && rect.right > 0 && rect.left < view.innerWidth
      && (inputHover || iconHover || focused || iconFocused);
    if (!shown) {
      host.style.setProperty('opacity', '0', 'important');
      host.style.setProperty('pointer-events', 'none', 'important');
      host.style.setProperty('visibility', 'hidden', 'important');
      return;
    }
    // The trailing edge first; when the page has its own control there (a
    // show-password eye, a clear button), step inwards past it, up to two
    // icon widths, rather than leaving the field without a Qafl icon.
    const inset = 4;
    const rtl = isRtl();
    const roomy = rect.height >= ROOMY_FIELD;
    const box = roomy ? 28 : 24;
    const y = rect.top + (rect.height - box) / 2;
    let x: number | undefined;
    for (let step = 0; step < 3; step++) {
      const candidate = rtl ? rect.left + inset + step * (box + 8) : rect.right - box - inset - step * (box + 8);
      if (candidate < rect.left || candidate + box > rect.right) break;
      if (!overlapsPageIcon(candidate + box / 2, y + box / 2)) {
        x = candidate;
        break;
      }
    }
    if (x === undefined) {
      host.style.setProperty('opacity', '0', 'important');
      host.style.setProperty('pointer-events', 'none', 'important');
      host.style.setProperty('visibility', 'hidden', 'important');
      return;
    }
    // !important is required on every dynamic property: the host's
    // `all: initial !important` reset would otherwise win over inline styles.
    host.style.setProperty('width', box + 'px', 'important');
    host.style.setProperty('height', box + 'px', 'important');
    const markSize = String(roomy ? 20 : 16);
    mark.setAttribute('width', markSize);
    mark.setAttribute('height', markSize);
    host.style.setProperty('left', x + 'px', 'important');
    host.style.setProperty('top', y + 'px', 'important');
    host.style.setProperty('visibility', 'visible', 'important');
    host.style.setProperty('pointer-events', 'auto', 'important');
    host.style.setProperty('opacity', inputHover || iconHover || iconFocused ? '1' : '0.6', 'important');
  };

  const schedule = () => {
    if (pending || detached || !view) return;
    pending = true;
    rafId = view.requestAnimationFrame(() => {
      rafId = undefined;
      pending = false;
      update();
    });
  };

  const onPointerEnter = () => { inputHover = true; schedule(); };
  const onPointerLeave = () => { inputHover = false; schedule(); };
  const onIconEnter = () => { iconHover = true; schedule(); };
  const onIconLeave = () => { iconHover = false; schedule(); };
  const onFocus = () => { focused = true; schedule(); };
  const onBlur = () => { focused = false; schedule(); };
  const onIconFocus = () => { iconFocused = true; update(); };
  const onIconBlur = () => { iconFocused = false; schedule(); };
  const onScrollOrResize = () => schedule();
  const onPress = (event: Event) => { event.preventDefault(); };
  const onClick = () => { if (!detached) onOpen(); };

  input.addEventListener('pointerenter', onPointerEnter);
  input.addEventListener('pointerleave', onPointerLeave);
  input.addEventListener('focus', onFocus);
  input.addEventListener('blur', onBlur);
  host.addEventListener('pointerenter', onIconEnter);
  host.addEventListener('pointerleave', onIconLeave);
  host.addEventListener('pointerdown', onPress);
  button.addEventListener('click', onClick);
  button.addEventListener('focus', onIconFocus);
  button.addEventListener('blur', onIconBlur);
  view?.addEventListener('scroll', onScrollOrResize, { passive: true, capture: true });
  view?.addEventListener('resize', onScrollOrResize, { passive: true });

  const observer = typeof ResizeObserver !== 'undefined' ? new ResizeObserver(schedule) : undefined;
  observer?.observe(input);
  schedule();

  return () => {
    if (detached) return;
    detached = true;
    pending = false;
    marks.delete(mark);
    if (rafId !== undefined) {
      view?.cancelAnimationFrame(rafId);
      rafId = undefined;
    }
    observer?.disconnect();
    input.removeEventListener('pointerenter', onPointerEnter);
    input.removeEventListener('pointerleave', onPointerLeave);
    input.removeEventListener('focus', onFocus);
    input.removeEventListener('blur', onBlur);
    host.removeEventListener('pointerenter', onIconEnter);
    host.removeEventListener('pointerleave', onIconLeave);
    host.removeEventListener('pointerdown', onPress);
    button.removeEventListener('click', onClick);
    button.removeEventListener('focus', onIconFocus);
    button.removeEventListener('blur', onIconBlur);
    view?.removeEventListener('scroll', onScrollOrResize, { capture: true });
    view?.removeEventListener('resize', onScrollOrResize);
    host.remove();
  };
}
