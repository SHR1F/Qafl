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

import type { FieldKind } from '../../shared/contract';
import { hintsOf, hits } from './lexicon';
import type { TextHints } from './lexicon';

export type { FieldKind };

export interface Classification {
  kind: FieldKind;
  score: number;
}

export interface FieldScore {
  kind?: FieldKind;
  score: number;
  blocked: boolean;
}

export const CLASSIFY_THRESHOLD = 25;

export function camelSplit(value: string): string {
  return value.replace(/([a-z0-9])([A-Z])/g, '$1 $2').replace(/([A-Z]+)([A-Z][a-z])/g, '$1 $2');
}

function strongHintParts(input: HTMLInputElement): string[] {
  const parts = [camelSplit(input.name), camelSplit(input.id), camelSplit(input.className ?? ''),
    input.getAttribute('aria-label') ?? '', input.placeholder ?? '', input.title ?? ''];
  for (const label of input.labels ?? []) parts.push(label.textContent ?? '');
  const labelledBy = input.getAttribute('aria-labelledby');
  if (labelledBy) {
    const root = input.getRootNode() as Document | ShadowRoot;
    for (const id of labelledBy.split(/\s+/).filter(Boolean)) {
      parts.push(root.getElementById?.(id)?.textContent ?? '');
    }
  }
  return parts;
}

/** Nearby text: the row/fieldset text, else own-text up to two DOM levels up. */
function rowHintParts(input: HTMLInputElement): string[] {
  const row = input.closest('tr, li, fieldset');
  if (row) {
    const text = (row.textContent ?? '').replace(/\s+/g, ' ').trim().slice(0, 200);
    return text ? [text] : [];
  }
  const parts: string[] = [];
  let current: Element | null = input.parentElement;
  for (let level = 0; level < 2 && current && !(current instanceof HTMLFormElement)
    && current !== input.ownerDocument.body && current !== input.ownerDocument.documentElement; level++) {
    for (const child of Array.from(current.childNodes)) {
      if (child.nodeType === 3) parts.push(child.textContent ?? '');
    }
    current = current.parentElement;
  }
  const text = parts.join(' ').replace(/\s+/g, ' ').trim().slice(0, 200);
  return text ? [text] : [];
}

/** Weak form-level signal from the form's action, id, class and title. */
function formHintParts(input: HTMLInputElement): string[] {
  const form = input.form ?? input.closest('form');
  if (!form) return [];
  // Attributes, not properties: a field named "id" or "action" shadows
  // form.id and form.action (a real pattern, for example name="id").
  return [camelSplit(form.getAttribute('id') ?? ''), camelSplit(form.getAttribute('class') ?? ''),
    form.getAttribute('action') ?? '',
    form.getAttribute('title') ?? '', form.getAttribute('aria-label') ?? ''];
}

export function numericish(input: HTMLInputElement): boolean {
  const mode = (input.getAttribute('inputmode') ?? input.inputMode ?? '').toLowerCase();
  return mode === 'numeric' || mode === 'decimal' || input.type === 'tel' || input.type === 'number'
    || /\d|0-9/.test(input.pattern ?? '');
}

