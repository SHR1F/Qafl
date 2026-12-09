import { classifyField, scoreField } from './detect/classify';
import type { FieldKind, FieldScore } from './detect/classify';
import { collectInputs, collectMatching, containsDeep } from './detect/collect';
import { findOtpGroups, isOtpBox } from './detect/otp';

export type { FieldKind };

export interface FormFields {
  username?: HTMLInputElement;
  password?: HTMLInputElement;
  newPasswords: HTMLInputElement[];
  otp?: HTMLInputElement;
  otpGroup?: HTMLInputElement[];
}

function passesUsable(input: HTMLInputElement, minWidth: number, minHeight: number): boolean {
  if (!input.isConnected || input.disabled || input.readOnly || input.matches(':disabled')
    || input.closest('[hidden], [inert], [aria-hidden="true"]') || input.type === 'hidden') return false;
  const size = input.getBoundingClientRect();
  if (size.width < minWidth || size.height < minHeight) return false;
  const computed = input.ownerDocument.defaultView?.getComputedStyle(input);
  return !!computed && computed.visibility === 'visible' && computed.display !== 'none'
    && computed.opacity !== '0' && (input.checkVisibility?.({ checkOpacity: true, checkVisibilityCSS: true }) ?? true);
}

export function usable(input: HTMLInputElement): boolean {
  return passesUsable(input, 110, 22);
}

/**
 * Like usable(), but for a member of a detected split one-time-code group:
 * real code boxes are about 40-56 px wide. Use only for group members;
 * every other check (connected, enabled, visible, on screen) is identical.
 */
export function usableOtpBox(input: HTMLInputElement): boolean {
  return passesUsable(input, 20, 20);
}

function structurallyUsable(input: HTMLInputElement, minWidth = 110, minHeight = 22): boolean {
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
  // fieldsIn and by fillValue/fillOtpGroup before anything is written.
  const inputs = collectInputs(input.getRootNode() as ParentNode);
  return findOtpGroups(inputs, structurallyUsableInput).some(group => group.includes(input));
}

export function fieldKind(input: HTMLInputElement): FieldKind | undefined {
  if (!usable(input)) {
    if (usableOtpBox(input) && isOtpBox(input) && inOtpGroup(input)) return 'otp';
    return;
  }
  const scored = classifyField(input);
  if (scored?.kind === 'otp') return 'otp';
  if (isOtpBox(input) && inOtpGroup(input)) return 'otp';
  return scored?.kind;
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
    return root as ParentNode;
  }
}

function autocompleteTokens(input: HTMLInputElement): string[] {
  return (input.getAttribute('autocomplete') ?? '').toLowerCase().split(/\s+/).filter(Boolean);
}

const NEXT_PHRASES = [
  'next', 'continue', 'weiter', 'fortfahren', 'anmelden', 'sign in', 'log in', 'login',
  'siguiente', 'continuar', 'iniciar sesión', 'iniciar sesion', 'continuer', 'connexion',
  'devam', 'ilerle', 'giriş', 'seguinte', 'próximo', 'proximo', 'entrar', 'التالي', 'متابعة',
  'تسجيل الدخول', 'دخول',
];

function hasNextButton(scope: ParentNode): boolean {
  for (const control of collectMatching(scope, 'button, input[type="submit"], input[type="button"], [role="button"]')) {
    const text = [control.textContent, control.getAttribute('aria-label'),
      control instanceof HTMLInputElement ? control.value : '']
      .filter(Boolean).join(' ').replace(/\s+/g, ' ').trim().toLowerCase();
    if (NEXT_PHRASES.some(phrase => text === phrase || text.includes(phrase))) return true;
  }
  return false;
}

export function fieldsIn(scope: ParentNode, anchor?: HTMLInputElement): FormFields {
  let inputs: HTMLInputElement[];
  if (scope instanceof HTMLFormElement) {
    inputs = collectInputs(scope);
    const seen = new Set(inputs);
    for (const control of Array.from(scope.elements)) {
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
      case 'new-password': newExplicit.push(input); break;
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
  // Plain text usernames often have no semantic name. Only infer inside an actual sign-in form.
  if (!fields.username && pw && scope instanceof HTMLFormElement) {
    fields.username = inputs.slice(0, index(pw)).filter(plainText).at(-1);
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
  if (group.newPasswords.includes(input)) return 'new-password';
  if (group.password === input) return 'password';
  if (group.username === input) return 'username';
  if (group.otp === input) return 'otp';
}

function setInputValue(input: HTMLInputElement, value: string): boolean {
  const view = input.ownerDocument.defaultView;
  const setter = view && Object.getOwnPropertyDescriptor(view.HTMLInputElement.prototype, 'value')?.set;
  if (!setter || !view) return false;
  setter.call(input, value);
  input.dispatchEvent(new view.Event('input', { bubbles: true, composed: true }));
  input.dispatchEvent(new view.Event('change', { bubbles: true, composed: true }));
  return true;
}

export function fillValue(input: HTMLInputElement, value: string): boolean {
  if (!usable(input)) return false;
  return setInputValue(input, value);
}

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

export function safeFormDestination(input: HTMLInputElement): boolean {
  const form = input.form;
  if (!form) return true;
  try {
    const here = input.ownerDocument.location.origin;
    return new URL(form.action).origin === here
      && [...form.elements].every(control => !control.hasAttribute('formaction')
        || new URL(control.getAttribute('formaction') || form.action, input.ownerDocument.baseURI).origin === here);
  } catch {
    return false;
  }
}
