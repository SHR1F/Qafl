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

function setInputValue(input: HTMLInputElement, value: string): boolean {
  const view = input.ownerDocument.defaultView;
  const setter = view && Object.getOwnPropertyDescriptor(view.HTMLInputElement.prototype, 'value')?.set;
  if (!setter || !view) return false;
  const limited = input.maxLength > 0 && value.length > input.maxLength
    ? value.slice(0, input.maxLength) : value;
  setter.call(input, limited);
  input.dispatchEvent(new view.Event('input', { bubbles: true, composed: true }));
  input.dispatchEvent(new view.Event('change', { bubbles: true, composed: true }));
  return true;
}

/** Fill one already-usable field with the native setter (React/Vue/Angular-safe). */
export function fillValue(input: HTMLInputElement, value: string): boolean {
  if (!usable(input) || !safeFormDestination(input)) return false;
  return setInputValue(input, value);
}

/** One character per box; refuses the whole group if any box is unusable. */
export function fillOtpGroup(inputs: HTMLInputElement[], code: string): boolean {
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
  }
  return filled;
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
): boolean {
  if (gestures && !gestures.hasRecentGesture()) return false;
  let filled = false;
  let focusTarget: HTMLInputElement | undefined;

  if (data.username !== undefined && fields.username && fillValue(fields.username, data.username)) {
    filled = true;
    focusTarget = fields.username;
  }

  const newPasswordValue = data.generated ?? data.password;
  if (fields.newPasswords.length && newPasswordValue) {
    for (const target of fields.newPasswords) {
      if (fillValue(target, newPasswordValue)) {
        filled = true;
        focusTarget = target;
      }
    }
  } else if (data.password && fields.password && fillValue(fields.password, data.password)) {
    filled = true;
    focusTarget = fields.password;
  }
  // A generated password for a plain password field (generator "Fill").
  if (data.generated && !fields.newPasswords.length && fields.password
    && fillValue(fields.password, data.generated)) {
    filled = true;
    focusTarget = fields.password;
  }

  if (data.otp) {
    if (fields.otpGroup && fields.otpGroup.length === data.otp.length) {
      if (fillOtpGroup(fields.otpGroup, data.otp)) {
        filled = true;
        focusTarget = fields.otpGroup[0];
      }
    } else if (fields.otp && fillValue(fields.otp, data.otp)) {
      filled = true;
      focusTarget = fields.otp;
    }
  }

  if (filled && focusTarget) {
    try {
      focusTarget.focus({ preventScroll: true });
    } catch {
      try {
        focusTarget.focus();
      } catch {
        // Filling already succeeded; focus is best-effort.
      }
    }
  }
  return filled;
}
