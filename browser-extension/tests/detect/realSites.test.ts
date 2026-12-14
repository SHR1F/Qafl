// @vitest-environment jsdom

declare global {
  interface ImportMeta {
    glob<T>(pattern: string, options?: { query?: string; import?: string; eager?: boolean }): Record<string, T>;
  }
}

import { beforeEach, describe, expect, it, vi } from 'vitest';
import { planSubmit } from '../../src/content/autoSubmit';
import { shownAccount } from '../../src/content/detect/account';
import { collectMatching } from '../../src/content/detect/collect';
import { detectIntent, fieldsIn, scopeFor } from '../../src/content/detect/form';

// The first step of each site fixture (e2e/sites/real), as served before
// any script runs: which field is the account, what the step is, and which
// button "Sign in automatically" would press. The full flows, scripts and
// all, run in real Chromium in e2e/sites.spec.ts.
interface Case {
  file: string;
  anchor: string;
  intent: string;
  username?: string | null;
  password?: string | null;
  button?: string;
  /** Set to reveal hidden steps before checking (the second step drawn in place). */
  reveal?: string[];
  hide?: string[];
  account?: string;
}

const CASES: Case[] = [
  { file: 'google.html', anchor: '#identifierId', intent: 'identifierFirst', username: '#identifierId', button: '#identifierNext' },
  { file: 'google.html', anchor: '#passwd', intent: 'login', username: null, password: '#passwd', button: '#passwordNext',
    hide: ['#identifier-step'], reveal: ['#password-step'], account: 'bob.google@qafl.test' },
  { file: 'microsoft.html', anchor: '#i0116', intent: 'identifierFirst', username: '#i0116', button: '#idSIButton9' },
  { file: 'amazon.html', anchor: '#ap_email', intent: 'identifierFirst', username: '#ap_email', button: '#continue' },
  { file: 'amazon-password.html', anchor: '#ap_password', intent: 'login', password: '#ap_password', button: '#signInSubmit',
    account: 'bob.amazon@qafl.test' },
  { file: 'apple-frame.html', anchor: '#account_name_text_field', intent: 'identifierFirst', username: '#account_name_text_field', button: '#sign-in' },
  { file: 'github.html', anchor: '#password', intent: 'login', username: '#login_field', password: '#password' },
  { file: 'facebook.html', anchor: '#pass', intent: 'login', username: '#email', password: '#pass', button: '#u_0_5' },
  { file: 'linkedin.html', anchor: '#password', intent: 'login', username: '#username', password: '#password' },
  { file: 'netflix.html', anchor: '#id_password', intent: 'login', username: '#id_userLoginId', password: '#id_password', button: '#nf-submit' },
  { file: 'spotify.html', anchor: '#login-password', intent: 'login', username: '#login-username', password: '#login-password', button: '#login-button' },
  { file: 'paypal-login.html', anchor: '#email', intent: 'identifierFirst', username: '#email', button: '#btnNext' },
  { file: 'noon.html', anchor: '#emailInput', intent: 'identifierFirst', username: '#emailInput', button: '#noon-continue' },
  { file: 'jumia.html', anchor: '#input_password', intent: 'login', username: '#input_identifierValue', password: '#input_password', button: '#jm-submit' },
  { file: 'vodafone.html', anchor: '#password', intent: 'login', username: '#username', password: '#password', button: '#vf-submit' },
  { file: 'cib.html', anchor: '#userId', intent: 'identifierFirst', username: '#userId', button: '#cib-next' },
  { file: 'cib-password.html', anchor: '#cib-password', intent: 'login', password: '#cib-password', button: '#cib-login',
    account: '' },
  { file: 'nbe.html', anchor: '#nbe-pass', intent: 'login', username: '#nbe-user', password: '#nbe-pass' },
  { file: 'banquemisr.html', anchor: '#bm-user', intent: 'identifierFirst', username: '#bm-user', button: '#bm-go' },
  { file: 'qnb.html', anchor: '#qnb-pass', intent: 'login', username: '#qnb-user', password: '#qnb-pass' },
];

const pages = import.meta.glob<string>('../../e2e/sites/real/*.html', { query: '?raw', import: 'default', eager: true });

function load(file: string): void {
  const raw = (pages['../../e2e/sites/real/' + file] ?? '').replace(/<script[\s\S]*?<\/script>/g, '');
  document.documentElement.innerHTML = raw.replace(/^<!doctype html>/i, '');
}

beforeEach(() => {
  vi.restoreAllMocks();
  vi.spyOn(HTMLElement.prototype, 'getBoundingClientRect').mockImplementation(() => new DOMRect(0, 0, 240, 32));
});

describe('site fixtures: the first step as served', () => {
  for (const item of CASES) {
    it(`${item.file} ${item.anchor}`, () => {
      load(item.file);
      for (const selector of item.hide ?? []) document.querySelector<HTMLElement>(selector)!.hidden = true;
      for (const selector of item.reveal ?? []) document.querySelector<HTMLElement>(selector)!.hidden = false;
      if (item.account) {
        // What the page script prints on the second step.
        for (const element of collectMatching(document, '[data-email]')) element.setAttribute('data-email', item.account);
        for (const element of collectMatching(document, '#profileIdentifier, #claim')) element.textContent = item.account;
      }
      const anchor = document.querySelector<HTMLInputElement>(item.anchor)!;
      expect(anchor, item.anchor).toBeTruthy();
      const scope = scopeFor(anchor);
      const fields = fieldsIn(scope, anchor);
      expect(detectIntent(fields, scope)).toBe(item.intent);
      if (item.username !== undefined) {
        expect(fields.username ?? null).toBe(item.username ? document.querySelector(item.username) : null);
      }
      if (item.password !== undefined) {
        expect(fields.password ?? null).toBe(item.password ? document.querySelector(item.password) : null);
      }
      const filled = [fields.username, fields.password].filter((input): input is HTMLInputElement => !!input);
      const plan = planSubmit(scope, fields, filled);
      if (item.file === 'nbe.html') expect(plan.stop).toBe('captcha');
      else if (item.button) expect(plan.button).toBe(document.querySelector(item.button));
      else expect(plan.stop).toBeUndefined();
      if (item.account !== undefined) expect(shownAccount(scope, fields)).toBe(item.account);
    });
  }
});
