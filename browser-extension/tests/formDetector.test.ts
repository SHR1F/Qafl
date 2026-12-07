// @vitest-environment jsdom

import { beforeEach, describe, expect, it, vi } from 'vitest';
import { fieldKind, fieldsIn, fillValue, formKind, safeFormDestination, scopeFor, usable } from '../src/content/formDetector';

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
    expect(formKind(next)).toBe('new-password');
    expect(formKind(confirm)).toBe('new-password');
  });

  it('infers unlabelled confirmation fields without treating them as a sign-in pair', () => {
    const [first, second] = markup('<form><input type="password"><input type="password"></form>');
    expect(fieldsIn(scopeFor(first)).newPasswords).toEqual([first, second]);
    expect(formKind(first)).toBe('new-password');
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
    const inputs = markup(`<input type="password" data-w="109"><input type="password" data-h="21">
      <input type="password" readonly><input type="password" disabled><input type="hidden">
      <div hidden><input type="password"></div><fieldset disabled><input type="password"></fieldset>
      <input type="password" style="display:none"><input type="password" style="visibility:hidden">
      <input type="password" style="opacity:0"><input type="password" data-w="110" data-h="22">`);
    expect(inputs.map(usable)).toEqual([...Array(10).fill(false), true]);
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

  it('rejects cross-origin form actions including externally associated submit controls', () => {
    const [password] = markup(`<form id="auth" action="/local"><input type="password"></form>
      <button form="auth" formaction="https://other.example">Submit</button>`);
    expect(safeFormDestination(password)).toBe(false);
    document.querySelector('button')!.setAttribute('formaction', '/local');
    expect(safeFormDestination(password)).toBe(true);
  });
});
