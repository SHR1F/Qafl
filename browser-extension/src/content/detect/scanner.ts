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

import type { FieldKind, FormIntent } from '../../shared/contract';
import { collectInputs, collectMatching, hasOpenShadowRoot } from './collect';
import { classifyScope, scopeFor } from './form';
import type { ClassifiedScope, DetectedIntent, FormFields } from './form';

export interface DetectedField {
  input: HTMLInputElement;
  kind: FieldKind;
}

export interface ScanSnapshot {
  intent: DetectedIntent;
  kinds: FieldKind[];
  fields: DetectedField[];
  scopes: ClassifiedScope[];
}

export interface ScannerOptions {
  /** Batched scheduling; defaults to requestIdleCallback (200 ms timeout). */
  scheduleIdle?: (callback: () => void) => void;
}

const INTENT_PRIORITY: DetectedIntent[] = ['login', 'signup', 'changePassword', 'otp', 'identifierFirst', 'ignore'];

function aggregate(scopes: ClassifiedScope[]): ScanSnapshot {
  let intent: DetectedIntent = 'ignore';
  for (const candidate of INTENT_PRIORITY) {
    if (scopes.some(scope => scope.intent === candidate)) {
      intent = candidate;
      break;
    }
  }
  const kinds: FieldKind[] = [];
  const fields: DetectedField[] = [];
  const push = (input: HTMLInputElement | undefined, kind: FieldKind) => {
    if (input && !fields.some(field => field.input === input)) {
      fields.push({ input, kind });
      if (!kinds.includes(kind)) kinds.push(kind);
    }
  };
  for (const { fields: scopeFields } of scopes) {
    push(scopeFields.username, 'username');
    push(scopeFields.password, 'password');
    for (const input of scopeFields.newPasswords) push(input, 'newPassword');
    if (scopeFields.otpGroup) for (const input of scopeFields.otpGroup) push(input, 'otp');
    else push(scopeFields.otp, 'otp');
  }
  return { intent, kinds, fields, scopes };
}

function sameSnapshot(a: ScanSnapshot | undefined, b: ScanSnapshot): boolean {
  if (!a) return false;
  if (a.intent !== b.intent) return false;
  if (a.fields.length !== b.fields.length) return false;
  return a.fields.every((field, index) => field.input === b.fields[index].input && field.kind === b.fields[index].kind);
}

function isQaflOverlay(node: Node): boolean {
  if (!(node instanceof Element)) return false;
  if (node.hasAttribute('data-qafl-field-icon')) return true;
  if (node instanceof HTMLIFrameElement) {
    const src = node.getAttribute('src') ?? '';
    if (src.includes('menu.html') || src.includes('prompt.html')) return true;
  }
  return false;
}

const OBSERVED: MutationObserverInit = {
  childList: true, subtree: true, attributes: true, characterData: true,
};

const VISUAL_EVENTS = ['transitionend', 'transitioncancel', 'animationend', 'animationcancel'] as const;

/**
 * Incremental page scanner. Runs a full scan on start (the content script
 * itself runs at document_idle), then re-scans only the scopes touched by
 * each MutationObserver batch (plus CSS transition/animation completions so
 * animated SPA step swaps are detected as soon as fields become visible).
 * Walks open shadow roots; every frame (same-origin or cross-origin) runs
 * its own content script and therefore its own scanner. Each batch is timed
 * into `lastBatchMs` (budget: 2 ms, hard-fail above 4 ms in tests on a
 * 2,000-node fixture).
 */
export class PageScanner {
  private observer?: MutationObserver;
  private observedRoots = new WeakSet<ShadowRoot>();
  private timer?: ReturnType<typeof setTimeout>;
  private started = false;
  private scheduled = false;
  private dirtyScopes = new Set<ParentNode>();
  private needsFullScan = true;
  private cache = new Map<ParentNode, ClassifiedScope>();
  private signatures = new Map<ParentNode, string>();
  private last?: ScanSnapshot;
  lastBatchMs = 0;

  private readonly onVisualEnd = (event: Event) => {
    const target = event.target;
    if (!(target instanceof Element) || isQaflOverlay(target)) return;
    if (!(target instanceof HTMLInputElement) && !target.querySelector('input') && !target.shadowRoot) return;
    this.needsFullScan = true;
    this.schedule();
  };

  constructor(
    private readonly root: Document,
    private readonly onScan: (snapshot: ScanSnapshot) => void,
    private readonly options: ScannerOptions = {},
  ) {}

  get snapshot(): ScanSnapshot | undefined {
    return this.last;
  }

