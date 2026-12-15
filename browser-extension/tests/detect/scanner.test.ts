// @vitest-environment jsdom

import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import { PageScanner } from '../../src/content/detect/scanner';
import type { ScanSnapshot } from '../../src/content/detect/scanner';
import { shownAccount } from '../../src/content/detect/account';

beforeEach(() => {
  vi.restoreAllMocks();
  vi.spyOn(HTMLElement.prototype, 'getBoundingClientRect').mockImplementation(function (this: HTMLElement) {
    return new DOMRect(0, 0, Number(this.dataset.w ?? 240), Number(this.dataset.h ?? 32));
  });
});

afterEach(() => {
  document.body.innerHTML = '';
});

function manualScanner(onScan: (snapshot: ScanSnapshot) => void) {
  const pending: Array<() => void> = [];
  const scanner = new PageScanner(document, onScan, {
    scheduleIdle: callback => {
      pending.push(callback);
    },
  });
  return { scanner, pending };
}

async function tick(): Promise<void> {
  await new Promise(resolve => setTimeout(resolve, 0));
  await Promise.resolve();
}

describe('page scanner', () => {
  it('initial scan reports the login intent and kinds', () => {
    document.body.innerHTML = `<form>
      <label for="u">Username</label><input id="u" type="text" autocomplete="username">
      <label for="p">Password</label><input id="p" type="password" autocomplete="current-password">
      <button type="submit">Sign in</button></form>`;
    const seen: ScanSnapshot[] = [];
    const { scanner } = manualScanner(snapshot => seen.push(snapshot));
    scanner.start();
    expect(seen).toHaveLength(1);
    expect(seen[0].intent).toBe('login');
    expect(seen[0].kinds).toEqual(['username', 'password']);
    expect(seen[0].fields.map(field => field.input.id)).toEqual(['u', 'p']);
    scanner.stop();
  });

  it('a dynamically inserted password field changes identifierFirst to login in one batch', async () => {
    document.body.innerHTML = `<div role="form">
      <label for="e">Email</label><input id="e" type="email" autocomplete="email">
      <button type="button">Continue</button></div>`;
    const seen: ScanSnapshot[] = [];
    const { scanner, pending } = manualScanner(snapshot => seen.push(snapshot));
    scanner.start();
    expect(seen.at(-1)?.intent).toBe('identifierFirst');

    const password = document.createElement('input');
    password.id = 'p';
    password.type = 'password';
    password.setAttribute('autocomplete', 'current-password');
    password.setAttribute('aria-label', 'Password');
    document.querySelector('[role="form"]')!.append(password);
    await tick();
    expect(pending.length).toBeGreaterThan(0);
    for (const callback of pending.splice(0)) callback();
    expect(seen.at(-1)?.intent).toBe('login');
    expect(seen.at(-1)?.kinds).toContain('password');
    scanner.stop();
  });

  it('finds fields inside open shadow roots', () => {
    const host = document.createElement('div');
    document.body.append(host);
    const root = host.attachShadow({ mode: 'open' });
    root.innerHTML = '<form><input type="text" autocomplete="username">'
      + '<input type="password" autocomplete="current-password"></form>';
    const seen: ScanSnapshot[] = [];
    const { scanner } = manualScanner(snapshot => seen.push(snapshot));
    scanner.start();
    expect(seen.at(-1)?.intent).toBe('login');
    expect(seen.at(-1)?.fields).toHaveLength(2);
    scanner.stop();
  });

  it('ignores search-only pages', () => {
    document.body.innerHTML = '<form action="/search"><input type="search" name="q" aria-label="Search">'
      + '<button type="submit">Search</button></form>';
    const seen: ScanSnapshot[] = [];
    const { scanner } = manualScanner(snapshot => seen.push(snapshot));
    scanner.start();
    expect(seen.at(-1)?.intent).toBe('ignore');
    expect(seen.at(-1)?.fields).toEqual([]);
    scanner.stop();
  });

  it('batches stay under 4 ms on a 2,000-node page (median of 9)', async () => {
    const filler = Array.from({ length: 2000 }, (_, index) =>
      `<div data-n="${index}"><span>filler ${index}</span><p>text ${index}</p></div>`).join('');
    document.body.innerHTML = `${filler}<form>
      <label for="u">Username</label><input id="u" type="text" autocomplete="username">
      <label for="p">Password</label><input id="p" type="password" autocomplete="current-password">
      <button type="submit">Sign in</button></form>`;
    expect(document.querySelectorAll('div, span, p').length).toBeGreaterThanOrEqual(2000);
    const { scanner, pending } = manualScanner(() => {});
    scanner.start();
    const user = document.querySelector<HTMLInputElement>('#u')!;
    const durations: number[] = [];
    for (let run = 0; run < 9; run++) {
      // Touch the form scope only; the other 2,000 nodes must not be rescanned.
      user.setAttribute('data-probe', String(run));
      await tick();
      const callbacks = pending.splice(0);
      expect(callbacks.length, `run ${run} scheduled a batch`).toBeGreaterThan(0);
      for (const callback of callbacks) callback();
      durations.push(scanner.lastBatchMs);
    }
    durations.sort((a, b) => a - b);
    const median = durations[4];
    expect(median, `median batch ${median.toFixed(2)} ms, runs ${durations.map(d => d.toFixed(2)).join(', ')}`)
      .toBeLessThan(4);
    scanner.stop();
  });

  it('the callback sees its own scan: the account printed on step two is read from the new step', async () => {
    document.body.innerHTML = `<main>
      <form id="email-form"><label for="email">Email</label>
        <input id="email" type="email" autocomplete="username"><button type="submit">Next</button></form>
      <form id="password-form" hidden><div class="account-chip" id="chip"></div>
        <label for="password">Password</label>
        <input id="password" type="password" autocomplete="current-password">
        <button type="submit">Sign in</button></form></main>`;
    const accounts: string[] = [];
    let scanner!: PageScanner;
    const harness = manualScanner(() => {
      // As the content script does: read the scanner's current snapshot.
      let account = '';
      for (const scope of scanner.snapshot?.scopes ?? []) {
        if (scope.intent === 'login') account ||= shownAccount(scope.scope, scope.fields);
      }
      accounts.push(account);
    });
    scanner = harness.scanner;
    scanner.start();
    const chip = document.getElementById('chip')!;
    chip.textContent = 'shefo.work@qafl.test';
    chip.setAttribute('data-email', 'shefo.work@qafl.test');
    document.getElementById('email-form')!.hidden = true;
    document.getElementById('password-form')!.hidden = false;
    await tick();
    while (harness.pending.length) harness.pending.shift()!();
    expect(accounts.at(-1)).toBe('shefo.work@qafl.test');
    scanner.stop();
  });
});
