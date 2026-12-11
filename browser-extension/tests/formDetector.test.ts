// @vitest-environment jsdom

import { beforeEach, describe, expect, it, vi } from 'vitest';
import { fieldKind, fieldsIn, formKind, safeFormDestination, scopeFor, usable } from '../src/content/detect/form';
import { fillOtpGroup, fillValue } from '../src/content/fill';

function markup(html: string) {
  document.body.innerHTML = html;
  return Array.from(document.querySelectorAll('input'));
}

beforeEach(() => {
  vi.restoreAllMocks();
  vi.spyOn(HTMLElement.prototype, 'getBoundingClientRect').mockImplementation(function (this: HTMLElement) {
    return new DOMRect(0, 0, Number(this.dataset.w ?? 240), Number(this.dataset.h ?? 32));
  });
});

describe('form detection', () => {
  it('groups email and current-password inputs and keeps independent forms apart', () => {
    const [email, password, other] = markup(`
      <form><input type="email" autocomplete="username"><input type="password" autocomplete="current-password"></form>
      <form><input type="password" id="other"></form>`);
    expect(fieldsIn(scopeFor(password), password)).toMatchObject({ username: email, password, newPasswords: [] });
    expect(fieldsIn(scopeFor(other)).username).toBeUndefined();
  });

  it('detects a new password and confirmation and preserves current-password on changes', () => {
    const [current, next, confirm] = markup(`<form>
      <input type="password" autocomplete="current-password"><input type="password" autocomplete="new-password">
      <input type="password" name="confirmPassword"></form>`);
    expect(fieldsIn(scopeFor(next), next)).toMatchObject({ password: current, newPasswords: [next, confirm] });
    expect(formKind(next)).toBe('newPassword');
    expect(formKind(confirm)).toBe('newPassword');
  });

  it('infers unlabelled confirmation fields without treating them as a sign-in pair', () => {
    const [first, second] = markup('<form><input type="password"><input type="password"></form>');
    expect(fieldsIn(scopeFor(first)).newPasswords).toEqual([first, second]);
    expect(formKind(first)).toBe('newPassword');
  });

  it('recognizes both steps of a split email and password form after a SPA replaces the input', () => {
    const [email] = markup('<section role="form"><input autocomplete="section-auth username" type="email"></section>');
    expect(formKind(email)).toBe('username');
    const scope = scopeFor(email);
    const password = document.createElement('input');
    password.type = 'password';
    email.replaceWith(password);
    expect(usable(email)).toBe(false);
    expect(fieldsIn(scope, password)).toMatchObject({ password, newPasswords: [] });
  });

  it('recognizes autocomplete and 6-digit numeric OTPs without matching regular phone fields', () => {
    const [one, numeric, phone, card] = markup(`<input autocomplete="one-time-code">
      <input maxlength="6" inputmode="numeric"><input type="tel" name="phone">
      <input name="cc-number" autocomplete="cc-number" inputmode="numeric" maxlength="16">`);
    expect([one, numeric, phone, card].map(fieldKind)).toEqual(['otp', 'otp', undefined, undefined]);
  });

  it('excludes small, disabled, readonly and invisible inputs', () => {
    // 18 px tall is the floor: an unstyled Chromium input is 21 px.
    const inputs = markup(`<input type="password" data-w="109"><input type="password" data-h="17">
      <input type="password" readonly><input type="password" disabled><input type="hidden">
      <div hidden><input type="password"></div><fieldset disabled><input type="password"></fieldset>
      <input type="password" style="display:none"><input type="password" style="visibility:hidden">
      <input type="password" style="opacity:0"><input type="password" data-w="110" data-h="18">
      <input type="password" data-w="153" data-h="21">`);
    expect(inputs.map(usable)).toEqual([...Array(10).fill(false), true, true]);
  });

  it('uses the native setter and bubbling input/change events with a React-style own setter', () => {
    const [password] = markup('<form><input type="password"></form>');
    const property = Object.getOwnPropertyDescriptor(HTMLInputElement.prototype, 'value')!;
    const ownSetter = vi.fn();
    Object.defineProperty(password, 'value', { get: property.get, set: ownSetter });
    const changes: string[] = [];
    for (const eventName of ['input', 'change']) {
      password.form!.addEventListener(eventName, (event) => changes.push(event.type + ':' + password.value));
    }
    expect(fillValue(password, 'fixture')).toBe(true);
    expect(ownSetter).not.toHaveBeenCalled();
    expect(changes).toEqual(['input:fixture', 'change:fixture']);
  });

  it('a field named "id" or "elements" does not break detection (form.id and form.elements are shadowed)', () => {
    const [user, pass] = markup(`<form id="frm" class="login-form" action="/login">
      <input type="text" id="id" name="id" placeholder="Username">
      <input type="password" id="pw" name="pw" placeholder="Password">
      <input type="hidden" name="elements" value="x"></form>`);
    expect(fieldKind(user)).toBe('username');
    expect(fieldKind(pass)).toBe('password');
    const fields = fieldsIn(scopeFor(pass), pass);
    expect([fields.username, fields.password]).toEqual([user, pass]);
    expect(safeFormDestination(pass)).toBe(true);
  });

  it('rejects cross-origin form actions including externally associated submit controls', () => {
    const [password] = markup(`<form id="auth" action="/local"><input type="password"></form>
      <button form="auth" formaction="https://other.example">Submit</button>`);
    expect(safeFormDestination(password)).toBe(false);
    document.querySelector('button')!.setAttribute('formaction', '/local');
    expect(safeFormDestination(password)).toBe(true);
  });
});

