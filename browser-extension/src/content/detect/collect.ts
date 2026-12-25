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

function* walkElements(root: ParentNode): Generator<Element> {
  for (const child of Array.from(root.childNodes)) {
    if (!(child instanceof Element)) continue;
    yield child;
    if (child.shadowRoot) yield* walkElements(child.shadowRoot);
    yield* walkElements(child);
  }
}

/** True when the element, or anything under it, has an open shadow root. */
export function hasOpenShadowRoot(element: Element): boolean {
  if (element.shadowRoot) return true;
  for (const child of walkElements(element)) if (child.shadowRoot) return true;
  return false;
}

/** All inputs under a scope in document order, including open shadow roots. */
export function collectInputs(scope: ParentNode): HTMLInputElement[] {
  const inputs: HTMLInputElement[] = [];
  for (const element of walkElements(scope)) {
    if (element instanceof HTMLInputElement) inputs.push(element);
  }
  return inputs;
}

/** Elements matching a selector under a scope, including open shadow roots. */
export function collectMatching(scope: ParentNode, selector: string): HTMLElement[] {
  const found: HTMLElement[] = [];
  for (const element of walkElements(scope)) {
    if (element instanceof HTMLElement && element.matches(selector)) found.push(element);
  }
  return found;
}

/** True when the element is the scope or sits under it, crossing shadow hosts. */
export function containsDeep(scope: ParentNode, element: Element): boolean {
  let node: Node | null = element;
  while (node) {
    if (node === scope) return true;
    if (node instanceof ShadowRoot) node = node.host;
    else node = node.parentNode;
  }
  return false;
}
