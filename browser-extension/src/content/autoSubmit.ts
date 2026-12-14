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

import { collectInputs, collectMatching } from './detect/collect';
import { detectIntent, safeFormDestination } from './detect/form';
import type { FormFields } from './detect/form';
import { hintsOf, hits } from './detect/lexicon';

/**
 * "Sign in automatically": after the person picks a login, the content
 * script fills it and presses the form's own Next or Sign in button once.
 * This module only decides whether that press is safe and which button it
 * is. It never presses on a page load, never twice, and refuses whenever
 * anything is unusual: a sign-up, change-password or payment form, a
 * CAPTCHA, a form that posts to another site, a page that is not https.
 */

export type SubmitStop =
  | 'insecure' | 'not-sign-in' | 'payment' | 'captcha' | 'other-site' | 'no-button';

export interface SubmitPlan {
  /** The step being submitted. */
  step?: 'identifier' | 'password' | 'otp';
  button?: HTMLElement;
  /** Set when the form has no visible button: submit it the way Enter would. */
  form?: HTMLFormElement;
  stop?: SubmitStop;
}

const CONTROLS = 'button, input[type="submit"], input[type="image"], [role="button"]';

/** Buttons that do something other than continue this sign-in. */
const NOT_SUBMIT = new RegExp([
  'sign ?up', 'register', 'create', 'join', 'forgot', 'reset', 'recover', 'passkey', 'security key',
  'another way', 'other way', 'try another', 'other options', 'back', 'cancel', 'show', 'hide', 'reveal',
  'google', 'apple', 'facebook', 'microsoft', 'github', 'twitter', 'linkedin', 'single sign', '\\bsso\\b',
  'qr', 'remember', 'help', 'privacy', 'terms',
  'إنشاء', 'نسيت', 'استعادة', 'إلغاء', 'رجوع', 'عودة', 'عرض', 'إظهار', 'إخفاء', 'مفتاح المرور', 'جوجل', 'آبل',
].join('|'), 'i');

const CAPTCHA_SELECTOR = [
  'iframe[src*="recaptcha" i]', 'iframe[src*="hcaptcha" i]', 'iframe[src*="challenges.cloudflare.com" i]',
  'iframe[src*="turnstile" i]', 'iframe[src*="arkoselabs" i]', 'iframe[src*="funcaptcha" i]',
  'iframe[src*="geetest" i]', 'iframe[title*="captcha" i]', '.g-recaptcha', '.h-captcha', '.cf-turnstile',
  '[data-sitekey]', 'input[name*="captcha" i]', 'input[id*="captcha" i]', 'img[src*="captcha" i]',
  'img[alt*="captcha" i]',
].join(', ');

function secureContext(doc: Document): boolean {
  const location = doc.location;
  if (location.protocol === 'https:') return true;
  return location.protocol === 'http:' && ['localhost', '127.0.0.1'].includes(location.hostname);
}

function shown(element: Element): boolean {
  const view = element.ownerDocument.defaultView;
  if (!view || !(element instanceof view.HTMLElement)) return false;
  if (element.hidden || element.closest('[hidden], [aria-hidden="true"], [inert]')) return false;
  const style = view.getComputedStyle(element);
  if (style.display === 'none' || style.visibility === 'hidden' || (style.opacity !== '' && Number(style.opacity) === 0)) return false;
  const rect = element.getBoundingClientRect();
  return rect.width > 0 && rect.height > 0;
}

function controlText(control: HTMLElement): string {
  return [control.textContent, control.getAttribute('aria-label'), control.getAttribute('title'),
    control instanceof HTMLInputElement ? control.value : '', control.getAttribute('data-testid') ?? '',
    control.id].filter(Boolean).join(' ').replace(/\s+/g, ' ').trim();
}

function disabled(control: HTMLElement): boolean {
  return (control as HTMLButtonElement).disabled === true || control.getAttribute('aria-disabled') === 'true';
}

/** A CAPTCHA or "are you human" check anywhere on the page. */
export function hasCaptcha(doc: Document): boolean {
  for (const element of collectMatching(doc, CAPTCHA_SELECTOR)) {
    if (element.matches('input[type="hidden"]') || shown(element)) return true;
  }
  return false;
}

