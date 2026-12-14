// @vitest-environment jsdom

import { beforeEach, describe, expect, it, vi } from 'vitest';
import { accountText, shownAccount } from '../../src/content/detect/account';
import { fieldsIn, scopeFor } from '../../src/content/detect/form';

function accountOn(html: string): string {
  document.body.innerHTML = html;
  const password = document.querySelector<HTMLInputElement>('input[type="password"]')!;
  const scope = scopeFor(password);
  return shownAccount(scope, fieldsIn(scope, password));
}

beforeEach(() => {
  vi.restoreAllMocks();
  vi.spyOn(HTMLElement.prototype, 'getBoundingClientRect').mockImplementation(() => new DOMRect(0, 0, 240, 32));
});

describe('accountText', () => {
  it('takes whole email addresses and phone numbers only', () => {
    expect(accountText(' shefo@gmail.com ')).toBe('shefo@gmail.com');
    expect(accountText('+20 100 123 4567')).toBe('+20 100 123 4567');
    expect(accountText('Welcome, shefo@gmail.com')).toBe('');
    expect(accountText('s•••@gmail.com')).toBe('');
    expect(accountText('s***@gmail.com')).toBe('');
    expect(accountText('support@example.com')).toBe('');
    expect(accountText('123')).toBe('');
    // A back arrow printed right before the address is not part of it.
    expect(accountText('←bob@example.com')).toBe('');
    expect(accountText('مها@مثال.مصر')).toBe('مها@مثال.مصر');
  });

  it('Microsoft: a back button right next to the address does not change it', () => {
    expect(accountOn(`
      <form>
        <div class="identityBanner"><button type="button" class="backButton" aria-label="Back">←</button><div id="displayName" class="identity">bob@example.com</div></div>
        <input type="password" name="passwd" autocomplete="current-password">
        <button type="submit">Sign in</button>
      </form>`)).toBe('bob@example.com');
  });
});

// Structures modelled on the public password steps of these sites.
describe('the account a password step shows', () => {
  it('Google: the chosen account printed above the password, kept in a hidden field', () => {
    expect(accountOn(`
      <div id="view_container">
        <div class="profile" data-email="shefo.home@gmail.com">
          <div class="identity"><div data-profile-identifier>shefo.home@gmail.com</div></div>
        </div>
        <form method="post" action="/v3/signin/_/AccountsSignInUi/data/batchexecute">
          <input type="email" name="identifier" value="shefo.home@gmail.com" hidden>
          <input type="password" name="Passwd" autocomplete="current-password" aria-label="Enter your password">
          <button type="button">Next</button>
        </form>
      </div>`)).toBe('shefo.home@gmail.com');
  });

  it('Microsoft: the display name block with the email, login field moved off screen', () => {
    expect(accountOn(`
      <div class="identityBanner"><div id="displayName" class="identity" title="shefo@outlook.com">shefo@outlook.com</div></div>
      <form name="f1" method="post" action="https://login.live.com/ppsecure/post.srf">
        <input type="hidden" name="loginfmt" value="shefo@outlook.com">
        <input type="password" name="passwd" id="i0118" autocomplete="current-password" placeholder="Password">
        <input type="submit" value="Sign in">
      </form>`)).toBe('shefo@outlook.com');
  });

  it('Amazon: the email beside a Change link, in a hidden email field', () => {
    expect(accountOn(`
      <form name="signIn" method="post" action="https://www.amazon.eg/ap/signin">
        <div class="a-row"><span>shefo@example.com</span> <a id="ap_change_login_claim" href="#">Change</a></div>
        <input type="hidden" name="email" value="shefo@example.com">
        <input type="password" id="ap_password" name="password">
        <input type="submit" id="signInSubmit" value="Sign in">
      </form>`)).toBe('shefo@example.com');
  });

  it('Apple: the account in a read-only field above the password', () => {
    expect(accountOn(`
      <div class="signin-form">
        <input type="text" id="account_name_text_field" value="shefo@icloud.com" readonly autocomplete="username">
        <input type="password" id="password_text_field" autocomplete="current-password">
        <button id="sign-in" aria-label="Continue">→</button>
      </div>`)).toBe('shefo@icloud.com');
  });

  it('a bank that shows the phone number chosen on step one', () => {
    expect(accountOn(`
      <form action="/login/password" method="post">
        <p class="user-id-display">+20 100 123 4567</p>
        <input type="password" name="pin" autocomplete="current-password">
        <button type="submit">تسجيل الدخول</button>
      </form>`)).toBe('+20 100 123 4567');
  });

  it('a one-page sign-in with its own account field shows no account', () => {
    expect(accountOn(`
      <form action="/session" method="post">
        <input type="text" name="login" autocomplete="username">
        <input type="password" name="password">
        <p>Questions? support@github.example</p>
        <input type="submit" value="Sign in">
      </form>`)).toBe('');
  });

  it('help addresses and mail links are never taken for the account', () => {
    expect(accountOn(`
      <form action="/pwd" method="post">
        <input type="password" name="password">
        <p><a href="mailto:help@site.example">help@site.example</a></p>
        <small>noreply@site.example</small>
        <button type="submit">Sign in</button>
      </form>`)).toBe('');
  });

  it('a masked address is not an account', () => {
    expect(accountOn(`
      <form><p class="account-email">s••••o@gmail.com</p><input type="password"><button>Sign in</button></form>`)).toBe('');
  });
});
