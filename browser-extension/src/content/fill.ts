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

import { collectInputs } from './detect/collect';
import { safeFormDestination, usable, usableOtpBox } from './detect/form';
import type { FormFields } from './detect/form';

/**
 * Recent-gesture gate: nothing is ever filled without a user gesture within
 * the last 5 seconds. Page clicks/keys, and gestures that arrive mediated
 * by the popup, the inline menu or a keyboard command (their fill events
 * are delivered by the background), all count.
 */
export class GestureTracker {
  private lastGestureAt = 0;

  constructor(private readonly windowMs = 5000) {}

  markPageGesture(now = Date.now()): void {
    this.lastGestureAt = now;
  }

  /** A fill requested through the popup, menu or keyboard command. */
  markExternalGesture(now = Date.now()): void {
    this.lastGestureAt = now;
  }

  hasRecentGesture(now = Date.now()): boolean {
    return this.lastGestureAt > 0 && now - this.lastGestureAt <= this.windowMs;
  }

  clear(): void {
    this.lastGestureAt = 0;
  }
}

export interface FillTarget {
  input: HTMLInputElement;
  /** The value written, after any maxlength trim. */
  value: string;
}

function limitTo(input: HTMLInputElement, value: string): string {
  return input.maxLength > 0 && value.length > input.maxLength ? value.slice(0, input.maxLength) : value;
}

function focusQuietly(input: HTMLInputElement): void {
  if (deepActiveElement(input.ownerDocument) === input) return;
  try {
    input.focus({ preventScroll: true });
  } catch {
    // Focus is best effort; the value is still written below.
  }
}

function deepActiveElement(doc: Document): Element | null {
  let active = doc.activeElement;
  while (active?.shadowRoot?.activeElement) active = active.shadowRoot.activeElement;
  return active;
}

function keyEvent(view: Window & typeof globalThis, type: string): KeyboardEvent {
  // No key is named, so page shortcuts and Enter handlers never fire.
  return new view.KeyboardEvent(type, { bubbles: true, cancelable: true, composed: true });
}

/**
 * Write a value the way a person's typing reaches the page: focus, key
 * events, beforeinput, the native value setter (which bypasses framework
 * instance setters such as React's value tracker), then input, keyup and
 * change. Frameworks that listen to any one of these see the new value.
 */
function setInputValue(input: HTMLInputElement, value: string): boolean {
  const view = input.ownerDocument.defaultView;
  const setter = view && Object.getOwnPropertyDescriptor(view.HTMLInputElement.prototype, 'value')?.set;
  if (!setter || !view) return false;
  const limited = limitTo(input, value);
  focusQuietly(input);
  input.dispatchEvent(keyEvent(view, 'keydown'));
  input.dispatchEvent(keyEvent(view, 'keypress'));
  input.dispatchEvent(new view.InputEvent('beforeinput', {
    bubbles: true, cancelable: true, composed: true, inputType: 'insertReplacementText',
  }));
  setter.call(input, limited);
  input.dispatchEvent(new view.InputEvent('input', {
    bubbles: true, composed: true, inputType: 'insertReplacementText',
  }));
  input.dispatchEvent(keyEvent(view, 'keyup'));
  input.dispatchEvent(new view.Event('change', { bubbles: true, composed: true }));
  return true;
}

/**
 * Second strategy for a field a framework reset: replace the whole value
 * through the browser's editing pipeline, which raises real beforeinput and
 * input events. Falls back to the setter path when editing is unavailable.
 */
function rewriteValue(input: HTMLInputElement, value: string): boolean {
  const doc = input.ownerDocument;
  focusQuietly(input);
  try {
    input.select();
    if (typeof doc.execCommand === 'function' && doc.execCommand('insertText', false, value)
      && input.value === value) {
      input.dispatchEvent(new (doc.defaultView ?? window).Event('change', { bubbles: true, composed: true }));
      return true;
    }
  } catch {
    // Some input types refuse select(); use the setter path instead.
  }
  return setInputValue(input, value);
}

/**
 * Find the field that now stands where a remembered one was. Frameworks
 * often replace an input element on re-render (a new key, a blur
 * validation pass); the replacement keeps its id, name and type.
 */
export function liveInput(input: HTMLInputElement, root: ParentNode = input.ownerDocument): HTMLInputElement | undefined {
  if (input.isConnected) return input;
  const all = collectInputs(root).filter(candidate => candidate.type === input.type);
  if (input.id) {
    const byId = all.filter(candidate => candidate.id === input.id);
    if (byId.length === 1) return byId[0];
  }
  const name = input.getAttribute('name');
  if (name) {
    const byName = all.filter(candidate => candidate.getAttribute('name') === name);
    if (byName.length === 1) return byName[0];
  }
  const autocomplete = input.getAttribute('autocomplete');
  if (autocomplete) {
    const byAutocomplete = all.filter(candidate => candidate.getAttribute('autocomplete') === autocomplete);
    if (byAutocomplete.length === 1) return byAutocomplete[0];
  }
  return undefined;
}

function settle(view: Window | null): Promise<void> {
  // A macrotask lets React/Vue/Angular flush their scheduled re-render;
  // the second, short wait covers frameworks that reset on a timer.
  const wait = (ms: number) => new Promise<void>(resolve => (view ?? globalThis).setTimeout(resolve, ms));
  return wait(0).then(() => wait(40));
}

/**
 * After a fill, check that every value stuck. A field whose framework put
 * the old value back (or that was replaced by a re-render) is written once
 * more with the editing strategy. Resolves true when every field holds its
 * value at the end.
 */
