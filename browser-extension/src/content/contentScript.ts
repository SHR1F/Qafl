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

import type {
  BackgroundEvent, FieldKind, PageEvent, SaveDraft, Settings,
} from '../shared/contract';
import { loadSettings } from '../shared/settings';
import { registrableDomain } from '../shared/psl';
import { shownAccount } from './detect/account';
import { describePage } from './detect/describe';
import {
  classifyScope, detectIntent, fieldKind, fieldsIn, scopeFor,
} from './detect/form';
import { hintsOf, hits } from './detect/lexicon';
import { captureErrorSnapshot, watchLoginOutcome } from './detect/submitOutcome';
import type { LoginOutcomeWatch } from './detect/submitOutcome';
import { PageScanner } from './detect/scanner';
import type { ScanSnapshot } from './detect/scanner';
import { GestureTracker, fillFields, liveInput, refillRedrawn, verifyFill } from './fill';
import { executePress, planSubmit, waitUntilReady } from './autoSubmit';
import type { FillTarget } from './fill';
import { startPasskeyRelay, type PasskeyRelay } from './passkeyRelay';
import {
  attachFieldIcon, closeInlineMenu, closeSavePrompt, isInlineMenuOpen, openInlineMenu, setFieldIconsLocked, showSavePrompt,
} from './ui/index';
import { setUiLanguage } from './ui/strings';
import { resolveLanguage } from '../shared/language';

/** http(s) page URL worth running on: https anywhere, http only on loopback. */
function siteUrl(raw: string | undefined): URL | undefined {
  if (!raw) return;
  try {
    const url = new URL(raw);
    if (url.origin === 'null' || url.username || url.password) return;
    if (url.protocol !== 'https:' && !(url.protocol === 'http:' && ['localhost', '127.0.0.1'].includes(url.hostname))) {
      return;
    }
    url.hash = '';
    return url;
  } catch {
    return;
  }
}

function hostOfOrigin(origin: string): string {
  try {
    return new URL(origin).hostname;
  } catch {
    return '';
  }
}

/** Registrable domain (via PSL) for per-site settings keys. */
function siteKey(hostname: string): string {
  return registrableDomain(hostname) || hostname;
}

const ancestorOrigins = Array.from(location.ancestorOrigins ?? []);
const sameOriginFrame = ancestorOrigins.every(origin => origin === location.origin);
const crossOriginFrame = !sameOriginFrame && location.protocol === 'https:'
  && location.origin.startsWith('https://')
  && ancestorOrigins.length > 0 && ancestorOrigins.every(origin => !!siteUrl(origin));
const trustedFrame = !!siteUrl(location.href) && location.origin !== 'null'
  && window.origin === location.origin && (sameOriginFrame || crossOriginFrame);

if (trustedFrame) start();