export function scoreField(input: HTMLInputElement): FieldScore {
  const type = input.type;
  const autocomplete = (input.getAttribute('autocomplete') ?? '').toLowerCase().split(/\s+/).filter(Boolean);
  const hasAc = (token: string) => autocomplete.includes(token);
  const acCc = autocomplete.some(token => token.startsWith('cc-'));
  const acUsername = hasAc('username');
  const acEmail = hasAc('email');
  const acCurrent = hasAc('current-password');
  const acNew = hasAc('new-password');
  const acOtp = hasAc('one-time-code');

  const strong: TextHints = hintsOf(strongHintParts(input));
  const row: TextHints = hintsOf(rowHintParts(input));
  const form: TextHints = hintsOf(formHintParts(input));

  const userStrong = hits(strong, 'username');
  const passStrong = hits(strong, 'password');
  const otpStrong = hits(strong, 'otp');
  const genericStrong = hits(strong, 'code');
  const pinStrong = strong.tokens.has('pin');
  const newHitStrong = hits(strong, 'newMarker');
  const confirmHitStrong = hits(strong, 'confirmMarker');
  const isNewStrong = passStrong ? (newHitStrong || confirmHitStrong)
    : type === 'password' && (newHitStrong || confirmHitStrong);

  const userRow = hits(row, 'username');
  const passRow = hits(row, 'password');
  const otpRow = hits(row, 'otp');
  const genericRow = hits(row, 'code');
  const newHitRow = hits(row, 'newMarker');
  const confirmHitRow = hits(row, 'confirmMarker');
  const newRowHint = passRow || passStrong ? (newHitRow || confirmHitRow)
    : type === 'password' && (newHitRow || confirmHitRow);
  const newRow = !isNewStrong && newRowHint;

  const searchHit = type === 'search' || hits(strong, 'search');
  const newsletterHit = hits(strong, 'newsletter');
  const couponHit = hits(strong, 'coupon');
  const paymentHit = acCc || hits(strong, 'payment');
  const addressStrongHit = hits(strong, 'addressStrong');
  const addressWeakHit = hits(strong, 'addressWeak');
  const captchaHit = hits(strong, 'captcha');
  const phoneHit = hits(strong, 'phone');
  const rowNegative = (hits(row, 'search') || hits(row, 'newsletter')) && !userStrong;
  const formSearchHit = hits(form, 'search') || hits(form, 'newsletter');
  const formPaymentHit = hits(form, 'payment');
  const formLoginHit = hits(form, 'username') || hits(form, 'password');

  let username = 0;
  let password = 0;
  let newPassword = 0;
  let otp = 0;

  if (type === 'email') username += 30;
  if (type === 'password') { password += 25; newPassword += 8; }
  if (type === 'tel') { username += 6; otp += 6; }
  if (type === 'text') username += 3;
  if (type === 'number') otp += 8;

  if (acUsername) username += 55;
  if (acEmail) username += 48;
  if (acCurrent) password += 60;
  if (acNew) newPassword += 60;
  if (acOtp) otp += 60;

  if (userStrong) username += 26;
  else if (userRow) username += 12;
  if (passStrong) password += isNewStrong ? 8 : 26;
  else if (passRow) password += newRow ? 4 : 12;
  if (isNewStrong) newPassword += 34;
  else if (newRow) newPassword += 16;
  if (otpStrong) otp += 26;
  else if (otpRow) otp += 14;
  if (genericStrong) otp += 12;
  else if (genericRow) otp += 6;
  if (pinStrong) otp += 18;
  if (type === 'password' && otpStrong) otp += 25;

  if (numericish(input)) {
    if (input.maxLength >= 4 && input.maxLength <= 8) otp += 26;
    else if (input.maxLength === 1) otp += 6;
    if (input.pattern && (genericStrong || otpStrong)) otp += 6;
  }

  if (passStrong || passRow) username -= 15;
  if (addressWeakHit && !userStrong) username -= 12;
  if (phoneHit && !userStrong && !acUsername && !acEmail) username -= 25;
  if (rowNegative) username -= 40;
  if (formLoginHit && !formSearchHit && !formPaymentHit) { username += 4; password += 4; newPassword += 2; }
  if (formSearchHit) username -= 18;
  if (formPaymentHit) { username -= 20; password -= 25; newPassword -= 25; otp -= 10; }

  const suppressed = new Set<FieldKind>();
  if (paymentHit) { suppressed.add('username'); suppressed.add('password'); suppressed.add('newPassword'); suppressed.add('otp'); }
  if (searchHit || newsletterHit) suppressed.add('username');
  if (couponHit || captchaHit) suppressed.add('otp');
  if (captchaHit) suppressed.add('username');
  if (addressStrongHit && !acEmail && !acUsername) suppressed.add('username');
  const blocked = paymentHit || searchHit || newsletterHit || couponHit || captchaHit
    || addressStrongHit || type === 'search';

  const allowed: FieldKind[] = [];
  if (['text', 'email', 'tel'].includes(type)) allowed.push('username');
  if (type === 'password' || type === 'text' && (passStrong || passRow || acCurrent || acNew)) {
    allowed.push('password', 'newPassword');
  }
  if (['text', 'tel', 'number'].includes(type)
    || type === 'password' && (acOtp || otpStrong)) allowed.push('otp');

  const scores: Record<FieldKind, number> = { username, password, newPassword, otp };
  const priority: FieldKind[] = ['otp', 'newPassword', 'password', 'username'];
  const candidates = allowed.filter(kind => !suppressed.has(kind))
    .map(kind => ({ kind, score: scores[kind], rank: priority.indexOf(kind) }))
    .sort((a, b) => b.score - a.score || a.rank - b.rank);
  const best = candidates[0];
  if (!best || best.score < CLASSIFY_THRESHOLD) return { score: best?.score ?? 0, blocked };
  return { kind: best.kind, score: best.score, blocked };
}

export function classifyField(input: HTMLInputElement): Classification | undefined {
  const scored = scoreField(input);
  return scored.kind ? { kind: scored.kind, score: scored.score } : undefined;
}
