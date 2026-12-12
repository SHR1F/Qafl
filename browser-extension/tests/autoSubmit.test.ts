// @vitest-environment jsdom

import { JSDOM } from 'jsdom';
import { beforeEach, describe, expect, it, vi } from 'vitest';
import { hasCaptcha, planSubmit, pressOnce } from '../src/content/autoSubmit';
import { fieldsIn, scopeFor } from '../src/content/detect/form';

function page(html: string) {
  document.body.innerHTML = html;
  return document;
}

function planFor(selector: string) {
  const input = document.querySelector<HTMLInputElement>(selector)!;
  const scope = scopeFor(input);
  const fields = fieldsIn(scope, input);
  const filled = [fields.username, fields.password, fields.otp].filter((field): field is HTMLInputElement => !!field);
  return planSubmit(scope, fields, filled);
}

beforeEach(() => {
  vi.restoreAllMocks();
  vi.spyOn(HTMLElement.prototype, 'getBoundingClientRect').mockImplementation(() => new DOMRect(0, 0, 240, 32));
});

describe('which button "Sign in automatically" presses', () => {
  it('the identifier step: Next, not the social sign-in or Create account buttons', () => {
    page(`<div role="form">
      <input type="email" id="identifier" autocomplete="username">
      <button type="button" id="google">Sign in with Google</button>
      <button type="button" id="create">Create account</button>
      <button type="button" id="next">Next</button></div>`);
    const plan = planFor('#identifier');
    expect(plan.step).toBe('identifier');
    expect(plan.button?.id).toBe('next');
  });

  it('the password step: the form\'s own submit button, not Show password or Forgot password', () => {
    page(`<form action="/session" method="post">
      <input type="email" autocomplete="username">
      <input type="password" id="pw" autocomplete="current-password">
      <button type="button" aria-label="Show password">👁</button>
      <button type="button">Forgot password?</button>
      <button type="submit" id="signin">Sign in</button></form>`);
    const plan = planFor('#pw');
    expect(plan).toMatchObject({ step: 'password' });
    expect(plan.button?.id).toBe('signin');
  });

  it('Arabic buttons count', () => {
    page(`<form action="/login"><input name="user" autocomplete="username"><input type="password" id="pw">
      <button type="button">نسيت كلمة المرور؟</button><button type="button" id="go">تسجيل الدخول</button></form>`);
    expect(planFor('#pw').button?.id).toBe('go');
  });

  it('a form with no visible button is submitted the way Enter would', () => {
    page(`<form action="/login" id="f"><input name="user" autocomplete="username"><input type="password" id="pw"></form>`);
    const plan = planFor('#pw');
    expect(plan.button).toBeUndefined();
    expect(plan.form?.id).toBe('f');
  });
});

describe('when it refuses to press', () => {
  it('sign-up and change-password forms are never submitted', () => {
    page(`<form><input type="email" autocomplete="username"><input type="password" id="np" autocomplete="new-password">
      <input type="password" autocomplete="new-password"><button type="submit">Create account</button></form>`);
    expect(planFor('#np').stop).toBe('not-sign-in');
    page(`<form><input type="password" id="cp" autocomplete="current-password"><input type="password" autocomplete="new-password">
      <button type="submit">Change password</button></form>`);
    expect(planFor('#cp').stop).toBe('not-sign-in');
  });

  it('payment fields in the form stop it', () => {
    page(`<form><input name="user" autocomplete="username"><input type="password" id="pw">
      <input name="cardnumber" autocomplete="cc-number"><button type="submit">Sign in</button></form>`);
    expect(planFor('#pw').stop).toBe('payment');
  });

  it('a CAPTCHA anywhere on the page stops it', () => {
    page(`<form><input name="user" autocomplete="username"><input type="password" id="pw">
      <div class="g-recaptcha" data-sitekey="x"></div><button type="submit">Sign in</button></form>`);
    expect(planFor('#pw').stop).toBe('captcha');
    page(`<form><input name="user" autocomplete="username"><input type="password" id="pw"><button type="submit">Sign in</button></form>
      <iframe src="https://challenges.cloudflare.com/turnstile/v0/x" title="Widget"></iframe>`);
    expect(hasCaptcha(document)).toBe(true);
    expect(planFor('#pw').stop).toBe('captcha');
  });

  it('a form that posts to another site is filled but never submitted', () => {
    page(`<form action="https://collector.example.net/steal" method="post"><input name="user" autocomplete="username">
      <input type="password" id="pw"><button type="submit">Sign in</button></form>`);
    expect(planFor('#pw').stop).toBe('other-site');
  });

  it('only on https (or localhost)', () => {
    const dom = new JSDOM(`<form action="/login"><input name="user" autocomplete="username"><input type="password" id="pw">
      <button type="submit">Sign in</button></form>`, { url: 'http://shop.example.com/login' });
    const doc = dom.window.document;
    const input = doc.querySelector<HTMLInputElement>('#pw')!;
    const scope = input.form!;
    const fields = { password: input, newPasswords: [] as HTMLInputElement[], username: doc.querySelector<HTMLInputElement>('input[name=user]')! };
    expect(planSubmit(scope, fields, [fields.username, input]).stop).toBe('insecure');
  });
});

describe('pressing', () => {
  it('presses exactly once, waiting for the page to enable the button', async () => {
    page(`<form action="/login"><input name="user" autocomplete="username"><input type="password" id="pw">
      <button type="submit" id="signin" disabled>Sign in</button></form>`);
    const plan = planFor('#pw');
    const button = document.querySelector<HTMLButtonElement>('#signin')!;
    const clicks = vi.fn((event: Event) => event.preventDefault());
    button.addEventListener('click', clicks);
    setTimeout(() => { button.disabled = false; }, 120);
    expect(await pressOnce(plan)).toBe(true);
    expect(clicks).toHaveBeenCalledTimes(1);
  });

  it('a button that stays disabled is not pressed', async () => {
    page(`<form action="/login"><input name="user" autocomplete="username"><input type="password" id="pw">
      <button type="submit" id="signin" disabled>Sign in</button></form>`);
    const clicks = vi.fn();
    document.querySelector('#signin')!.addEventListener('click', clicks);
    expect(await pressOnce(planFor('#pw'), 150)).toBe(false);
    expect(clicks).not.toHaveBeenCalled();
  });
});