export async function verifyFill(targets: FillTarget[]): Promise<boolean> {
  if (!targets.length) return false;
  const view = targets[0].input.ownerDocument.defaultView;
  await settle(view);
  const stale = targets.flatMap<{ target: FillTarget; live?: HTMLInputElement }>(target => {
    const live = liveInput(target.input);
    if (!live) return [{ target, live: undefined }];
    return live.value === target.value ? [] : [{ target, live }];
  });
  if (!stale.length) return true;
  let rewritten = false;
  for (const { target, live } of stale) {
    if (!live || !usableTarget(live)) continue;
    rewritten = rewriteValue(live, target.value) || rewritten;
  }
  if (!rewritten) return false;
  await settle(view);
  return targets.every(target => liveInput(target.input)?.value === target.value);
}

function usableTarget(input: HTMLInputElement): boolean {
  return (usable(input) || usableOtpBox(input)) && safeFormDestination(input);
}

/** Fill one already-usable field with the native setter (React/Vue/Angular-safe). */
export function fillValue(input: HTMLInputElement, value: string, written?: FillTarget[]): boolean {
  if (!usable(input) || !safeFormDestination(input)) return false;
  if (!setInputValue(input, value)) return false;
  written?.push({ input, value: limitTo(input, value) });
  return true;
}

/** One character per box; refuses the whole group if any box is unusable. */
export function fillOtpGroup(inputs: HTMLInputElement[], code: string, written?: FillTarget[]): boolean {
  if (!inputs.length || code.length !== inputs.length) return false;
  // Every box must pass the group-member check before anything is written,
  // so a group with a hidden/disabled box is not filled at all.
  if (inputs.some(input => !usableOtpBox(input))) return false;
  let filled = true;
  for (const [position, input] of inputs.entries()) {
    // Recheck per box: an earlier input/change handler may have hidden this
    // one. Stop rather than fill later boxes with shifted characters.
    if (!usableOtpBox(input) || !setInputValue(input, code[position])) {
      filled = false;
      break;
    }
    written?.push({ input, value: limitTo(input, code[position]) });
  }
  return filled;
}

/**
 * End on the last filled field, as typing would, after letting it commit:
 * fields filled earlier were blurred when focus moved on, but the last one
 * was not, and forms that commit on blur (Angular `updateOn: 'blur'`,
 * react-hook-form's onBlur mode) would hold the old value until the person
 * clicked elsewhere. A real blur and refocus commits it and leaves the
 * caret where the person expects it.
 */
function commitAndFocus(target: HTMLInputElement): void {
  try {
    if (deepActiveElement(target.ownerDocument) === target) target.blur();
    target.focus({ preventScroll: true });
  } catch {
    try {
      target.focus();
    } catch {
      // Filling already succeeded; focus is best-effort.
    }
  }
}

/**
 * After a fill, a page that draws its fields again on the first input (new
 * elements, same names) leaves the later fields filled in elements that are
 * gone. Find the fields again and fill those that do not hold the value yet.
 * Returns whether anything was filled again.
 */
export function refillRedrawn(
  before: FormFields,
  findAgain: () => FormFields,
  data: FillData,
  gestures?: GestureTracker,
  written?: FillTarget[],
): boolean {
  const gone = [before.username, before.password, ...before.newPasswords].some(input => input && !input.isConnected);
  if (!gone || data.otp) return false;
  const after = findAgain();
  const again: FillData = {};
  if (data.username !== undefined && after.username && after.username.value !== data.username) again.username = data.username;
  if (data.password && after.password && after.password.value !== data.password) again.password = data.password;
  if (data.generated && after.newPasswords.some(input => input.value !== data.generated)) again.generated = data.generated;
  if (!Object.keys(again).length) return false;
  const live = written?.filter(target => target.input.isConnected);
  if (written && live) written.splice(0, written.length, ...live);
  return fillFields(after, again, gestures, written);
}

export interface FillData {
  username?: string;
  password?: string;
  otp?: string;
  generated?: string;
}

/**
 * Fill a classified scope from a background fill event. Signup and
 * change-password scopes receive the (generated or saved) password in every
 * new-password field. Returns false without touching the page when there is
 * no recent gesture, or when nothing could be filled.
 */
export function fillFields(
  fields: FormFields,
  data: FillData,
  gestures?: GestureTracker,
  written?: FillTarget[],
): boolean {
  if (gestures && !gestures.hasRecentGesture()) return false;
  let filled = false;
  let focusTarget: HTMLInputElement | undefined;

  if (data.username !== undefined && fields.username && fillValue(fields.username, data.username, written)) {
    filled = true;
    focusTarget = fields.username;
  }

  // A saved login belongs in the current-password field; new-password
  // fields get a generated password, or the saved one only on a sign-up
  // form that has no current-password field.
  const newPasswordValue = data.generated ?? (fields.password ? undefined : data.password);
  if (fields.newPasswords.length && newPasswordValue) {
    for (const target of fields.newPasswords) {
      if (fillValue(target, newPasswordValue, written)) {
        filled = true;
        focusTarget = target;
      }
    }
  } else if (data.password && fields.password && fillValue(fields.password, data.password, written)) {
    filled = true;
    focusTarget = fields.password;
  }
  // A generated password for a plain password field (generator "Fill").
  if (data.generated && !fields.newPasswords.length && fields.password
    && fillValue(fields.password, data.generated, written)) {
    filled = true;
    focusTarget = fields.password;
  }

  if (data.otp) {
    if (fields.otpGroup && fields.otpGroup.length === data.otp.length) {
      if (fillOtpGroup(fields.otpGroup, data.otp, written)) {
        filled = true;
        focusTarget = fields.otpGroup[fields.otpGroup.length - 1];
      }
    } else if (fields.otp && fillValue(fields.otp, data.otp, written)) {
      filled = true;
      focusTarget = fields.otp;
    }
  }

  if (filled && focusTarget) commitAndFocus(focusTarget);
  return filled;
}