describe('split OTP groups and shadow forms', () => {
  function otpBoxes(count: number): HTMLInputElement[] {
    return markup('<form>' + Array.from({ length: count }, (_, i) =>
      `<input type="text" maxlength="1" inputmode="numeric" id="b${i}">`).join('') + '</form>');
  }

  it('detects 4-8 adjacent single-character boxes as one group', () => {
    const boxes = otpBoxes(6);
    const fields = fieldsIn(scopeFor(boxes[2]), boxes[2]);
    expect(fields.otpGroup).toEqual(boxes);
    expect(fields.otp).toBe(boxes[2]);
    expect(boxes.map(fieldKind)).toEqual(Array(6).fill('otp'));
    expect(boxes.map(formKind)).toEqual(Array(6).fill('otp'));
    expect(fieldsIn(scopeFor(boxes[0])).otpGroup).toEqual(boxes);
    expect(fieldsIn(scopeFor(boxes[0])).otp).toBe(boxes[0]);
    const nine = otpBoxes(9);
    expect(fieldsIn(scopeFor(nine[0])).otpGroup).toBeUndefined();
  });

  it('fills one character per box with input and change events', () => {
    const boxes = otpBoxes(4);
    const seen: string[] = [];
    boxes.forEach((box, i) => {
      box.addEventListener('input', () => seen.push(`input${i}:${box.value}`));
      box.addEventListener('change', () => seen.push(`change${i}:${box.value}`));
    });
    expect(fillOtpGroup(boxes, '7391')).toBe(true);
    expect(boxes.map(box => box.value)).toEqual(['7', '3', '9', '1']);
    expect(seen).toEqual(['input0:7', 'change0:7', 'input1:3', 'change1:3',
      'input2:9', 'change2:9', 'input3:1', 'change3:1']);
  });

  it('refuses mismatched codes and groups containing an unusable box without touching any box', () => {
    const boxes = otpBoxes(4);
    expect(fillOtpGroup(boxes, '123')).toBe(false);
    expect(fillOtpGroup(boxes, '12345')).toBe(false);
    boxes[1].disabled = true;
    expect(fillOtpGroup(boxes, '1234')).toBe(false);
    expect(boxes.map(box => box.value)).toEqual(['', '', '', '']);
  });

  it('finds fields inside open shadow roots from the form, host and document scopes', () => {
    const host = document.createElement('div');
    document.body.append(host);
    const root = host.attachShadow({ mode: 'open' });
    root.innerHTML = '<form><input type="text" autocomplete="username">'
      + '<input type="password" autocomplete="current-password"></form>';
    const [user, pass] = Array.from(root.querySelectorAll('input'));
    expect(fieldsIn(scopeFor(pass), pass)).toMatchObject({ username: user, password: pass });
    expect(fieldsIn(host)).toMatchObject({ username: user, password: pass });
    expect(fieldsIn(document)).toMatchObject({ username: user, password: pass });
    expect(formKind(user)).toBe('username');
    expect(formKind(pass)).toBe('password');
  });

  it('treats a lone hintless field with a Continue button as a username step, but not a search box', () => {
    const [step] = markup('<form><input type="text" name="field1"><button type="submit">Continue</button></form>');
    expect(fieldsIn(scopeFor(step)).username).toBe(step);
    expect(formKind(step)).toBe('username');
    const [search] = markup('<form><input type="text" name="q" aria-label="Search">'
      + '<button type="submit">Search</button></form>');
    expect(fieldsIn(scopeFor(search)).username).toBeUndefined();
    expect(formKind(search)).toBeUndefined();
  });
});