  start(): void {
    if (this.started) return;
    this.started = true;
    this.scanNow(true);
    for (const eventName of VISUAL_EVENTS) {
      this.root.addEventListener(eventName, this.onVisualEnd, true);
    }
    if (typeof MutationObserver === 'undefined' || !this.root.documentElement) return;
    this.observer = new MutationObserver(mutations => this.onMutations(mutations));
    this.observer.observe(this.root.documentElement, OBSERVED);
    this.observeShadowRoots(collectInputs(this.root));
  }

  stop(): void {
    this.started = false;
    this.observer?.disconnect();
    this.observer = undefined;
    this.observedRoots = new WeakSet();
    if (this.timer !== undefined) {
      clearTimeout(this.timer);
      this.timer = undefined;
    }
    for (const eventName of VISUAL_EVENTS) {
      this.root.removeEventListener(eventName, this.onVisualEnd, true);
    }
    this.dirtyScopes.clear();
    this.scheduled = false;
  }

  /** Full scan now; notifies the callback only when the snapshot changed. */
  scanNow(forceNotify = false): ScanSnapshot {
    const started = performance.now();
    const snapshot = this.computeAll(true);
    this.lastBatchMs = performance.now() - started;
    if (forceNotify || !sameSnapshot(this.last, snapshot)) {
      this.last = snapshot;
      this.onScan(snapshot);
    } else {
      this.last = snapshot;
    }
    return snapshot;
  }

  /** Run one pending batched scan (used by tests with a manual scheduler). */
  flushBatch(): ScanSnapshot {
    this.scheduled = false;
    const started = performance.now();
    const snapshot = this.recomputeDirty();
    this.lastBatchMs = performance.now() - started;
    // Store first: the callback reads `snapshot` (the account on this step,
    // the scope to fill) and must see this scan, not the step before it.
    const changed = !sameSnapshot(this.last, snapshot);
    this.last = snapshot;
    if (changed) this.onScan(snapshot);
    return snapshot;
  }

  /**
   * A mutation inside a shadow root is not reported to an observer of the
   * document: watch the open roots that hold fields too, so the next step of
   * a sign-in drawn in one is seen.
   */
  private observeShadowRoots(inputs: HTMLInputElement[]): void {
    if (!this.observer) return;
    for (const input of inputs) {
      let root = input.getRootNode();
      while (root instanceof ShadowRoot && !this.observedRoots.has(root)) {
        this.observedRoots.add(root);
        this.observer.observe(root, OBSERVED);
        root = root.host.getRootNode();
      }
    }
  }

  private schedule(): void {
    if (!this.started || this.scheduled) return;
    this.scheduled = true;
    if (this.options.scheduleIdle) {
      this.options.scheduleIdle(() => {
        if (!this.started) {
          this.scheduled = false;
          return;
        }
        this.flushBatch();
      });
      return;
    }
    this.timer = setTimeout(() => {
      this.timer = undefined;
      if (!this.started) {
        this.scheduled = false;
        return;
      }
      this.flushBatch();
    }, 0);
  }

  private onMutations(mutations: MutationRecord[]): void {
    let touched = false;
    for (const mutation of mutations) {
      if (isQaflOverlay(mutation.target)) continue;
      if (mutation.type === 'attributes' || mutation.type === 'characterData') {
        touched = true;
        const target = mutation.target instanceof HTMLInputElement ? mutation.target : null;
        if (target) this.dirtyScopes.add(scopeFor(target));
        else this.needsFullScan = true;
        continue;
      }
      for (const node of Array.from(mutation.addedNodes)) {
        if (isQaflOverlay(node)) continue;
        touched = true;
        this.markDirty(node);
      }
      for (const node of Array.from(mutation.removedNodes)) {
        if (isQaflOverlay(node)) continue;
        touched = true;
        // A removed subtree can take a whole scope with it: rescan fully.
        if (node instanceof Element && (node.querySelector('input, form') || node instanceof HTMLInputElement)) {
          this.needsFullScan = true;
        }
      }
    }
    if (!touched) return;
    this.schedule();
  }

  private markDirty(node: Node): void {
    if (node instanceof HTMLInputElement) {
      this.dirtyScopes.add(scopeFor(node));
      return;
    }
    if (!(node instanceof Element)) return;
    const inputs = collectInputs(node);
    for (const input of inputs) this.dirtyScopes.add(scopeFor(input));
    // A web component draws its fields in its own shadow root, often a moment
    // after it was added: look at the whole page once this batch runs.
    if (hasOpenShadowRoot(node)) this.needsFullScan = true;
  }

