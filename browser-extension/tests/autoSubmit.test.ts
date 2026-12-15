// @vitest-environment jsdom

import { JSDOM } from 'jsdom';
import { beforeEach, describe, expect, it, vi } from 'vitest';
import { executePress, hasCaptcha, hasPasskeyPrompt, planSubmit, pressOnce } from '../src/content/autoSubmit';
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

describe('account switches are never pressed', () => {
  it('"Not you?", "Switch account" and "Use another account" are skipped for Sign in', () => {
    page(`<div class="chip"><span>shefo@example.com</span>
        <button type="button" id="switch">Switch account</button></div>
      <form>
        <button type="button" id="another">Use another account</button>
        <button type="button" id="notyou">Not you?</button>
        <input type="password" id="password" autocomplete="current-password">
        <button type="submit" id="signin">Sign in</button></form>`);
    expect(planFor('#password').button?.id).toBe('signin');
  });

  it('a button inside the account chip is never the step\'s button', () => {
    page(`<form><div data-email="shefo@example.com"><button type="button" id="chip">shefo@example.com</button></div>
      <input type="password" id="password" autocomplete="current-password">
      <button type="submit" id="go">Continue</button></form>`);
    expect(planFor('#password').button?.id).toBe('go');
  });

  it('Arabic account switches are skipped too', () => {
    page(`<form><button type="button" id="other">تسجيل الدخول بحساب آخر</button>
      <input type="password" id="password" autocomplete="current-password">
      <button type="submit" id="go">تسجيل الدخول</button></form>`);
    expect(planFor('#password').button?.id).toBe('go');
  });
});

describe('passkey prompts', () => {
  it('a visible passkey dialog stops the press, and leaves the step to the person', () => {
    page(`<div role="dialog">Use your passkey to sign in</div>
      <form><input type="password" id="password" autocomplete="current-password">
      <button type="submit">Sign in</button></form>`);
    expect(hasPasskeyPrompt(document)).toBe(true);
    expect(planFor('#password').stop).toBe('passkey');
  });

  it('a pending WebAuthn request stops the press even with no dialog drawn', () => {
    page(`<form><input type="password" id="password" autocomplete="current-password">
      <button type="submit">Sign in</button></form>`);
    const input = document.querySelector<HTMLInputElement>('#password')!;
    const scope = scopeFor(input);
    expect(planSubmit(scope, fieldsIn(scope, input), [input], { passkeyActive: true }).stop).toBe('passkey');
  });

  it('a dialog that holds the password form itself is a sign-in dialog, not a passkey prompt', () => {
    page(`<div role="dialog"><p>Sign in with your password or a passkey</p>
      <form><input type="password" id="password" autocomplete="current-password">
      <button type="submit" id="go">Sign in</button></form></div>`);
    expect(hasPasskeyPrompt(document)).toBe(false);
    expect(planFor('#password').button?.id).toBe('go');
  });
});

describe('a form with no button', () => {
  it('Enter goes to the last filled field first, and a page that handles it is not submitted twice', () => {
    page(`<form id="f"><input type="password" id="password" autocomplete="current-password"></form>`);
    const plan = planFor('#password');
    expect(plan.form?.id).toBe('f');
    expect(plan.lastField?.id).toBe('password');
    const submitted = vi.fn((event: Event) => event.preventDefault());
    plan.form!.addEventListener('submit', submitted);
    plan.lastField!.addEventListener('keydown', event => {
      if ((event as KeyboardEvent).key === 'Enter') event.preventDefault();
    });
    expect(executePress(plan)).toBe(true);
    expect(submitted).not.toHaveBeenCalled();
  });

  it('a page that ignores Enter gets the form submitted', () => {
    page(`<form id="f"><input type="password" id="password" autocomplete="current-password"></form>`);
    const plan = planFor('#password');
    const submitted = vi.fn((event: Event) => event.preventDefault());
    plan.form!.addEventListener('submit', submitted);
    expect(executePress(plan)).toBe(true);
    expect(submitted).toHaveBeenCalledTimes(1);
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