function start() {
  let settings: Settings | undefined;
  let uiLanguage = resolveLanguage('auto');
  setUiLanguage(uiLanguage);
  const gestures = new GestureTracker(5000);
  const icons = new Map<HTMLInputElement, { kind: FieldKind; detach: () => void }>();
  const matchesCache = new Map<string, { at: number; count: number }>();
  const matchesInFlight = new Map<string, Promise<number>>();
  let lastEmittedStep: string | undefined;
  let outcomeWatch: LoginOutcomeWatch | undefined;
  let lastCapture: { scope: ParentNode; at: number } | undefined;
  let rememberedIdentifier: { value: string; until: number } | undefined;
  // The account this page shows on its sign-in step, last told to the background.
  let sentAccount: string | undefined;
  // Set when the page triggers an active WebAuthn passkey prompt.
  let passkeyPromptActive = false;
  let passkeys: PasskeyRelay | undefined;
  // The field the user opened the inline menu from, pinned when they choose
  // an item so the fill lands there even if focus moved or the page
  // re-rendered the field in the meantime.
  let pinnedField: { input: HTMLInputElement; until: number } | undefined;
  // Our own fill and the menu's focus hand-back raise focus events; the menu
  // must not pop open again on them.
  let menuQuietUntil = 0;

  function quietMenu(ms: number): void {
    menuQuietUntil = Math.max(menuQuietUntil, Date.now() + ms);
  }

  // A frame from another site than the page (an embedded identity
  // provider, or something pretending to be one): the menu names both.
  const crossOrigin = crossOriginFrame ? {
    frame: location.hostname,
    top: hostOfOrigin(ancestorOrigins[ancestorOrigins.length - 1] ?? ''),
  } : undefined;

  /**
   * The account for this menu: the one the page shows, else (opened on a
   * password or code field) the account already typed in the same form,
   * which is the one the form will sign in to.
   */
  function accountFor(input: HTMLInputElement, kind: FieldKind): string {
    const shown = currentAccount();
    if (shown || kind === 'username') return shown;
    const typed = fieldsIn(scopeFor(input), input).username?.value.trim() ?? '';
    return typed.length >= 2 && typed.length <= 254 ? typed : '';
  }

  /** Whether this new-password field belongs to a form that changes an existing password. */
  function changesPassword(input: HTMLInputElement, kind: FieldKind): boolean {
    if (kind !== 'newPassword') return false;
    const fields = fieldsIn(scopeFor(input), input);
    return !!fields.password && fields.newPasswords.length > 0;
  }

  function openMenu(input: HTMLInputElement, kind: FieldKind): void {
    openInlineMenu(input, kind, location.href, {
      crossOrigin,
      account: accountFor(input, kind),
      change: changesPassword(input, kind),
      onPasskey: passkeys?.offered() && (kind === 'username' || kind === 'password') ? () => void passkeys?.use() : undefined,
      onSelect: anchor => {
        pinnedField = { input: anchor, until: Date.now() + 15_000 };
        quietMenu(2000);
      },
    });
  }

  if (window === window.top) {
    // A passkey prompt is open while its request is pending: no auto press then.
    passkeys = startPasskeyRelay(active => {
      passkeyPromptActive = active;
    });
  }

  function siteListed(list: string[]): boolean {
    const host = location.hostname;
    const key = siteKey(host);
    return list.some(entry => entry === host || entry === key);
  }

  function sendPageEvent(event: PageEvent): void {
    try {
      const pending = chrome.runtime.sendMessage(event) as Promise<unknown> | undefined;
      pending?.catch(() => {});
    } catch {
      // The background may not be listening yet; detection is best-effort.
    }
  }

  // Settings are read from extension storage directly: the background serves
  // its typed requests to extension pages only, never to a web page's frame.
  function refreshSettings(): void {
    void loadSettings().then(value => {
      settings = value;
      const language = resolveLanguage(value.language);
      if (language !== uiLanguage) {
        // Re-label the field icons in the new language at once.
        uiLanguage = language;
        setUiLanguage(language);
        for (const attached of icons.values()) attached.detach();
        icons.clear();
      }
      syncIcons(scanner.snapshot);
    }).catch(() => {
      // Keep the last known settings.
    });
  }

  try {
    chrome.storage?.onChanged?.addListener((changes, area) => {
      if (area === 'sync' && changes.settings) refreshSettings();
    });
  } catch {
    // Storage events are unavailable here; settings refresh on focus instead.
  }

  function cachedMatchesFor(url: string): number | undefined {
    const cached = matchesCache.get(url);
    return cached && Date.now() - cached.at < 60_000 ? cached.count : undefined;
  }

  function matchesFor(url: string): Promise<number> {
    const cached = cachedMatchesFor(url);
    if (cached !== undefined) return Promise.resolve(cached);
    const pending = matchesInFlight.get(url);
    if (pending) return pending;
    let reply: Promise<unknown>;
    try {
      reply = chrome.runtime.sendMessage({ type: 'pageLoginCount' }) as Promise<unknown>;
    } catch {
      return Promise.resolve(0);
    }
    const request = Promise.resolve(reply).then(value => {
      const parsed = value as { ok?: boolean; value?: { count?: unknown; unavailable?: unknown } } | undefined;
      if (!parsed?.ok) return 0;
      const unavailable = parsed.value?.unavailable === true;
      setFieldIconsLocked(unavailable);
      if (unavailable) return 0;
      const count = parsed.value?.count;
      const total = typeof count === 'number' && Number.isFinite(count) ? count : 0;
      matchesCache.set(url, { at: Date.now(), count: total });
      return total;
    }).catch(() => 0).finally(() => {
      if (matchesInFlight.get(url) === request) matchesInFlight.delete(url);
    });
    matchesInFlight.set(url, request);
    return request;
  }

  /** The account this page shows on its sign-in step ('' when it shows none). */
  function currentAccount(snapshot: ScanSnapshot | undefined = scanner.snapshot): string {
    for (const scope of snapshot?.scopes ?? []) {
      if (scope.intent !== 'login' && scope.intent !== 'otp') continue;
      const account = shownAccount(scope.scope, scope.fields);
      if (account) return account;
    }
    return '';
  }

  function reportAccount(snapshot: ScanSnapshot): void {
    if (snapshot.intent !== 'login' && snapshot.intent !== 'otp' && sentAccount === undefined) return;
    const account = currentAccount(snapshot);
    if (account === sentAccount) return;
    sentAccount = account;
    sendPageEvent({ type: 'pageAccount', url: location.href, account });
  }

  function syncIcons(snapshot: ScanSnapshot | undefined): void {
    const detected = new Map<HTMLInputElement, FieldKind>();
    for (const field of snapshot?.fields ?? []) detected.set(field.input, field.kind);
    for (const [input, attached] of Array.from(icons)) {
      if (!input.isConnected || detected.get(input) !== attached.kind) {
        attached.detach();
        icons.delete(input);
      }
    }
    if (settings && (!settings.fieldIcon || siteListed(settings.fieldIconOffSites))) {
      // Turned off while the page is open: the icons go now, not on the next visit.
      for (const attached of icons.values()) attached.detach();
      icons.clear();
      return;
    }
    for (const [input, kind] of detected) {
      if (icons.has(input)) continue;
      const detach = attachFieldIcon(input, kind, () => {
        gestures.markExternalGesture();
        openMenu(input, kind);
      });
      icons.set(input, { kind, detach });
    }
  }

  function onScan(snapshot: ScanSnapshot): void {
    syncIcons(snapshot);
    if (snapshot.intent === 'ignore') {
      lastEmittedStep = undefined;
      return;
    }
    reportAccount(snapshot);
    const stepKey = `${snapshot.intent}:${snapshot.kinds.join(',')}`;
    if (stepKey !== lastEmittedStep) {
      lastEmittedStep = stepKey;
      const account = currentAccount(snapshot);
      sendPageEvent({
        type: 'fieldsDetected', intent: snapshot.intent, kinds: snapshot.kinds,
        ...(account ? { account } : {}),
        ...(submittedHere ? { afterSubmit: true } : {}),
      });
    }
    // Warm the match count so opening the menu on focus is instant.
    void matchesFor(location.href);
  }

  const scanner = new PageScanner(document, onScan);

  // The typed account stays in this script's memory only. Across a page
  // load, the background's sign-in session carries it (never the page's
  // own storage, which the site can read).
  function rememberIdentifier(value: string): void {
    if (!value) return;
    rememberedIdentifier = { value, until: Date.now() + 120_000 };
  }

  function recalledIdentifier(): string {
    return rememberedIdentifier && rememberedIdentifier.until > Date.now() ? rememberedIdentifier.value : '';
  }

  /** Whether a login was submitted while this page (this content script) has been open. */
  let submittedHere = false;

  /** Sends identifierEntered / loginSubmitted and starts the outcome watch. */
  function captureSubmit(scope: ParentNode, anchor?: HTMLInputElement): boolean {
    const now = Date.now();
    if (lastCapture?.scope === scope && now - lastCapture.at < 700) return false;
    const fields = fieldsIn(scope, anchor);
    const intent = detectIntent(fields, scope);
    if (intent === 'identifierFirst') {
      const username = fields.username?.value.trim() ?? '';
      if (!username) return false;
      lastCapture = { scope, at: now };
      rememberIdentifier(username);
      sendPageEvent({ type: 'identifierEntered', url: location.href, username });
      return true;
    }
    if (intent !== 'login' && intent !== 'signup' && intent !== 'changePassword') return false;
    const passwordInput = fields.password ?? fields.newPasswords[0];
    const password = passwordInput?.value ?? '';
    if (!passwordInput || !password) return false;
    lastCapture = { scope, at: now };
    const username = fields.username?.value ?? recalledIdentifier();
    const loginFields = [fields.username, fields.password, ...fields.newPasswords, fields.otp]
      .filter((candidate): candidate is HTMLInputElement => !!candidate);
    // Snapshot errors synchronously, before the page's own submit handler.
    const snapshot = captureErrorSnapshot(document, loginFields, scope);
    const eventIntent = intent;
    submittedHere = true;
    sendPageEvent({
      type: 'loginSubmitted', url: location.href, username, password, intent: eventIntent,
    });
    outcomeWatch?.cancel();
    outcomeWatch = watchLoginOutcome({
      root: document,
      scope,
      password: passwordInput,
      fields: loginFields,
      snapshot,
      submitUrl: location.href,
      onSuccess: () => sendPageEvent({ type: 'loginSucceeded', url: location.href }),
      onFailure: () => sendPageEvent({ type: 'loginFailed', url: location.href }),
    });
    return true;
  }

  function inputFrom(event: Event): HTMLInputElement | undefined {
    return event.composedPath().find(node => node instanceof HTMLInputElement);
  }

  function deepActiveInput(): HTMLInputElement | undefined {
    let active = document.activeElement;
    while (active?.shadowRoot?.activeElement) active = active.shadowRoot.activeElement;
    return active instanceof HTMLInputElement ? active : undefined;
  }

  function kindOf(input: HTMLInputElement): FieldKind | undefined {
    const fromScan = scanner.snapshot?.fields.find(field => field.input === input);
    return fromScan?.kind ?? fieldKind(input);
  }

  function maybeOpenMenuOnFocus(input: HTMLInputElement, kind: FieldKind): void {
    if ((settings && !settings.openMenuOnFocus) || Date.now() < menuQuietUntil) return;
    const cached = cachedMatchesFor(location.href);
    if (cached !== undefined) {
      if (cached > 0 && deepActiveInput() === input && Date.now() >= menuQuietUntil) openMenu(input, kind);
      return;
    }
    void matchesFor(location.href).then(count => {
      if (count > 0 && deepActiveInput() === input && Date.now() >= menuQuietUntil) openMenu(input, kind);
    }).catch(() => {});
  }

  document.addEventListener('focusin', event => {
    if (!event.isTrusted) return;
    gestures.markPageGesture();
    const input = inputFrom(event);
    if (!input) return;
    const kind = kindOf(input);
    // A field the scanner never saw (drawn late inside a web component) gets its icon now.
    if (kind && !scanner.snapshot?.fields.some(field => field.input === input)) scanner.scanNow();
    if (kind) maybeOpenMenuOnFocus(input, kind);
  }, true);

  document.addEventListener('keydown', event => {
    if (!event.isTrusted) return;
    gestures.markPageGesture();
    const input = inputFrom(event);
    if (!input) return;
    if (event.key === 'Escape') {
      closeInlineMenu();
      return;
    }
    // The person is typing their own value: the menu gets out of the way
    // (it opened on focus and would otherwise cover the form's buttons).
    if ((event.key.length === 1 || event.key === 'Backspace' || event.key === 'Delete')
      && !event.ctrlKey && !event.metaKey && !event.altKey) {
      closeInlineMenu();
      return;
    }
    const kind = kindOf(input);
    if (event.key === 'ArrowDown' && kind) {
      // When the menu is already open for this field, let inlineMenu.ts move focus into it.
      if (isInlineMenuOpen(input)) return;
      event.preventDefault();
      openMenu(input, kind);
      return;
    }
    if (event.key === 'Enter' && (kind === 'password' || kind === 'newPassword') && !input.form) {
      // Form-less SPA sign-ins submit from their own keyboard handler.
      captureSubmit(scopeFor(input), input);
    }
  }, true);

  document.addEventListener('click', event => {
    if (!event.isTrusted) return;
    gestures.markPageGesture();
    const control = event.composedPath().find(node => node instanceof HTMLElement
      && node.matches('button, input[type="submit"], input[type="button"], [role="button"]')) as HTMLElement | undefined;
    if (!control) return;
    const form = control instanceof HTMLButtonElement || control instanceof HTMLInputElement ? control.form : null;
    const root = control.getRootNode();
    const scope: ParentNode = form ?? control.closest('[role="form"], fieldset') ?? (root as ParentNode);
    const anchor = deepActiveInput();
    const classified = classifyScope(scope, anchor);
    if (classified.intent === 'ignore') return;
    const controlText = [control.textContent, control.getAttribute('aria-label'),
      control instanceof HTMLInputElement ? control.value : ''].filter(Boolean).join(' ');
    const submitLike = (control instanceof HTMLButtonElement && control.type === 'submit')
      || control instanceof HTMLInputElement && control.type === 'submit'
      || hits(hintsOf([controlText]), 'nextButton');
    if (!submitLike && classified.intent !== 'identifierFirst') return;
    captureSubmit(scope, anchor);
  }, true);

  document.addEventListener('submit', event => {
    if (!event.isTrusted || !(event.target instanceof HTMLFormElement)) return;
    gestures.markPageGesture();
    captureSubmit(event.target, deepActiveInput());
  }, true);

  document.addEventListener('pointerdown', event => {
    if (event.isTrusted) gestures.markPageGesture();
  }, true);

  function scopeMatches(scope: ParentNode, wanted: 'login' | 'otp' | 'generated', anchor?: HTMLInputElement): boolean {
    const fields = fieldsIn(scope, anchor);
    if (wanted === 'otp') return !!(fields.otp || fields.otpGroup?.length);
    if (wanted === 'generated') return !!(fields.newPasswords.length || fields.password);
    return !!(fields.password || fields.username || fields.newPasswords.length);
  }

  /**
   * Where a fill goes: the field the user chose from (pinned by the menu),
   * else the focused field, else the page's main detected form matching the
   * requested fill kind. A pinned or focused field that the page replaced is
   * followed to its successor.
   */
  function fillScope(wanted: 'login' | 'otp' | 'generated'): { scope: ParentNode; anchor?: HTMLInputElement } {
    const pinned = pinnedField && pinnedField.until > Date.now() ? pinnedField.input : undefined;
    pinnedField = undefined;
    if (pinned) {
      const live = liveInput(pinned);
      if (live && kindOf(live)) {
        const scope = scopeFor(live);
        if (scopeMatches(scope, wanted, live)) return { scope, anchor: live };
      }
    }
    let snapshot = scanner.snapshot;
    const connected = (scope: ParentNode) => !(scope instanceof Node) || scope.isConnected;
    if (!snapshot || !snapshot.scopes.every(scope => connected(scope.scope))) snapshot = scanner.scanNow();

    const active = deepActiveInput();
    if (active) {
      const live = liveInput(active);
      if (live && kindOf(live)) {
        const scope = scopeFor(live);
        const activeIntent = classifyScope(scope, live).intent;
        const hasPasswordScope = wanted === 'login'
          && snapshot.scopes.some(s => s.intent === 'login' && s.kinds.includes('password') && connected(s.scope));
        if (scopeMatches(scope, wanted, live) && !(activeIntent === 'identifierFirst' && hasPasswordScope)) {
          return { scope, anchor: live };
        }
      }
    }

    const pickScope = (list: ScanSnapshot['scopes']) => {
      const liveScopes = list.filter(scope => scope.intent !== 'ignore' && connected(scope.scope));
      if (wanted === 'otp') {
        return liveScopes.find(scope => scope.intent === 'otp' || scope.kinds.includes('otp'));
      }
      if (wanted === 'generated') {
        return liveScopes.find(scope => scope.kinds.includes('newPassword'))
          ?? liveScopes.find(scope => scope.kinds.includes('password'));
      }
      return liveScopes.find(scope => scope.intent === 'login' && scope.kinds.includes('password'))
        ?? liveScopes.find(scope => scope.intent === 'identifierFirst')
        ?? liveScopes[0];
    };

    let chosen = pickScope(snapshot.scopes);
    if (!chosen) {
      snapshot = scanner.scanNow();
      chosen = pickScope(snapshot.scopes);
    }
    if (chosen) return { scope: chosen.scope };
    return { scope: document };
  }

  type FillReply = boolean
    | { filled: boolean; submitted?: 'identifier' | 'password' | 'otp'; stop?: string; account?: string; change?: boolean };

  interface FillExecution {
    reply: FillReply;
    afterReply?: () => void;
  }

  function perfMark(name: string): void {
    try { performance.mark(name); } catch {}
  }

  function perfMeasure(name: string, start: string, end: string): void {
    try { performance.measure(name, start, end); } catch {}
  }

  /**
   * "Sign in automatically": after a pick filled this step, press its own
   * Next or Sign in button once, when planSubmit finds that safe. The
   * submit is recorded first, as a person's would be, so the save prompt
   * and the outcome watch see it.
   */
  async function submitAfterFill(scope: ParentNode, anchor: HTMLInputElement | undefined, written: FillTarget[]):
  Promise<FillExecution> {
    const filledInputs = written.map(target => liveInput(target.input)).filter((input): input is HTMLInputElement => !!input);
    const fields = fieldsIn(scope, anchor);
    const plan = planSubmit(scope, fields, filledInputs, { passkeyActive: passkeyPromptActive });
    if (!plan.step || plan.stop) return { reply: { filled: true, stop: plan.stop ?? 'unknown' } };
    const ready = await waitUntilReady(plan);
    if (!ready) return { reply: { filled: true, stop: 'disabled' } };
    captureSubmit(scope, filledInputs[filledInputs.length - 1]);
    return {
      reply: { filled: true, submitted: plan.step },
      // Press on the next macrotask so sendResponse flushes to the background
      // before a full-page POST/GET navigation tears down this content script.
      afterReply: () => {
        setTimeout(() => { executePress(plan); }, 0);
      },
    };
  }

  async function runFill(message: Extract<BackgroundEvent, { type: 'fill' | 'fillGenerated' }>): Promise<FillExecution> {
    perfMark('qafl:fill-start');
    // Popup, menu and keyboard-command fills arrive mediated by the
    // background; that arrival is the external user gesture.
    gestures.markExternalGesture();
    quietMenu(2000);
    closeInlineMenu();
    const wanted: 'login' | 'otp' | 'generated' = message.type === 'fillGenerated'
      ? 'generated'
      : (message.totp && !message.password && !message.username ? 'otp' : 'login');
    const { scope, anchor } = fillScope(wanted);
    const fields = fieldsIn(scope, anchor);
    const written: FillTarget[] = [];
    const filled = message.type === 'fill'
      ? fillFields(fields, {
        username: message.username, password: message.password, otp: message.totp,
      }, gestures, written)
      : fillFields(fields, { generated: message.password }, gestures, written);
    if (!filled) return { reply: false };
    // A page that drew its fields again on the first input: fill the new ones.
    const data = message.type === 'fill'
      ? { username: message.username, password: message.password, otp: message.totp }
      : { generated: message.password };
    refillRedrawn(fields, () => fieldsIn(scope, anchor?.isConnected ? anchor : undefined), data, gestures, written);
    perfMark('qafl:fill-done');
    perfMeasure('qafl:fill-duration', 'qafl:fill-start', 'qafl:fill-done');
    // Frameworks may put the old value back on their next render; check,
    // and write once more with the editing strategy when they did.
    const stuck = await verifyFill(written);
    quietMenu(1000);
    if (stuck && message.type === 'fillGenerated') {
      // The account the new password is for, so it can be kept right away.
      const usernameField = fields.username ? (liveInput(fields.username) ?? fields.username) : undefined;
      const account = (usernameField?.value ?? '').trim().slice(0, 256);
      // A form with the current password too changes an existing login.
      const change = !!fields.password && fields.newPasswords.length > 0;
      return { reply: { filled: true, ...(account ? { account } : {}), ...(change ? { change } : {}) } };
    }
    if (!stuck || message.type !== 'fill' || message.submit !== true) return { reply: stuck };
    return submitAfterFill(scope, anchor, written);
  }

  chrome.runtime.onMessage.addListener((message: BackgroundEvent, sender, sendResponse) => {
    if (sender.id !== chrome.runtime.id || sender.tab || !message) return;
    if (message.type === 'sessionChanged') {
      matchesCache.clear();
      matchesInFlight.clear();
      refreshSettings();
      const unlocked = message.session.connection.kind === 'unlocked';
      setFieldIconsLocked(!unlocked);
      if (unlocked && scanner.snapshot && scanner.snapshot.intent !== 'ignore') {
        void matchesFor(location.href);
      }
      return;
    }
    if (message.type === 'saveDraft') {
      const draft: SaveDraft = message.draft;
      if (!settings || (settings.offerToSave && !siteListed(settings.neverSaveSites))) showSavePrompt(draft);
      return;
    }
    if (message.type === 'withdrawDraft') {
      closeSavePrompt({ notify: false });
      return;
    }
    if (message.type === 'fill' || message.type === 'fillGenerated') {
      runFill(message).then(
        ({ reply, afterReply }) => {
          sendResponse(reply);
          afterReply?.();
        },
        () => sendResponse(false),
      );
      return true;
    }
    if (message.type === 'describe') {
      try {
        sendResponse(describePage(document));
      } catch {
        sendResponse('');
      }
    }
  });

  document.addEventListener('visibilitychange', () => {
    if (document.visibilityState === 'hidden') closeInlineMenu();
    else {
      refreshSettings();
      scanner.scanNow();
    }
  });

  window.addEventListener('pageshow', () => {
    passkeyPromptActive = false;
    refreshSettings();
    scanner.start();
    scanner.scanNow();
  });

  window.addEventListener('pagehide', () => {
    passkeyPromptActive = false;
    scanner.stop();
    outcomeWatch?.cancel();
    outcomeWatch = undefined;
    closeInlineMenu();
    closeSavePrompt({ notify: false });
    for (const attached of icons.values()) attached.detach();
    icons.clear();
    gestures.clear();
  });

  refreshSettings();
  scanner.start();
}
