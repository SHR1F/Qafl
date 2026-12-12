// @vitest-environment jsdom

import { beforeEach, describe, expect, it, vi } from 'vitest';
import { fieldsIn, scopeFor } from '../src/content/detect/form';
import { GestureTracker, fillFields, fillValue, refillRedrawn } from '../src/content/fill';
import type { FillTarget } from '../src/content/fill';

beforeEach(() => {
  vi.restoreAllMocks();
  vi.spyOn(HTMLElement.prototype, 'getBoundingClientRect').mockImplementation(function (this: HTMLElement) {
    return new DOMRect(0, 0, Number(this.dataset.w ?? 240), Number(this.dataset.h ?? 32));
  });
});

function markup(html: string): HTMLInputElement[] {
  document.body.innerHTML = html;
  return Array.from(document.querySelectorAll<HTMLInputElement>('input'));
}

describe('fill gating', () => {
  it('refuses to fill without a recent gesture, and fills with one', () => {
    const now = vi.spyOn(Date, 'now').mockReturnValue(100_000);
    const [user, pass] = markup(
      '<form><input type="text" id="u" autocomplete="username"><input type="password" id="p"></form>',
    );
    const fields = fieldsIn(scopeFor(pass), pass);
    const tracker = new GestureTracker(5000);
    expect(fillFields(fields, { username: 'alice', password: 'secret-1' }, tracker)).toBe(false);
    expect([user.value, pass.value]).toEqual(['', '']);
    tracker.markPageGesture(100_000);
    expect(fillFields(fields, { username: 'alice', password: 'secret-1' }, tracker)).toBe(true);
    expect([user.value, pass.value]).toEqual(['alice', 'secret-1']);
    now.mockReturnValue(100_000 + 5001);
    expect(fillFields(fields, { username: 'bob' }, tracker)).toBe(false);
    expect(user.value).toBe('alice');
  });

  it('external (popup/menu/command) gestures count within 5 s', () => {
    vi.spyOn(Date, 'now').mockReturnValue(50_000);
    const [, pass] = markup('<form><input type="text" autocomplete="username"><input type="password"></form>');
    const fields = fieldsIn(scopeFor(pass), pass);
    const tracker = new GestureTracker();
    tracker.markExternalGesture(50_000);
    expect(fillFields(fields, { password: 'secret-2' }, tracker)).toBe(true);
    expect(pass.value).toBe('secret-2');
  });

  it('signup and change-password forms receive the new password in both fields', () => {
    const [email, first, confirm] = markup(`<form>
      <input type="email" autocomplete="email">
      <input type="password" autocomplete="new-password">
      <input type="password" autocomplete="new-password"></form>`);
    const fields = fieldsIn(scopeFor(first), first);
    expect(fields.newPasswords).toEqual([first, confirm]);
    expect(fillFields(fields, { username: 'a@b.example', generated: 'Gen-1234' })).toBe(true);
    expect([email.value, first.value, confirm.value]).toEqual(['a@b.example', 'Gen-1234', 'Gen-1234']);
  });

  it('change-password form: a saved login fills the current field, a generated one the new pair', () => {
    const [current, next, confirm] = markup(`<form>
      <input type="password" autocomplete="current-password">
      <input type="password" autocomplete="new-password">
      <input type="password" name="confirmPassword"></form>`);
    const fields = fieldsIn(scopeFor(next), next);
    expect(fields.password).toBe(current);
    expect(fillFields(fields, { password: 'saved-old-1' })).toBe(true);
    expect([current.value, next.value, confirm.value]).toEqual(['saved-old-1', '', '']);
    expect(fillFields(fields, { generated: 'brand-new-1' })).toBe(true);
    expect([current.value, next.value, confirm.value]).toEqual(['saved-old-1', 'brand-new-1', 'brand-new-1']);
  });

  it('respects maxlength and refuses hidden, disabled and readonly fields', () => {
    const [short, hidden, disabled, readonly] = markup(`
      <input type="text" maxlength="4" id="a">
      <input type="text" id="b" style="display:none">
      <input type="text" id="c" disabled>
      <input type="text" id="d" readonly>`);
    expect(fillValue(short, '123456')).toBe(true);
    expect(short.value).toBe('1234');
    expect(fillValue(hidden, 'x')).toBe(false);
    expect(fillValue(disabled, 'x')).toBe(false);
    expect(fillValue(readonly, 'x')).toBe(false);
  });

  it('uses the native setter so React-style own setters are bypassed', () => {
    const [password] = markup('<form><input type="password"></form>');
    const property = Object.getOwnPropertyDescriptor(HTMLInputElement.prototype, 'value')!;
    const ownSetter = vi.fn();
    Object.defineProperty(password, 'value', { get: property.get, set: ownSetter });
    const changes: string[] = [];
    for (const eventName of ['input', 'change']) {
      password.form!.addEventListener(eventName, () => changes.push(eventName + ':' + password.value));
    }
    expect(fillValue(password, 'fixture')).toBe(true);
    expect(ownSetter).not.toHaveBeenCalled();
    expect(changes).toEqual(['input:fixture', 'change:fixture']);
  });
});

// Before this change, on a page that draws its fields again on the first
// input (new elements, same names), the password went into an element that
// was gone: the sign-in had an empty password.
describe('a page that draws its fields again on the first input', () => {
  it('the password lands in the field that is there afterwards', () => {
    document.body.innerHTML = '<form id="f"><div id="fields"></div><button type="submit">Log In</button></form>';
    const values: Record<string, string> = { email: '', password: '' };
    let drawn = 0;
    const draw = () => {
      drawn += 1;
      document.getElementById('fields')!.innerHTML = `
        <input id="e${drawn}" name="email" type="text" aria-label="Email">
        <input id="p${drawn}" name="password" type="password" aria-label="Password">`;
      for (const input of document.querySelectorAll<HTMLInputElement>('#fields input')) {
        input.value = values[input.name];
        input.addEventListener('input', () => {
          values[input.name] = input.value;
          if (drawn === 1) draw();
        });
      }
    };
    draw();
    vi.spyOn(HTMLElement.prototype, 'getBoundingClientRect').mockImplementation(() => new DOMRect(0, 0, 240, 32));
    const form = document.getElementById('f')!;
    const fields = fieldsIn(form);
    const written: FillTarget[] = [];
    const data = { username: 'alice@example.com', password: 'secret-1' };
    expect(fillFields(fields, data, undefined, written)).toBe(true);
    expect(refillRedrawn(fields, () => fieldsIn(form), data, undefined, written)).toBe(true);
    expect(document.querySelector<HTMLInputElement>('input[name=email]')!.value).toBe('alice@example.com');
    expect(document.querySelector<HTMLInputElement>('input[name=password]')!.value).toBe('secret-1');
    expect(values).toEqual({ email: 'alice@example.com', password: 'secret-1' });
    expect(written.every(target => target.input.isConnected)).toBe(true);
  });

  it('does nothing on a page that keeps its fields', () => {
    document.body.innerHTML = '<form id="g"><input name="email" aria-label="Email"><input name="password" type="password"></form>';
    vi.spyOn(HTMLElement.prototype, 'getBoundingClientRect').mockImplementation(() => new DOMRect(0, 0, 240, 32));
    const form = document.getElementById('g')!;
    const fields = fieldsIn(form);
    fillFields(fields, { username: 'a@b.example', password: 'x-secret' });
    expect(refillRedrawn(fields, () => fieldsIn(form), { username: 'a@b.example', password: 'x-secret' })).toBe(false);
  });
});
