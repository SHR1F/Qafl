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
import type { FormFields } from './form';

/**
 * The account a sign-in step shows: on the password step of a two-step
 * sign-in, Google, Microsoft, Apple, Amazon and many banks print the email
 * or phone number chosen on the first step (or keep it in a read-only or
 * hidden field). The extension trusts that over anything it remembers.
 *
 * Only an exact email address or phone number counts, and only near the
 * password field. A masked one ("s•••@mail.example") is ignored.
 */

// Letters, digits and the usual address marks only: a "←" or "›" printed
// next to the address (a back button) is not part of it.
const EMAIL = /^[\p{L}\p{N}._%+'!#$&=?^`{|}~-]{1,64}@[\p{L}\p{N}.-]{1,253}\.[\p{L}\p{N}-]{2,63}$/u;
const PHONE = /^\+?[\d\s().-]{7,22}$/;
const ACCOUNT_NAMES = /(^|[^a-z])(user(name)?|e-?mail|identifier|login(id|name)?|account|acct|phone|msisdn|loginfmt|ap_email)([^a-z]|$)/i;
const SHOWN_HINTS = /(identifier|display-?name|displayname|profile-?id|account-?(name|email|id)|user-?(email|name|id)|selected-?account|email-?(display|label|text)|signed-?in-?as|login-?id|identity)/i;
const NOT_ACCOUNT = /(help|support|contact|privacy|feedback|abuse|noreply|no-reply)/i;
const MAX_LEVELS = 4;

/** The text if it is a whole email address or phone number, else ''. */
export function accountText(raw: string | null | undefined): string {
  const text = (raw ?? '').replace(/[​-‏‪-‮⁦-⁩﻿]/g, '').trim();
  if (!text || text.length > 254 || /[*•●…]/.test(text)) return '';
  if (EMAIL.test(text)) return NOT_ACCOUNT.test(text.split('@')[0]) ? '' : text;
  if (PHONE.test(text)) {
    const digits = text.replace(/\D/g, '');
    return digits.length >= 7 && digits.length <= 15 ? text : '';
  }
  return '';
}

/** A field holding the account name: hidden, read-only or disabled. */
function accountField(input: HTMLInputElement): string {
  const fixed = input.type === 'hidden' || input.readOnly || input.disabled;
  if (!fixed) return '';
  const names = [input.name, input.id, input.getAttribute('autocomplete') ?? '', input.type].join(' ');
  if (!ACCOUNT_NAMES.test(names) && input.type !== 'email') return '';
  const value = input.value.trim();
  if (accountText(value)) return accountText(value);
  // A plain user name in a read-only "username" field.
  return input.type !== 'hidden' && /^[\w.+-]{2,64}$/.test(value) && /user|login|account/i.test(names) ? value : '';
}

function elementHints(element: Element): string {
  return [element.id, element.getAttribute('class') ?? '', element.getAttribute('data-testid') ?? '',
    element.getAttribute('data-test-id') ?? '', element.getAttribute('aria-label') ?? '']
    .join(' ');
}

function hiddenElement(element: Element): boolean {
  const view = element.ownerDocument.defaultView;
  if (!view || !(element instanceof view.HTMLElement)) return false;
  if (element.hidden || element.closest('[hidden], [aria-hidden="true"]')) return true;
  const style = view.getComputedStyle(element);
  return style.display === 'none' || style.visibility === 'hidden';
}

/** A short element whose whole text is the account (no mail link, no help text). */
function shownText(element: Element): string {
  if (element.closest('a[href^="mailto:" i], script, style, template, noscript')) return '';
  if (element.children.length > 3) return '';
  const text = accountText(element.textContent);
  return text && !hiddenElement(element) ? text : '';
}

function searchRoots(scope: ParentNode): ParentNode[] {
  const roots: ParentNode[] = [scope];
  let node: Node | null = scope instanceof Element ? scope : null;
  for (let level = 0; node && level < MAX_LEVELS; level++) {
    const parent: Node | null = node.parentNode instanceof ShadowRoot ? node.parentNode.host : node.parentNode;
    if (!parent || !(parent instanceof Element) || parent === parent.ownerDocument.body
      || parent === parent.ownerDocument.documentElement) break;
    roots.push(parent);
    node = parent;
  }
  if (!(scope instanceof Element)) return roots;
  const body = scope.ownerDocument.body;
  if (body) roots.push(body);
  return roots;
}

/**
 * The account shown on this sign-in step, or ''. Looked for only on a
 * step without an editable account field (the password step of a two-step
 * sign-in), first in fields that hold it, then in elements that label it,
 * then in any short element near the form whose whole text is an address.
 */
export function shownAccount(scope: ParentNode, fields: FormFields): string {
  if (!fields.password && !fields.otp && !fields.otpGroup) return '';
  if (fields.username && !fields.username.readOnly && !fields.username.disabled) return '';
  const roots = searchRoots(scope);
  for (const root of roots.slice(0, -1)) {
    for (const input of collectInputs(root)) {
      const value = accountField(input);
      if (value) return value;
    }
  }
  for (const root of roots) {
    for (const element of collectMatching(root, '[data-email], [data-identifier], [data-username], [data-account]')) {
      for (const attribute of ['data-email', 'data-identifier', 'data-username', 'data-account']) {
        const value = accountText(element.getAttribute(attribute));
        if (value) return value;
      }
    }
    for (const element of collectMatching(root, '[id], [class], [data-testid], [data-test-id], [aria-label]')) {
      if (!SHOWN_HINTS.test(elementHints(element))) continue;
      const value = shownText(element);
      if (value) return value;
    }
  }
  // Last resort, near the form only: a short element that is just an address.
  for (const root of roots.slice(0, -1)) {
    for (const element of collectMatching(root, 'div, span, p, strong, b, small, li, label, h1, h2, h3, button')) {
      if (element.children.length > 1) continue;
      const value = shownText(element);
      if (value) return value;
    }
  }
  return '';
}
