// @vitest-environment jsdom

import { describe, expect, it } from 'vitest';
import { classifyField, scoreField } from '../../src/content/detect/classify';

function onlyInput(html: string): HTMLInputElement {
  document.body.innerHTML = html;
  return document.querySelector('input')!;
}

describe('field classifier', () => {
  it('lets autocomplete win over misleading hints', () => {
    const code = onlyInput('<input type="text" aria-label="Code" autocomplete="username">');
    expect(classifyField(code)?.kind).toBe('username');
    const current = onlyInput('<input type="password" aria-label="New password" autocomplete="current-password">');
    expect(classifyField(current)?.kind).toBe('password');
    const fresh = onlyInput('<input type="password" aria-label="Password" autocomplete="new-password">');
    expect(classifyField(fresh)?.kind).toBe('newPassword');
  });

  it('returns undefined below the threshold', () => {
    const plain = onlyInput('<input type="text" name="field1">');
    expect(classifyField(plain)).toBeUndefined();
    expect(scoreField(plain).score).toBeLessThan(25);
    const named = onlyInput('<input type="text" aria-label="Username">');
    expect(classifyField(named)).toMatchObject({ kind: 'username' });
    expect(classifyField(named)!.score).toBeGreaterThanOrEqual(25);
  });

  it('recognises multilingual username and password hints', () => {
    const cases: Array<[string, string]> = [
      ['اسم المستخدم', 'username'], ['كلمة المرور', 'password'],
      ["Nom d'utilisateur", 'username'], ['Mot de passe', 'password'],
      ['Benutzername', 'username'], ['Passwort', 'password'],
      ['Nombre de usuario', 'username'], ['Contraseña', 'password'],
      ['Kullanıcı adı', 'username'], ['Şifre', 'password'],
      ['Nome de usuário', 'username'], ['Senha', 'password'],
      ['Nome utente o e-mail', 'username'], ['Password', 'password'],
      ['Имя пользователя', 'username'], ['Пароль', 'password'],
      ['用户名', 'username'], ['密码', 'password'],
      ['ユーザー名', 'username'], ['パスワード', 'password'],
      ['사용자 이름', 'username'], ['비밀번호', 'password'],
    ];
    for (const [label, kind] of cases) {
      const input = onlyInput(`<input type="${kind === 'password' ? 'password' : 'text'}" aria-label="${label}">`);
      expect(classifyField(input)?.kind, label).toBe(kind);
    }
  });

  it('vetoes traps even with strong positive signals', () => {
    expect(classifyField(onlyInput(
      '<input type="email" autocomplete="email" aria-label="Subscribe to our newsletter">'))).toBeUndefined();
    expect(classifyField(onlyInput('<input type="text" name="coupon" aria-label="Coupon code">'))).toBeUndefined();
    expect(classifyField(onlyInput('<input type="text" autocomplete="cc-number" inputmode="numeric">'))).toBeUndefined();
    expect(classifyField(onlyInput('<input type="text" name="captcha" aria-label="Security code">'))).toBeUndefined();
    expect(classifyField(onlyInput('<input type="search" name="q" aria-label="Search">'))).toBeUndefined();
    expect(classifyField(onlyInput('<input type="text" aria-label="Street address">'))).toBeUndefined();
  });

  it('never classifies card fields as passwords, whatever their type', () => {
    expect(classifyField(onlyInput(
      '<input type="password" name="cardnumber" aria-label="Card number" autocomplete="cc-number">'))).toBeUndefined();
    expect(classifyField(onlyInput(
      '<input type="password" name="cvv" aria-label="CVV" autocomplete="cc-csc" maxlength="4">'))).toBeUndefined();
    expect(classifyField(onlyInput('<input type="password" name="password" aria-label="Password">'))?.kind)
      .toBe('password');
  });

  it('a search box with a password-like name stays a search box', () => {
    expect(classifyField(onlyInput(
      '<input type="search" name="passwordSearch" aria-label="Search help about passwords">'))).toBeUndefined();
  });

  it('scores one-time codes structurally but not phone fields', () => {
    expect(classifyField(onlyInput('<input type="text" maxlength="6" inputmode="numeric">'))?.kind).toBe('otp');
    expect(classifyField(onlyInput('<input type="tel" name="phone">'))).toBeUndefined();
    expect(classifyField(onlyInput(
      '<input type="text" maxlength="6" inputmode="numeric" autocomplete="one-time-code">'))?.kind).toBe('otp');
  });

  it('tells new and confirmation passwords apart from the current one', () => {
    expect(classifyField(onlyInput('<input type="password" aria-label="Password">'))?.kind).toBe('password');
    expect(classifyField(onlyInput('<input type="password" aria-label="New password">'))?.kind).toBe('newPassword');
    expect(classifyField(onlyInput('<input type="password" aria-label="Confirm password">'))?.kind).toBe('newPassword');
    expect(classifyField(onlyInput('<input type="password" aria-label="Passwort wiederholen">'))?.kind)
      .toBe('newPassword');
    expect(classifyField(onlyInput('<input type="password" aria-label="新しいパスワード">'))?.kind)
      .toBe('newPassword');
  });
});
