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

import { collectInputs, collectMatching } from './collect';
import { containsErrorText } from './lexicon';

/** Alert/live-region texts and aria-invalid fields present before a submit. */
export interface ErrorSnapshot {
  alerts: Map<Element, string>;
  invalid: Set<Element>;
  /** Error-lexicon texts already visible near the form before the submit. */
  errorTexts: Set<string>;
}

function scopeText(scope: ParentNode): string {
  return scope instanceof Element ? (scope.textContent ?? '') : '';
}

export function captureErrorSnapshot(
  root: Document,
  fields: readonly Element[] = [],
  scope?: ParentNode,
): ErrorSnapshot {
  const alerts = new Map<Element, string>();
  // collectMatching crosses open shadow roots, where login forms often live.
  for (const element of collectMatching(root, '[role="alert"], [aria-live]')) {
    alerts.set(element, element.textContent?.trim() ?? '');
  }
  const invalid = new Set<Element>();
  for (const field of fields) {
    if (field.getAttribute('aria-invalid') === 'true') invalid.add(field);
  }
  const errorTexts = new Set<string>();
  if (scope) {
    const text = scopeText(scope).trim();
    if (text && containsErrorText(text)) errorTexts.add(text);
  }
  return { alerts, invalid, errorTexts };
}

/**
 * True when a new error appeared after the snapshot: alert/live-region text
 * that was not there before, aria-invalid="true" on a login field that was
 * not already invalid, or error-lexicon words (any supported language) in
 * the submitted form's text that were not visible before the submit.
 */
export function hasNewError(
  root: Document,
  snapshot: ErrorSnapshot,
  fields: readonly Element[] = [],
  scope?: ParentNode,
): boolean {
  for (const element of collectMatching(root, '[role="alert"], [aria-live]')) {
    const text = element.textContent?.trim() ?? '';
    if (text && snapshot.alerts.get(element) !== text) return true;
  }
  const candidates = new Set<Element>(fields);
  if (scope) {
    for (const input of collectInputs(scope)) candidates.add(input);
  }
  for (const field of candidates) {
    if (field.getAttribute('aria-invalid') === 'true' && !snapshot.invalid.has(field)) return true;
  }
  if (scope) {
    const text = scopeText(scope).trim();
    if (text && containsErrorText(text) && !snapshot.errorTexts.has(text)) return true;
  }
  return false;
}

/** True when the element (or an ancestor, across shadow hosts) is gone or hidden. */
export function isRemovedOrHidden(element: Element): boolean {
  if (!element.isConnected) return true;
  const view = element.ownerDocument.defaultView;
  let current: Element | null = element;
  while (current) {
    if (current.matches('[hidden], [inert], [aria-hidden="true"]')) return true;
    const computed = view?.getComputedStyle(current);
    if (computed && (computed.display === 'none' || computed.visibility === 'hidden' || computed.opacity === '0')) return true;
    const parent: Element | null = current.parentElement;
    if (parent) current = parent;
    else {
      const root = current.getRootNode();
      current = root instanceof ShadowRoot ? root.host : null;
    }
  }
  const rect = element.getBoundingClientRect();
  if (rect.width === 0 || rect.height === 0) return true;
  try {
    return element.checkVisibility?.({ checkOpacity: true, checkVisibilityCSS: true }) === false;
  } catch {
    return false;
  }
}

export interface LoginOutcomeWatch {
  cancel: () => void;
}

export interface WatchLoginOutcomeOptions {
  root: Document;
  scope: ParentNode;
  password: HTMLInputElement;
  fields?: readonly Element[];
  snapshot: ErrorSnapshot;
  /** URL at submit time; a change by decision time means success. */
  submitUrl?: string;
  /** Injectable current-URL source (defaults to the document location). */
  getUrl?: () => string;
  /** How long to watch. Defaults to 1.5 s per the design spec. */
  timeoutMs?: number;
  pollMs?: number;
  onSuccess: () => void;
  onFailure: () => void;
}

/**
 * Watches a just-submitted form for up to timeoutMs (1.5 s by default).
 * Success: the form or its password field is removed/hidden, the URL
 * changes, or the window ends with no visible error. Failure: a new error
 * (alert text, aria-invalid, or lexicon error words near the form) appears
 * at any point in the window. A full navigation needs no watcher: the old
 * document dies and the background holds the submitted draft itself.
 */
export function watchLoginOutcome(options: WatchLoginOutcomeOptions): LoginOutcomeWatch {
  const timeoutMs = options.timeoutMs ?? 1500;
  const pollMs = options.pollMs ?? 50;
  const fields = options.fields ?? [];
  const getUrl = options.getUrl ?? (() => options.root.location?.href ?? '');
  const submitUrl = options.submitUrl ?? getUrl();
  let done = false;
  let errorSeen = false;
  let interval: ReturnType<typeof setInterval> | undefined;
  let timeout: ReturnType<typeof setTimeout> | undefined;
  let observer: MutationObserver | undefined;

  const cleanup = () => {
    if (interval !== undefined) clearInterval(interval);
    if (timeout !== undefined) clearTimeout(timeout);
    observer?.disconnect();
    interval = timeout = undefined;
    observer = undefined;
  };
  const finish = (success: boolean) => {
    if (done) return;
    done = true;
    cleanup();
    if (success) options.onSuccess();
    else options.onFailure();
  };
  const gone = () =>
    isRemovedOrHidden(options.password)
    || (options.scope instanceof Element && isRemovedOrHidden(options.scope));
  const evaluate = () => {
    if (done) return;
    if (hasNewError(options.root, options.snapshot, fields, options.scope)) errorSeen = true;
    if (errorSeen) {
      finish(false);
      return;
    }
    if (gone() || getUrl() !== submitUrl) finish(true);
  };

  interval = setInterval(evaluate, pollMs);
  timeout = setTimeout(() => {
    if (done) return;
    if (hasNewError(options.root, options.snapshot, fields, options.scope)) errorSeen = true;
    // At the deadline, no visible error after 1.5 s counts as success.
    finish(!errorSeen);
  }, timeoutMs);
  if (typeof MutationObserver !== 'undefined') {
    observer = new MutationObserver(evaluate);
    observer.observe(options.root.documentElement, {
      childList: true, subtree: true, characterData: true, attributes: true,
    });
  }
  evaluate();
  return {
    cancel: () => {
      if (done) return;
      done = true;
      cleanup();
    },
  };
}
