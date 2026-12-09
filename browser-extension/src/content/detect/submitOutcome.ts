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

import type { SaveDraft } from '../../shared/messages';
import { collectInputs, collectMatching } from './collect';

/** Alert/live-region texts and aria-invalid fields present before a submit. */
export interface ErrorSnapshot {
  alerts: Map<Element, string>;
  invalid: Set<Element>;
}

export function captureErrorSnapshot(root: Document, fields: readonly Element[] = []): ErrorSnapshot {
  const alerts = new Map<Element, string>();
  // collectMatching crosses open shadow roots, where login forms often live.
  for (const element of collectMatching(root, '[role="alert"], [aria-live]')) {
    alerts.set(element, element.textContent?.trim() ?? '');
  }
  const invalid = new Set<Element>();
  for (const field of fields) {
    if (field.getAttribute('aria-invalid') === 'true') invalid.add(field);
  }
  return { alerts, invalid };
}

/**
 * True when a new error appeared after the snapshot: alert/live-region text
 * that was not there before, or aria-invalid="true" on a login field (the
 * submitted fields, plus any input now inside the submitted scope) that was
 * not already invalid in the snapshot.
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
  /** How long to wait for the success signal. Defaults to 5 s. */
  timeoutMs?: number;
  pollMs?: number;
  onSuccess: () => void;
  onFailure: () => void;
}

/**
 * Watches a just-submitted login form for up to timeoutMs. Success is the
 * submitted form or its password field being removed/hidden with no new
 * error in between; anything else at the deadline (form still there, or an
 * error appeared at any point) is failure. A full navigation needs no
 * watcher: the old document dies and the next page asks for the draft.
 */
export function watchLoginOutcome(options: WatchLoginOutcomeOptions): LoginOutcomeWatch {
  const timeoutMs = options.timeoutMs ?? 5000;
  const pollMs = options.pollMs ?? 100;
  const fields = options.fields ?? [];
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
    if (!errorSeen && gone()) finish(true);
  };

  interval = setInterval(evaluate, pollMs);
  timeout = setTimeout(() => {
    if (done) return;
    if (hasNewError(options.root, options.snapshot, fields, options.scope)) errorSeen = true;
    finish(!errorSeen && gone());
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

export interface LoginOutcomeTrackerOptions {
  root: Document;
  scope: ParentNode;
  password: HTMLInputElement;
  fields?: readonly Element[];
  snapshot: ErrorSnapshot;
  timeoutMs?: number;
  pollMs?: number;
  /** Re-checked at show time (settings, connection, security version). */
  canShow?: () => boolean;
  show: (draft: SaveDraft) => void;
  dismiss: (draft: SaveDraft) => void;
}

/**
 * Holds a save draft created on submit and shows it only after the login
 * succeeded. The draft may arrive before or after the success signal; an
 * error or a 5 s timeout drops it (dismiss, never "never ask"). Cancelling
 * (superseded submit, page hide, disconnect) touches no draft: a navigation
 * keeps its draft for the next page, which asks for it itself.
 */
export class LoginOutcomeTracker {
  private watch?: LoginOutcomeWatch;
  private draft?: SaveDraft;
  private succeeded = false;
  private failed = false;
  private settled = false;
  private cancelled = false;

  constructor(private readonly options: LoginOutcomeTrackerOptions) {}

  begin() {
    if (this.cancelled || this.settled || this.watch) return;
    this.watch = watchLoginOutcome({
      root: this.options.root,
      scope: this.options.scope,
      password: this.options.password,
      fields: this.options.fields,
      snapshot: this.options.snapshot,
      timeoutMs: this.options.timeoutMs,
      pollMs: this.options.pollMs,
      onSuccess: () => this.onSignal(true),
      onFailure: () => this.onSignal(false),
    });
  }

  setDraft(draft: SaveDraft | null) {
    if (this.cancelled || this.settled) return;
    if (!draft) {
      this.cancel();
      return;
    }
    this.draft = draft;
    if (this.succeeded) this.settleShow();
    else if (this.failed) this.settleDismiss();
  }

  cancel() {
    if (this.settled || this.cancelled) return;
    this.cancelled = true;
    this.watch?.cancel();
  }

  get pending(): boolean {
    return !this.settled && !this.cancelled;
  }

  private onSignal(success: boolean) {
    if (this.cancelled || this.settled) return;
    if (success) this.succeeded = true;
    else this.failed = true;
    if (!this.draft) return;
    if (success) this.settleShow();
    else this.settleDismiss();
  }

  private settleShow() {
    if (this.settled || this.cancelled || !this.draft) return;
    this.settled = true;
    this.watch?.cancel();
    const draft = this.draft;
    const clean = !hasNewError(
      this.options.root, this.options.snapshot, this.options.fields ?? [], this.options.scope,
    );
    if (clean && (this.options.canShow?.() ?? true)) this.options.show(draft);
    else this.options.dismiss(draft);
  }

  private settleDismiss() {
    if (this.settled || this.cancelled || !this.draft) return;
    this.settled = true;
    this.watch?.cancel();
    this.options.dismiss(this.draft);
  }
}