/** Card, expiry or security-code fields in the form. */
function hasPaymentFields(scope: ParentNode): boolean {
  return collectInputs(scope).some(input => {
    const autocomplete = (input.getAttribute('autocomplete') ?? '').toLowerCase();
    const names = [input.name, input.id].join(' ').toLowerCase();
    return autocomplete.includes('cc-') || /card.?number|cardnum|\bcvv\b|\bcvc\b|\bcsc\b|expir|iban/.test(names);
  });
}

function position(a: Node, b: Node): number {
  if (a === b) return 0;
  return a.compareDocumentPosition(b) & Node.DOCUMENT_POSITION_FOLLOWING ? -1 : 1;
}

/**
 * The button that moves this sign-in on: the form's own submit button, or
 * a control that says Next, Continue, Sign in (in any supported language),
 * placed after the last field. Social sign-in, "Forgot password", passkey
 * and "Show password" buttons never qualify.
 */
export function submitButton(scope: ParentNode, lastField: HTMLInputElement): HTMLElement | undefined {
  let best: { control: HTMLElement; score: number } | undefined;
  for (const control of collectMatching(scope, CONTROLS)) {
    if (!shown(control)) continue;
    const text = controlText(control);
    if (NOT_SUBMIT.test(text)) continue;
    if (control instanceof HTMLButtonElement && control.type !== 'submit' && control.form && !text) continue;
    let score = 0;
    const isSubmit = (control instanceof HTMLButtonElement && control.type === 'submit' && !!control.form)
      || (control instanceof HTMLInputElement && (control.type === 'submit' || control.type === 'image'));
    if (isSubmit) score += 3;
    if (text && hits(hintsOf([text]), 'nextButton')) score += 3;
    if (position(lastField, control) < 0) score += 1;
    if (score >= 3 && (!best || score > best.score)) best = { control, score };
  }
  return best?.control;
}

/**
 * Whether and how to submit the form just filled. `filled` are the fields
 * written by this fill, in order.
 */
export function planSubmit(scope: ParentNode, fields: FormFields, filled: HTMLInputElement[]): SubmitPlan {
  const doc = filled[0]?.ownerDocument;
  if (!doc || !filled.length) return { stop: 'no-button' };
  if (!secureContext(doc)) return { stop: 'insecure' };
  const intent = detectIntent(fields, scope);
  const step = intent === 'identifierFirst' ? 'identifier' : intent === 'login' ? 'password' : intent === 'otp' ? 'otp' : undefined;
  if (!step) return { stop: 'not-sign-in' };
  if (hasPaymentFields(scope)) return { stop: 'payment', step };
  if (hasCaptcha(doc)) return { stop: 'captcha', step };
  if (!filled.every(input => safeFormDestination(input))) return { stop: 'other-site', step };
  const last = filled[filled.length - 1];
  const button = submitButton(scope, last);
  // A disabled button is fine here: pressOnce waits briefly for the page to enable it.
  if (button) return { step, button };
  const form = last.form;
  // A form with no visible button submits on Enter; do the same.
  if (form && collectMatching(form, CONTROLS).every(control => !shown(control))) return { step, form };
  return { stop: 'no-button', step };
}

/**
 * Press once. A button that the page enables only after its own validation
 * gets up to a second to become enabled; it is never pressed twice.
 */
export async function pressOnce(plan: SubmitPlan, waitMs = 1000): Promise<boolean> {
  const view = (plan.button ?? plan.form)?.ownerDocument.defaultView;
  if (!view) return false;
  if (plan.button) {
    const started = Date.now();
    while (disabled(plan.button) && Date.now() - started < waitMs) {
      await new Promise(resolve => view.setTimeout(resolve, 50));
    }
    if (disabled(plan.button) || !plan.button.isConnected) return false;
    plan.button.click();
    return true;
  }
  if (plan.form?.isConnected) {
    if (typeof plan.form.requestSubmit === 'function') plan.form.requestSubmit();
    else plan.form.submit();
    return true;
  }
  return false;
}