  private recomputeDirty(): ScanSnapshot {
    if (this.needsFullScan || this.dirtyScopes.size === 0 && this.needsInitial()) {
      this.needsFullScan = false;
      this.dirtyScopes.clear();
      return this.computeAll(true);
    }
    for (const scope of this.dirtyScopes) {
      // A scope that left the document contributes nothing any more.
      if (scope instanceof Element && !scope.isConnected) {
        this.cache.delete(scope);
        this.signatures.delete(scope);
      } else {
        this.classifyCached(scope);
      }
    }
    this.dirtyScopes.clear();
    // Scopes whose fields vanished without a mutation record (defensive).
    for (const scope of Array.from(this.cache.keys())) {
      if (scope instanceof Element && !scope.isConnected) {
        this.cache.delete(scope);
        this.signatures.delete(scope);
      }
    }
    return aggregate([...this.cache.values()]);
  }

  private needsInitial(): boolean {
    return this.cache.size === 0;
  }

  /**
   * Cheap signature of everything classification reads from a scope: input
   * attributes and labels, form attributes and button texts. When it is
   * unchanged the cached classification is reused, so a batch touching one
   * field of a large page costs a small subtree walk, not a re-style.
   */
  private scopeSignature(scope: ParentNode): string {
    const parts: string[] = [];
    if (scope instanceof Element) {
      parts.push(scope.id, scope.getAttribute('class') ?? '', scope.getAttribute('action') ?? '',
        scope.getAttribute('title') ?? '', scope.getAttribute('aria-label') ?? '');
    }
    // One walk for labels and buttons. Reading input.labels or layout here
    // would force document-wide work on every batch; label texts come from
    // the scope walk plus the wrapping label instead. Visibility is
    // rechecked at fill time, so rects stay out of the signature.
    const labelTextByFor = new Map<string, string>();
    const buttonParts: string[] = [];
    for (const element of collectMatching(scope, 'label, button, input[type="submit"], input[type="button"], [role="button"]')) {
      if (element instanceof HTMLLabelElement) {
        const forId = element.htmlFor;
        if (forId) labelTextByFor.set(forId, element.textContent ?? '');
      } else {
        buttonParts.push(element.textContent ?? '', element.getAttribute('aria-label') ?? '',
          element instanceof HTMLInputElement ? element.value : '');
      }
    }
    for (const input of collectInputs(scope)) {
      const labels = [
        input.id ? labelTextByFor.get(input.id) ?? '' : '',
        input.closest('label')?.textContent ?? '',
      ].join('|');
      const labelledBy = (input.getAttribute('aria-labelledby') ?? '').split(/\s+/).filter(Boolean)
        .map(id => (input.getRootNode() as Document | ShadowRoot).getElementById?.(id)?.textContent ?? '')
        .join('|');
      parts.push([
        input.id, input.name, input.type, input.className ?? '', input.getAttribute('style') ?? '',
        input.getAttribute('autocomplete') ?? 'off', input.getAttribute('aria-label') ?? '',
        input.placeholder ?? '', input.title ?? '', String(input.maxLength),
        input.getAttribute('inputmode') ?? '', input.pattern ?? '',
        String(input.disabled), String(input.readOnly), String(input.hidden),
        input.getAttribute('aria-hidden') ?? '',
        String((input as HTMLElement & { inert?: boolean }).inert ?? false),
        labels, labelledBy,
      ].join(' '));
    }
    parts.push(...buttonParts);
    return parts.join('\n');
  }

  private classifyCached(scope: ParentNode): void {
    const signature = this.scopeSignature(scope);
    if (this.signatures.get(scope) === signature && this.cache.has(scope)) return;
    this.signatures.set(scope, signature);
    this.cache.set(scope, classifyScope(scope));
  }

  private computeAll(force = false): ScanSnapshot {
    if (force) this.signatures.clear();
    this.cache.clear();
    const inputs = collectInputs(this.root);
    this.observeShadowRoots(inputs);
    const scopes = new Set<ParentNode>();
    for (const input of inputs) scopes.add(scopeFor(input));
    // Form-like containers with no <form> ancestor still group their fields.
    for (const scope of scopes) this.classifyCached(scope);
    // A scope that only borrowed inputs from shadow roots is already covered
    // via scopeFor; the document scope covers formless pages.
    if (scopes.size === 0 && inputs.length) this.classifyCached(this.root);
    return aggregate([...this.cache.values()]);
  }
}

export type { FormFields, FormIntent };
