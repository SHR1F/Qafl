export type FieldKind = 'username' | 'password' | 'new-password' | 'otp';

export interface FormFields {
  username?: HTMLInputElement;
  password?: HTMLInputElement;
  newPasswords: HTMLInputElement[];
  otp?: HTMLInputElement;
}

export function usable(input: HTMLInputElement): boolean {
  if (!input.isConnected || input.disabled || input.readOnly || input.matches(':disabled')
    || input.closest('[hidden], [inert], [aria-hidden="true"]') || input.type === 'hidden') return false;
  const size = input.getBoundingClientRect();
  if (size.width < 110 || size.height < 22) return false;
  const computed = input.ownerDocument.defaultView?.getComputedStyle(input);
  return !!computed && computed.visibility === 'visible' && computed.display !== 'none'
    && computed.opacity !== '0' && (input.checkVisibility?.({ checkOpacity: true, checkVisibilityCSS: true }) ?? true);
}

function hint(input: HTMLInputElement): string {
  return [input.name, input.id, input.getAttribute('aria-label'), input.placeholder,
    ...Array.from(input.labels ?? [], label => label.textContent)].filter(Boolean).join(' ').toLowerCase();
}

export function fieldKind(input: HTMLInputElement): FieldKind | undefined {
  if (!usable(input)) return;
  const autocomplete = (input.getAttribute('autocomplete') ?? '').toLowerCase().split(/\s+/).at(-1);
  const label = hint(input);
  if (autocomplete === 'one-time-code' || (['text', 'tel', 'number', 'password'].includes(input.type)
    && (/(?:^|\W)(?:otp|totp|2fa|mfa|one.?time|verification.?code|security.?code)(?:$|\W)/i.test(label)
      || (input.maxLength === 6 && (input.inputMode === 'numeric' || input.type === 'tel' || /0-9|\\d/.test(input.pattern)))))) {
    return 'otp';
  }
  if (input.type === 'password' || (input.type === 'text' && ['new-password', 'current-password'].includes(autocomplete ?? ''))) {
    if (autocomplete === 'current-password') return 'password';
    if (autocomplete === 'new-password' || /new.?pass|confirm|repeat|retype|pass.*again|تأكيد/.test(label)) return 'new-password';
    return 'password';
  }
  if (['text', 'email', 'tel'].includes(input.type) && (autocomplete === 'username' || autocomplete === 'email'
    || input.type === 'email' || /user|email|e-mail|login|account|مستخدم|بريد/.test(label))) return 'username';
}

export function scopeFor(input: HTMLInputElement): ParentNode {
  return input.form ?? input.closest('[role="form"], fieldset') ?? input.getRootNode() as ParentNode;
}

export function fieldsIn(scope: ParentNode, anchor?: HTMLInputElement): FormFields {
  const inputs = scope instanceof HTMLFormElement
    ? Array.from(scope.elements).filter(control => control instanceof HTMLInputElement)
    : Array.from(scope.querySelectorAll('input')).filter(input => !input.form && (!anchor || scopeFor(input) === scope));
  const fields: FormFields = { newPasswords: [] };
  const candidates: HTMLInputElement[] = [];
  const usernames: HTMLInputElement[] = [];
  for (const input of inputs) {
    switch (fieldKind(input)) {
      case 'username': usernames.push(input); break;
      case 'password': candidates.push(input); break;
      case 'new-password': fields.newPasswords.push(input); break;
      case 'otp': fields.otp ??= input; break;
    }
  }
  if (!fields.newPasswords.length && candidates.length === 2
    && candidates.every(input => !input.autocomplete || input.autocomplete === 'off')) {
    fields.newPasswords = candidates;
  } else if (fields.newPasswords.length === 1 && candidates.length === 1
    && !candidates[0].autocomplete && inputs.indexOf(candidates[0]) > inputs.indexOf(fields.newPasswords[0])) {
    fields.newPasswords.push(candidates.pop()!);
    fields.password = candidates[0];
  } else {
    fields.password = anchor && candidates.includes(anchor) ? anchor : candidates[0];
  }
  const password = fields.password ?? fields.newPasswords[0];
  fields.username = anchor && usernames.includes(anchor) ? anchor
    : usernames.filter(input => !password || inputs.indexOf(input) < inputs.indexOf(password)).at(-1) ?? usernames[0];
  // Plain text usernames often have no semantic name. Only infer inside an actual sign-in form.
  if (!fields.username && password && scope instanceof HTMLFormElement) {
    fields.username = inputs.slice(0, inputs.indexOf(password)).filter(input =>
      usable(input) && input.type === 'text' && !fieldKind(input)
      && (!input.autocomplete || input.autocomplete === 'off')).at(-1);
  }
  return fields;
}

export function formKind(input: HTMLInputElement): FieldKind | undefined {
  if (!usable(input)) return;
  const explicit = fieldKind(input);
  if (explicit === 'otp' || explicit === 'new-password') return explicit;
  if (!explicit && input.type !== 'text') return;
  const group = fieldsIn(scopeFor(input), input);
  if (group.newPasswords.includes(input)) return 'new-password';
  return explicit ?? (group.username === input ? 'username' : undefined);
}

export function fillValue(input: HTMLInputElement, value: string): boolean {
  if (!usable(input)) return false;
  const view = input.ownerDocument.defaultView;
  const setter = view && Object.getOwnPropertyDescriptor(view.HTMLInputElement.prototype, 'value')?.set;
  if (!setter || !view) return false;
  setter.call(input, value);
  input.dispatchEvent(new view.Event('input', { bubbles: true, composed: true }));
  input.dispatchEvent(new view.Event('change', { bubbles: true, composed: true }));
  return true;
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
