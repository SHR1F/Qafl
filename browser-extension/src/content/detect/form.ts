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
import { scoreField } from './classify';
import type { FieldScore } from './classify';
import { collectInputs, collectMatching, containsDeep } from './collect';
import { hintsOf, hits } from './lexicon';
import { findOtpGroups, isOtpBox } from './otp';

/**
 * A form's controls, read through the prototype: a field named "elements"
 * would otherwise shadow form.elements.
 */
function formControls(form: HTMLFormElement): HTMLFormControlsCollection {
  const getter = Object.getOwnPropertyDescriptor(HTMLFormElement.prototype, 'elements')?.get;
  return (getter ? getter.call(form) : form.elements) as HTMLFormControlsCollection;
}

export interface FormFields {
  username?: HTMLInputElement;
  password?: HTMLInputElement;
  newPasswords: HTMLInputElement[];
  otp?: HTMLInputElement;
  otpGroup?: HTMLInputElement[];
}

export type DetectedIntent = FormIntent | 'ignore';

function parsedOpacity(value: string): number {
  if (!value) return 1;
  const parsed = Number.parseFloat(value);
  return Number.isFinite(parsed) ? parsed : 1;
}

function hidesByClip(style: CSSStyleDeclaration): boolean {
  const clip = style.clip;
  if (clip && /^rect\(\s*0(?:px)?[\s,]+0(?:px)?[\s,]+0(?:px)?[\s,]+0(?:px)?\s*\)$/i.test(clip)) return true;
  const clipPath = style.clipPath;
  if (clipPath && clipPath !== 'none'
    && /(?:inset\(\s*(?:[5-9]\d|100)%|circle\(\s*0(?:px|%)?\b|ellipse\(\s*0(?:px|%)?\b)/i.test(clipPath)) {
    return true;
  }
  return false;
}

function isShownControl(control: HTMLElement): boolean {
  const view = control.ownerDocument.defaultView;
  if (!view) return false;
  if (control.hidden || control.closest('[hidden], [aria-hidden="true"], [inert]')) return false;
  const style = view.getComputedStyle(control);
  if (style.display === 'none' || style.visibility === 'hidden' || parsedOpacity(style.opacity) === 0) return false;
  const rect = control.getBoundingClientRect();
  return rect.width > 0 && rect.height > 0;
}

function passesUsable(input: HTMLInputElement, minWidth: number, minHeight: number): boolean {
  if (!input.isConnected || input.disabled || input.readOnly || input.matches(':disabled')
    || input.closest('[hidden], [inert], [aria-hidden="true"]') || input.type === 'hidden') return false;
  const view = input.ownerDocument.defaultView;
  if (!view) return false;
  const size = input.getBoundingClientRect();
  if (size.width < minWidth || size.height < minHeight) return false;
  const computed = view.getComputedStyle(input);
  if (!computed || computed.visibility !== 'visible' || computed.display === 'none'
    || computed.pointerEvents === 'none' || hidesByClip(computed)) return false;

  let opacity = parsedOpacity(computed.opacity);
  if (opacity < 0.5) return false;
  let fixed = computed.position === 'fixed';
  let absolute = computed.position === 'absolute';

  let current: Element | null = input.parentElement;
  if (!current) {
    const root = input.getRootNode();
    current = root instanceof ShadowRoot ? root.host : null;
  }
  while (current) {
    const style = view.getComputedStyle(current);
    opacity *= parsedOpacity(style.opacity);
    if (opacity < 0.5 || style.display === 'none' || style.visibility === 'hidden'
      || style.visibility === 'collapse' || hidesByClip(style)) return false;
    if (style.position === 'fixed') fixed = true;
    const isRoot = current === input.ownerDocument.documentElement || current === input.ownerDocument.body;
    if (!fixed && !isRoot) {
      const clipsAbsolute = !absolute || style.position !== 'static' || (!!style.transform && style.transform !== 'none');
      if (clipsAbsolute) {
        const ox = style.overflowX || style.overflow;
        const oy = style.overflowY || style.overflow;
        if (ox === 'hidden' || ox === 'clip' || oy === 'hidden' || oy === 'clip') {
          const aRect = current.getBoundingClientRect();
          if ((ox === 'hidden' || ox === 'clip')
            && Math.min(aRect.right, size.right) - Math.max(aRect.left, size.left) < minWidth) {
            return false;
          }
          if ((oy === 'hidden' || oy === 'clip')
            && Math.min(aRect.bottom, size.bottom) - Math.max(aRect.top, size.top) < minHeight) {
            return false;
          }
        }
      }
    }
    if (style.position === 'absolute') absolute = true;
    const parent: Element | null = current.parentElement;
    if (parent) {
      current = parent;
    } else {
      const root = current.getRootNode();
      current = root instanceof ShadowRoot ? root.host : null;
    }
  }

  const scrollX = view.scrollX || 0;
  const scrollY = view.scrollY || 0;
  if (fixed && view.innerWidth > 0 && view.innerHeight > 0) {
    if (size.right <= 0 || size.left >= view.innerWidth || size.bottom <= 0 || size.top >= view.innerHeight) return false;
  } else {
    if (size.bottom + Math.max(0, scrollY) <= 0) return false;
    const docEl = input.ownerDocument.documentElement;
    const docRtl = docEl.dir === 'rtl' || view.getComputedStyle(docEl).direction === 'rtl';
    if (!docRtl && size.right + Math.max(0, scrollX) <= 0) return false;
    if (docRtl && size.right + scrollX < -2000) return false;
    if (view.innerWidth > 0 && size.left + scrollX > Math.max(view.innerWidth, 1200) * 4) return false;
  }

  return input.checkVisibility?.({ checkOpacity: true, checkVisibilityCSS: true }) ?? true;
}

/**
 * A field a person can see and type in. 18 px is the floor because an
 * unstyled input in Chromium is 21 px tall (less at 90 % zoom), and plain
 * sign-in pages (routers, admin tools, older sites) use unstyled inputs;
 * honeypot fields are hidden or collapsed well below that.
 */
export function usable(input: HTMLInputElement): boolean {
  return passesUsable(input, 110, 18);
}

/**
 * Like usable(), but for a member of a detected split one-time-code group:
 * real code boxes are about 40-56 px wide. Use only for group members;
 * every other check (connected, enabled, visible, on screen) is identical.
 */
export function usableOtpBox(input: HTMLInputElement): boolean {
  return passesUsable(input, 20, 20);
}

function structurallyUsable(input: HTMLInputElement, minWidth = 110, minHeight = 18): boolean {
  if (!input.isConnected || input.disabled || input.readOnly || input.type === 'hidden'
    || input.closest('[hidden], [inert], [aria-hidden="true"]')) return false;
  const size = input.getBoundingClientRect();
  return size.width >= minWidth && size.height >= minHeight;
}

function structurallyUsableInput(input: HTMLInputElement): boolean {
  return structurallyUsable(input) || (isOtpBox(input) && structurallyUsable(input, 20, 20));
}

function inOtpGroup(input: HTMLInputElement): boolean {
  // Probe only: full usable()/usableOtpBox() (computed style) is rechecked by
  // fieldsIn and by the fill helpers before anything is written.
  const inputs = collectInputs(input.getRootNode() as ParentNode);
  return findOtpGroups(inputs, structurallyUsableInput).some(group => group.includes(input));
}

export function fieldKind(input: HTMLInputElement): FieldKind | undefined {
  if (!usable(input)) {
    if (usableOtpBox(input) && isOtpBox(input) && inOtpGroup(input)) return 'otp';
    return;
  }
  const scored = scoreField(input);
  if (scored.kind === 'otp') return 'otp';
  if (isOtpBox(input) && inOtpGroup(input)) return 'otp';
  return scored.kind;
}

export function scopeFor(input: HTMLInputElement): ParentNode {
  if (input.form) return input.form;
  let current: Element = input;
  for (;;) {
    const scoped = current.closest('[role="form"], fieldset');
    if (scoped) return scoped;
    const root = current.getRootNode();
    if (root instanceof ShadowRoot) { current = root.host; continue; }
    if (current !== input) {
      const form = current.closest('form');
      if (form) return form;
    }
    return actionContainer(input) ?? root as ParentNode;
  }
}

const ACTION_CONTROLS = 'button, input[type="submit"], input[type="button"], input[type="image"], [role="button"]';
const MAX_CONTAINER_LEVELS = 6;
const MAX_CONTAINER_INPUTS = 6;
const MAX_CONTAINER_ELEMENTS = 400;

/**
 * What a control says: its text, aria-label, title, value, and the text of
 * the elements its aria-labelledby names (Amazon's Continue is an empty
 * submit input labelled by a span next to it).
 */
export function controlLabel(control: HTMLElement): string {
  const labelledBy = (control.getAttribute('aria-labelledby') ?? '').split(/\s+/).filter(Boolean)
    .map(id => (control.getRootNode() as Document | ShadowRoot).getElementById?.(id)?.textContent ?? '');
  return [control.textContent, control.getAttribute('aria-label'), control.getAttribute('title'),
    control instanceof HTMLInputElement ? control.value : '', ...labelledBy]
    .filter(Boolean).join(' ').replace(/\s+/g, ' ').trim();
}

function actionText(control: HTMLElement): string {
  return controlLabel(control);
}

/**
 * A sign-in drawn without a <form>: the smallest ancestor of the field that
 * also holds a control saying what the block does ("Sign in", "Next",
 * "Continue", in any supported language), and only a few inputs. It groups
 * the block's fields like a form would, so a search box elsewhere on the
 * page is not mixed in and a lone identifier step is recognised. A control
 * that names no action (a show-password eye) does not make a container.
 */
function actionContainer(input: HTMLInputElement): Element | undefined {
  let node: Element | null = input.parentElement;
  const body = input.ownerDocument.body;
  for (let level = 0; node && level < MAX_CONTAINER_LEVELS; level++) {
    if (node === body || node === input.ownerDocument.documentElement) return undefined;
    if (node.getElementsByTagName('*').length > MAX_CONTAINER_ELEMENTS) return undefined;
    const controls = collectMatching(node, ACTION_CONTROLS);
    if (controls.some(control => hits(hintsOf([actionText(control)]), 'nextButton'))) {
      const inputs = collectInputs(node).filter(candidate => candidate.type !== 'hidden');
      return inputs.length <= MAX_CONTAINER_INPUTS ? node : undefined;
    }
    const parent: Element | null = node.parentElement;
    if (parent) {
      node = parent;
    } else {
      const root = node.getRootNode();
      node = root instanceof ShadowRoot ? root.host : null;
    }
  }
  return undefined;
}

function autocompleteTokens(input: HTMLInputElement): string[] {
  return (input.getAttribute('autocomplete') ?? '').toLowerCase().split(/\s+/).filter(Boolean);
}

/** Next/continue-style submit controls (lexicon button words, any language). */
export function hasNextButton(scope: ParentNode): boolean {
  for (const control of collectMatching(scope, 'button, input[type="submit"], input[type="button"], [role="button"]')) {
    const text = controlLabel(control);
    if (text && hits(hintsOf([text]), 'nextButton')) return true;
  }
  return false;
}

export function fieldsIn(scope: ParentNode, anchor?: HTMLInputElement): FormFields {
  let inputs: HTMLInputElement[];
  if (scope instanceof HTMLFormElement) {
    inputs = collectInputs(scope);
    const seen = new Set(inputs);
    for (const control of Array.from(formControls(scope))) {
      if (control instanceof HTMLInputElement && !seen.has(control)) {
        seen.add(control);
        inputs.push(control);
      }
    }
  } else {
    inputs = collectInputs(scope).filter(input => {
      const inside = containsDeep(scope, input);
      if (anchor && !inside && scopeFor(input) !== scope) return false;
      if (!input.form) return true;
      // Inputs in a light-DOM form belong to that form's scope; inputs in a
      // form inside an open shadow root are found from the outer scope.
      return inside && input.form.getRootNode() instanceof ShadowRoot;
    });
  }
  const index = (input: HTMLInputElement) => inputs.indexOf(input);
  const usableByInput = new Map<HTMLInputElement, boolean>();
  const otpBoxUsableByInput = new Map<HTMLInputElement, boolean>();
  const scoredByInput = new Map<HTMLInputElement, FieldScore>();
  for (const input of inputs) {
    const ok = usable(input);
    usableByInput.set(input, ok);
    // usableOtpBox is consulted only for candidate code boxes here; a box
    // joins a group only when this full check (visibility included) passes.
    if (isOtpBox(input)) otpBoxUsableByInput.set(input, usableOtpBox(input));
    if (ok) scoredByInput.set(input, scoreField(input));
  }
  const groups = findOtpGroups(inputs, input =>
    (usableByInput.get(input) ?? false) || (otpBoxUsableByInput.get(input) ?? false));
  const otpGroup = groups[0];
  const grouped = new Set(otpGroup ?? []);
  const kindOf = (input: HTMLInputElement): FieldKind | undefined =>
    grouped.has(input) ? 'otp' : scoredByInput.get(input)?.kind;

  const fields: FormFields = { newPasswords: [] };
  const usernames: HTMLInputElement[] = [];
  const candidates: HTMLInputElement[] = [];
  const newExplicit: HTMLInputElement[] = [];
  const otps: HTMLInputElement[] = [];
  for (const input of inputs) {
    switch (kindOf(input)) {
      case 'username': usernames.push(input); break;
      case 'password': candidates.push(input); break;
      case 'newPassword': newExplicit.push(input); break;
      case 'otp': if (!grouped.has(input)) otps.push(input); break;
    }
  }

  const newPasswords: HTMLInputElement[] = [...newExplicit];
  let password: HTMLInputElement | undefined;
  const currents = candidates.filter(input => autocompleteTokens(input).includes('current-password'));
  if (currents.length) {
    password = currents[0];
    for (const candidate of candidates) if (candidate !== password) newPasswords.push(candidate);
  } else if (newExplicit.length) {
    for (const candidate of candidates) {
      const afterNew = newExplicit.some(input => index(input) < index(candidate));
      const ac = (candidate.getAttribute('autocomplete') ?? '').trim().toLowerCase();
      if (afterNew && (ac === '' || ac === 'off')) newPasswords.push(candidate);
      else if (!password && usernames.length === 0) password = candidate;
      else if (!password) newPasswords.push(candidate);
      else newPasswords.push(candidate);
    }
  } else if (candidates.length === 1) {
    password = candidates[0];
  } else if (candidates.length === 2) {
    newPasswords.push(...candidates);
  } else if (candidates.length > 2) {
    password = candidates[0];
    newPasswords.push(...candidates.slice(1));
  }
  fields.password = password;
  fields.newPasswords = [...new Set(newPasswords)].sort((a, b) => index(a) - index(b));
  if (otpGroup) fields.otpGroup = otpGroup;

  const otpCandidates = [...(otpGroup ? [otpGroup[0]] : []), ...otps]
    .sort((a, b) => index(a) - index(b));
  fields.otp = anchor && (otps.includes(anchor) || grouped.has(anchor)) ? anchor : otpCandidates[0];

  const pw = fields.password ?? fields.newPasswords[0];
  fields.username = anchor && usernames.includes(anchor) ? anchor
    : usernames.filter(input => !pw || index(input) < index(pw)).at(-1) ?? usernames[0];

  const plainText = (input: HTMLInputElement) => usableByInput.get(input)
    && ['text', ''].includes(input.type) && !kindOf(input) && !scoredByInput.get(input)?.blocked
    && (!input.autocomplete || input.autocomplete === 'off');
  // The account field of a login sometimes carries no semantic name at
  // all, or is a phone number (phone-number logins). Infer it only inside
  // an actual sign-in block (a form, a fieldset or a form-less block with
  // its own Sign in button), from the field right before the password.
  const accountLike = (input: HTMLInputElement) => usableByInput.get(input)
    && ['text', '', 'tel', 'email'].includes(input.type) && !kindOf(input) && !scoredByInput.get(input)?.blocked
    && !['one-time-code', 'new-password', 'current-password'].includes(input.autocomplete)
    && !input.autocomplete.startsWith('cc-');
  if (!fields.username && pw && scope instanceof Element && fields.password) {
    fields.username = inputs.slice(0, index(pw)).filter(accountLike).at(-1);
  }
  // First step of a multi-step login: a lone field plus a Next/Continue button.
  if (!fields.username && !pw && !fields.otp && scope instanceof Element && hasNextButton(scope)) {
    const lone = inputs.filter(input => plainText(input)
      || usableByInput.get(input) && input.type === 'email' && !kindOf(input)
        && !scoredByInput.get(input)?.blocked);
    if (lone.length === 1) fields.username = lone[0];
  }
  return fields;
}

export function formKind(input: HTMLInputElement): FieldKind | undefined {
  const group = fieldsIn(scopeFor(input), input);
  // A small code box counts only as a member of a detected group (fieldsIn
  // has already applied usableOtpBox to every member).
  if (group.otpGroup?.includes(input)) return 'otp';
  if (!usable(input)) return;
  if (group.newPasswords.includes(input)) return 'newPassword';
  if (group.password === input) return 'password';
  if (group.username === input) return 'username';
  if (group.otp === input) return 'otp';
}

/**
 * Form intent from its classified fields. Search, newsletter and payment
 * forms classify no fields at all and therefore land on 'ignore'; card
 * fields are blocked in the classifier and can never become a password.
 */
export function detectIntent(fields: FormFields, scope: ParentNode): DetectedIntent {
  const hasPassword = !!fields.password;
  const newCount = fields.newPasswords.length;
  if (hasPassword && newCount > 0) return 'changePassword';
  if (newCount >= 2) return 'signup';
  if (newCount === 1 && !hasPassword) return 'signup';
  if (hasPassword) return 'login';
  if (fields.otp || fields.otpGroup) return 'otp';
  if (fields.username && scope instanceof Element) {
    if (hasNextButton(scope)) return 'identifierFirst';
    // A buttonless <form> with an explicit username field submits on Enter.
    if (scope instanceof HTMLFormElement && autocompleteTokens(fields.username).includes('username')
      && collectMatching(scope, ACTION_CONTROLS).every(control => !isShownControl(control))) {
      return 'identifierFirst';
    }
  }
  return 'ignore';
}

export interface ClassifiedScope {
  scope: ParentNode;
  fields: FormFields;
  intent: DetectedIntent;
  /** Contract kinds of the scope's fields, in document order. */
  kinds: FieldKind[];
}

export function classifyScope(scope: ParentNode, anchor?: HTMLInputElement): ClassifiedScope {
  const fields = fieldsIn(scope, anchor);
  const intent = detectIntent(fields, scope);
  const kinds: FieldKind[] = [];
  if (fields.username) kinds.push('username');
  if (fields.password) kinds.push('password');
  for (const input of fields.newPasswords) kinds.push('newPassword');
  if (fields.otpGroup) for (const input of fields.otpGroup) kinds.push('otp');
  else if (fields.otp) kinds.push('otp');
  return { scope, fields, intent, kinds };
}

/**
 * Where a form would send what is filled into it. Script-handled actions
 * (javascript:, an empty action or a fragment) never leave the page. A
 * network action must stay on the page's own site: the same host, or a
 * parent or child of it (www.example.com posting to example.com, or the
 * reverse), and never downgrade from https to http.
 */
function sameSiteDestination(action: string, doc: Document): boolean {
  const raw = action.trim();
  if (!raw || raw.startsWith('#') || /^javascript:/i.test(raw)) return true;
  const here = doc.location;
  let target: URL;
  try {
    target = new URL(raw, doc.baseURI);
  } catch {
    return false;
  }
  if (target.protocol === 'javascript:') return true;
  if (target.origin === here.origin) return true;
  if (target.protocol !== 'https:' && !(target.protocol === 'http:' && here.protocol === 'http:')) return false;
  const pageHost = here.hostname.toLowerCase();
  const actionHost = target.hostname.toLowerCase();
  if (!pageHost.includes('.') || !actionHost.includes('.')) return pageHost === actionHost;
  return actionHost === pageHost || actionHost.endsWith('.' + pageHost) || pageHost.endsWith('.' + actionHost);
}

export function safeFormDestination(input: HTMLInputElement): boolean {
  const form = input.form;
  if (!form) return true;
  try {
    const doc = input.ownerDocument;
    return sameSiteDestination(form.getAttribute('action') ?? '', doc)
      && [...formControls(form)].every(control => !control.hasAttribute('formaction')
        || sameSiteDestination(control.getAttribute('formaction') ?? '', doc));
  } catch {
    return false;
  }
}
