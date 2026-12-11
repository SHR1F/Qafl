// @vitest-environment jsdom

import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import {
  captureErrorSnapshot, watchLoginOutcome,
} from '../src/content/detect/submitOutcome';

beforeEach(() => {
  vi.useFakeTimers();
  vi.spyOn(HTMLElement.prototype, 'getBoundingClientRect').mockImplementation(function (this: HTMLElement) {
    return new DOMRect(0, 0, Number(this.dataset.w ?? 240), Number(this.dataset.h ?? 32));
  });
  document.body.innerHTML = `<form id="login">
    <input id="user" type="text" autocomplete="username" value="alice">
    <input id="pass" type="password" autocomplete="current-password" value="fixture-secret">
  </form>`;
});

afterEach(() => {
  vi.useRealTimers();
});

function startWatch(overrides: { getUrl?: () => string } = {}) {
  const form = document.querySelector<HTMLFormElement>('#login')!;
  const password = document.querySelector<HTMLInputElement>('#pass')!;
  const username = document.querySelector<HTMLInputElement>('#user')!;
  const outcomes: string[] = [];
  const watch = watchLoginOutcome({
    root: document,
    scope: form,
    password,
    fields: [username, password],
    snapshot: captureErrorSnapshot(document, [username, password], form),
    pollMs: 50,
    getUrl: overrides.getUrl,
    onSuccess: () => outcomes.push('success'),
    onFailure: () => outcomes.push('failure'),
  });
  return { form, password, username, outcomes, watch };
}

describe('login outcome watcher (1.5 s window)', () => {
  it('wrong password (alert appears): failure, decided within the window', async () => {
    const { form, outcomes } = startWatch();
    const alert = document.createElement('div');
    alert.setAttribute('role', 'alert');
    alert.textContent = 'Invalid username or password';
    form.append(alert);
    await vi.advanceTimersByTimeAsync(1500);
    expect(outcomes).toEqual(['failure']);
  });

  it('wrong password (aria-invalid on the password field): failure', async () => {
    const { password, outcomes } = startWatch();
    password.setAttribute('aria-invalid', 'true');
    await vi.advanceTimersByTimeAsync(1500);
    expect(outcomes).toEqual(['failure']);
  });

  it('wrong password (Arabic lexicon error text near the form): failure', async () => {
    const { form, outcomes } = startWatch();
    const note = document.createElement('p');
    note.textContent = 'كلمة المرور غير صحيحة';
    form.append(note);
    await vi.advanceTimersByTimeAsync(1500);
    expect(outcomes).toEqual(['failure']);
  });

  it('SPA success (form removed, no error): success', async () => {
    const { form, outcomes } = startWatch();
    form.remove();
    await vi.advanceTimersByTimeAsync(50);
    expect(outcomes).toEqual(['success']);
  });

  it('SPA success (password field hidden): success', async () => {
    const { password, outcomes } = startWatch();
    password.style.display = 'none';
    await vi.advanceTimersByTimeAsync(50);
    expect(outcomes).toEqual(['success']);
  });

  it('URL change without removal: success', async () => {
    let url = 'https://site.example/login';
    const { outcomes } = startWatch({ getUrl: () => url });
    url = 'https://site.example/home';
    await vi.advanceTimersByTimeAsync(50);
    expect(outcomes).toEqual(['success']);
  });

  it('no error visible after 1.5 s: success', async () => {
    const { outcomes } = startWatch();
    await vi.advanceTimersByTimeAsync(1500);
    expect(outcomes).toEqual(['success']);
  });

  it('a pre-existing alert that does not change is not a new error', async () => {
    const alert = document.createElement('div');
    alert.setAttribute('role', 'alert');
    alert.textContent = 'Scheduled maintenance this weekend';
    document.body.append(alert);
    const { form, outcomes } = startWatch();
    form.remove();
    await vi.advanceTimersByTimeAsync(50);
    expect(outcomes).toEqual(['success']);
  });

  it('wrong password inside a shadow root (alert in shadow DOM): failure', async () => {
    const host = document.createElement('div');
    document.body.append(host);
    const shadow = host.attachShadow({ mode: 'open' });
    shadow.innerHTML = '<form><input type="password" value="fixture-secret"></form>';
    const outcomes: string[] = [];
    const password = shadow.querySelector<HTMLInputElement>('input')!;
    const form = shadow.querySelector<HTMLFormElement>('form')!;
    watchLoginOutcome({
      root: document, scope: form, password, fields: [password],
      snapshot: captureErrorSnapshot(document, [password], form), pollMs: 50,
      onSuccess: () => outcomes.push('success'),
      onFailure: () => outcomes.push('failure'),
    });
    const alert = document.createElement('div');
    alert.setAttribute('role', 'alert');
    alert.textContent = 'Invalid password';
    shadow.append(alert);
    await vi.advanceTimersByTimeAsync(1500);
    expect(outcomes).toEqual(['failure']);
  });

  it('cancel stops all callbacks', async () => {
    const { form, outcomes, watch } = startWatch();
    watch.cancel();
    form.remove();
    await vi.advanceTimersByTimeAsync(2000);
    expect(outcomes).toEqual([]);
  });
});
