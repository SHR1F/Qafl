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
 * The soft shadow and 1 px ring under the inline menu and the save card
 * (polish guide §E). They are drawn on the page's own iframe element, where
 * the extension's stylesheets do not reach, so this is the one copy of the
 * --shadow-menu token from shared/tokens.css (tests/tokens.test.ts keeps
 * the two equal).
 */
export const MENU_SHADOW = '0 12px 32px -12px rgba(14, 40, 32, 0.35), 0 0 0 1px rgba(14, 40, 32, 0.08)';

/**
 * Where the field icon and the inline menu are attached. A field inside a
 * modal <dialog> or an open popover sits in the browser's top layer, which
 * paints above every z-index; UI attached to <html> would be drawn under
 * the dialog, unclickable, and the menu's visibility check would refuse
 * every choice. Such UI is attached inside that top-layer element instead.
 */
export function overlayParent(field: Element): Element {
  let node: Element | null = field;
  while (node) {
    if (isTopLayer(node)) return node;
    const parent: Element | null = node.parentElement;
    if (parent) {
      node = parent;
    } else {
      const root = node.getRootNode();
      node = root instanceof ShadowRoot ? root.host : null;
    }
  }
  return field.ownerDocument.documentElement;
}

/**
 * Where the save card goes. An open modal dialog makes everything outside it unclickable and paints
 * above it, so the card goes inside the last one open, else on the page itself.
 */
export function cardParent(doc: Document): Element {
  return [...doc.querySelectorAll('dialog[open]')].filter(isTopLayer).at(-1) ?? doc.documentElement;
}

function isTopLayer(element: Element): boolean {
  try {
    if (element.localName === 'dialog' && element.matches(':modal')) return true;
  } catch {
    // :modal is unknown to this engine; fall through.
  }
  try {
    if (element.hasAttribute('popover') && element.matches(':popover-open')) return true;
  } catch {
    // :popover-open is unknown to this engine.
  }
  return false;
}
