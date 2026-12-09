// @vitest-environment jsdom

import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import type { SaveDraft } from '../src/shared/messages';
import {
  LoginOutcomeTracker, captureErrorSnapshot,
} from '../src/content/detect/submitOutcome';

const draft: SaveDraft = { token: 'draft-token', title: 'site.example', username: 'alice', password: 'fresh-fixture' };

beforeEach(() => {
  vi.useFakeTimers();
  vi.spyOn(HTMLElement.prototype, 'getBoundingClientRect').mockImplementation(function (this: HTMLElement) {
    return new DOMRect(0, 0, Number(this.dataset.w ?? 240), Number(this.dataset.h ?? 32));
  });
  document.body.innerHTML = `<form id="login">
    <input id="user" type="text" autocomplete="username" value="alice">
    <input id="pass" type="password" autocomplete="current-password" value="fresh-fixture">
  </form>`;
});

afterEach(() => {
  vi.useRealTimers();
});

function startTracker() {
  const form = document.querySelector<HTMLFormElement>('#login')!;
  const password = document.querySelector<HTMLInputElement>('#pass')!;
  const username = document.querySelector<HTMLInputElement>('#user')!;
  const shown: SaveDraft[] = [];
  const dismissed: SaveDraft[] = [];
  const tracker = new LoginOutcomeTracker({
    root: document,
    scope: form,
    password,
    fields: [username, password],
    snapshot: captureErrorSnapshot(document, [username, password]),
    timeoutMs: 5000,
    pollMs: 50,
    canShow: () => true,
    show: value => shown.push(value),
    dismiss: value => dismissed.push(value),
  });
  tracker.begin();
  return { form, password, username, tracker, shown, dismissed };
}

describe('offer to save only after a successful login', () => {
  it('wrong password (form stays, alert appears): no prompt, draft dropped', async () => {
    const { tracker, shown, dismissed } = startTracker();
    tracker.setDraft(draft);
    const alert = document.createElement('div');
    alert.setAttribute('role', 'alert');
    alert.textContent = 'Invalid username or password';
    document.querySelector('#login')!.append(alert);
    await vi.advanceTimersByTimeAsync(5000);
    expect(shown).toEqual([]);
    expect(dismissed).toEqual([draft]);
    expect(tracker.pending).toBe(false);
  });

  it('wrong password (aria-invalid on the password field): no prompt, draft dropped', async () => {
    const { password, tracker, shown, dismissed } = startTracker();
    tracker.setDraft(draft);
    password.setAttribute('aria-invalid', 'true');
    await vi.advanceTimersByTimeAsync(5000);
    expect(shown).toEqual([]);
    expect(dismissed).toEqual([draft]);
  });

  it('single-page app success (form removed, no alert): prompt shown', async () => {
    const { form, tracker, shown, dismissed } = startTracker();
    tracker.setDraft(draft);
    form.remove();
    await vi.advanceTimersByTimeAsync(50);
    expect(shown).toEqual([draft]);
    expect(dismissed).toEqual([]);
    expect(tracker.pending).toBe(false);
  });

  it('single-page app success (password field hidden): prompt shown', async () => {
    const { password, tracker, shown, dismissed } = startTracker();
    tracker.setDraft(draft);
    password.style.display = 'none';
    await vi.advanceTimersByTimeAsync(50);
    expect(shown).toEqual([draft]);
    expect(dismissed).toEqual([]);
  });

  it('success signal before the draft arrives still shows it once, with no new error', async () => {
    const { form, tracker, shown, dismissed } = startTracker();
    form.remove();
    await vi.advanceTimersByTimeAsync(50);
    expect(shown).toEqual([]);
    tracker.setDraft(draft);
    expect(shown).toEqual([draft]);
    expect(dismissed).toEqual([]);
  });

  it('form removed together with an error: no prompt, draft dropped', async () => {
    const { form, tracker, shown, dismissed } = startTracker();
    tracker.setDraft(draft);
    const alert = document.createElement('div');
    alert.setAttribute('aria-live', 'assertive');
    alert.textContent = 'Something went wrong';
    document.body.append(alert);
    form.remove();
    await vi.advanceTimersByTimeAsync(5000);
    expect(shown).toEqual([]);
    expect(dismissed).toEqual([draft]);
  });

  it('form still there with no error after 5s: no prompt, draft dropped', async () => {
    const { tracker, shown, dismissed } = startTracker();
    tracker.setDraft(draft);
    await vi.advanceTimersByTimeAsync(5000);
    expect(shown).toEqual([]);
    expect(dismissed).toEqual([draft]);
  });

  it('a pre-existing alert that does not change is not a new error', async () => {
    const alert = document.createElement('div');
    alert.setAttribute('role', 'alert');
    alert.textContent = 'Scheduled maintenance this weekend';
    document.body.append(alert);
    const { form, tracker, shown, dismissed } = startTracker();
    tracker.setDraft(draft);
    form.remove();
    await vi.advanceTimersByTimeAsync(50);
    expect(shown).toEqual([draft]);
    expect(dismissed).toEqual([]);
  });

  it('wrong password inside a shadow root (alert in shadow DOM): draft dropped', async () => {
    const host = document.createElement('div');
    document.body.append(host);
    const shadow = host.attachShadow({ mode: 'open' });
    shadow.innerHTML = '<form><input type="password" value="fresh-fixture"></form>';
    const password = shadow.querySelector<HTMLInputElement>('input')!;
    const form = shadow.querySelector<HTMLFormElement>('form')!;
    const shown: SaveDraft[] = [];
    const dismissed: SaveDraft[] = [];
    const tracker = new LoginOutcomeTracker({
      root: document, scope: form, password, fields: [password],
      snapshot: captureErrorSnapshot(document, [password]),
      timeoutMs: 5000, pollMs: 50,
      canShow: () => true,
      show: value => shown.push(value),
      dismiss: value => dismissed.push(value),
    });
    tracker.begin();
    tracker.setDraft(draft);
    const alert = document.createElement('div');
    alert.setAttribute('role', 'alert');
    alert.textContent = 'Invalid password';
    shadow.append(alert);
    await vi.advanceTimersByTimeAsync(5000);
    expect(shown).toEqual([]);
    expect(dismissed).toEqual([draft]);
  });

  it('canShow is rechecked at show time (save turned off meanwhile drops the draft)', async () => {
    const form = document.querySelector<HTMLFormElement>('#login')!;
    const password = document.querySelector<HTMLInputElement>('#pass')!;
    const shown: SaveDraft[] = [];
    const dismissed: SaveDraft[] = [];
    let saveEnabled = true;
    const tracker = new LoginOutcomeTracker({
      root: document, scope: form, password, fields: [password],
      snapshot: captureErrorSnapshot(document, [password]),
      timeoutMs: 5000, pollMs: 50,
      canShow: () => saveEnabled,
      show: value => shown.push(value),
      dismiss: value => dismissed.push(value),
    });
    tracker.begin();
    tracker.setDraft(draft);
    saveEnabled = false;
    form.remove();
    await vi.advanceTimersByTimeAsync(50);
    expect(shown).toEqual([]);
    expect(dismissed).toEqual([draft]);
  });
});
