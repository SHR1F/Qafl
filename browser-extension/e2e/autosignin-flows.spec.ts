// Copyright (C) 2026 Qafl contributors
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program.  If not, see <http://www.gnu.org/licenses/>.

import { mkdirSync, writeFileSync } from 'node:fs';
import { resolve } from 'node:path';
import type { Frame, Locator, Page } from '@playwright/test';
import { expect, test } from './fixtures';
import {
  clickFieldIcon, fixtureUrl, pageState, pickMenuLogin, resetPageEvents, setAutoSignIn, totpCodesAround, vaultEntry,
} from './helpers';
import { e2eDir } from './state';

// "Sign in automatically", proven on the local fixture corpus in
// e2e/fixtures/autosignin: the person picks an account once, and Qafl does
// every later step (Continue, password, Sign in, one-time code) with no
// further input, never fills a hidden step early, never retries a password,
// stops at CAPTCHAs and passkey prompts, and never uses another account.

const ALICE = { login: 'alice@qafl.test', password: 'e2e-login-password-1' };
const WORK = { login: 'shefo.work@qafl.test' };
const HOME = { login: 'shefo.home@qafl.test' };
// How soon after a step becomes visible and usable its field must be filled.
const FILL_BUDGET_MS = 150;

const timings: { flow: string; fillMs: number }[] = [];

function recordTiming(flow: string, value: unknown): number {
  const fillMs = Number(value);
  expect(Number.isFinite(fillMs) && fillMs >= 0, `${flow}: the page measured the fill (got ${String(value)})`).toBe(true);
  timings.push({ flow, fillMs });
  console.log(`[fill-latency] ${flow}: ${fillMs} ms`);
  return fillMs;
}

test.beforeEach(async ({ extContext }) => {
  await resetPageEvents(extContext);
  await setAutoSignIn(extContext, true);
});

test.afterEach(async ({ extContext }) => {
  await setAutoSignIn(extContext, false);
  const worker = extContext.serviceWorkers()[0];
  await worker?.evaluate(async () => {
    const data = await chrome.storage.sync.get('settings');
    const settings = (data.settings ?? {}) as Record<string, unknown>;
    await chrome.storage.sync.set({ settings: { ...settings, autoSignInOffSites: [] } });
  });
});

test.afterAll(() => {
  if (!timings.length) return;
  const dir = resolve(e2eDir, 'test-results', 'screens');
  mkdirSync(dir, { recursive: true });
  writeFileSync(resolve(dir, 'autosignin-timings.json'), JSON.stringify(timings, null, 2) + '\n');
});

/** Pick `login` once from the field's Qafl menu: the only input the person gives. */
async function pickOnce(page: Page, field: Locator, login: string, frame: Page | Frame = page): Promise<void> {
  await clickFieldIcon(page, field, frame);
  await pickMenuLogin(page, login);
}

async function signedInAs(target: Page | Frame, login: string): Promise<Record<string, string>> {
  await expect.poll(async () => (await pageState(target)).signedIn, { timeout: 20_000 }).toBe(login);
  return pageState(target);
}

test.describe('auto sign-in fixture corpus', () => {
  test('1. same-page SPA with a 300 ms step animation', async ({ sitePage: page }) => {
    await page.goto(fixtureUrl('login.qafl.test', 'autosignin/01-spa-animated.html'));
    await pickOnce(page, page.locator('#email'), ALICE.login);
    const state = await signedInAs(page, ALICE.login);
    expect(state.earlyFill).toBe(false);
    expect(state.submits).toBe('1');
    expect(recordTiming('01 SPA animated', state.fillLatencyMs)).toBeLessThan(FILL_BUDGET_MS);
  });

  test('2. full navigation from the email page to a separate password page', async ({ sitePage: page }) => {
    await page.goto(fixtureUrl('accounts.qafl.test', 'autosignin/02-nav-email.html'));
    await pickOnce(page, page.locator('#email'), WORK.login);
    await page.waitForURL(/autosignin\/welcome\.html/, { timeout: 20_000 });
    const state = await signedInAs(page, WORK.login);
    // A new page: measured from the password page's own first script.
    recordTiming('02 full navigation (from page script start)', state.fillLatencyMs);
  });

  for (const mode of ['display', 'aria', 'offscreen'] as const) {
    test(`3. a hidden password field (${mode}) is never filled on the email step`, async ({ sitePage: page }) => {
      await page.goto(fixtureUrl('login.qafl.test', `autosignin/03-hidden-password.html?mode=${mode}`));
      await pickOnce(page, page.locator('#email'), ALICE.login);
      const state = await signedInAs(page, ALICE.login);
      expect(state.earlyFill).toBe(false);
      expect(recordTiming(`03 hidden password (${mode})`, state.fillLatencyMs)).toBeLessThan(FILL_BUDGET_MS);
    });
  }

  test('4. the password step renders 1.5 s later', async ({ sitePage: page }) => {
    await page.goto(fixtureUrl('login.qafl.test', 'autosignin/04-delayed-render.html'));
    await pickOnce(page, page.locator('#email'), ALICE.login);
    const state = await signedInAs(page, ALICE.login);
    expect(recordTiming('04 delayed render', state.fillLatencyMs)).toBeLessThan(FILL_BUDGET_MS);
  });

  for (const variant of [
    'en-next-signin', 'en-continue-login', 'ar-tali-dukhul', 'ar-mutabaa-dukhul', 'div-role-button', 'no-button-enter',
  ]) {
    test(`5. buttons: ${variant}`, async ({ sitePage: page }) => {
      await page.goto(fixtureUrl('login.qafl.test', `autosignin/05-buttons.html?variant=${variant}`));
      await pickOnce(page, page.locator('#email'), ALICE.login);
      await signedInAs(page, ALICE.login);
    });
  }

  test('6. sign-in inside a same-origin iframe', async ({ sitePage: page }) => {
    await page.goto(fixtureUrl('login.qafl.test', 'autosignin/06-iframe-host.html'));
    const frame = page.frameLocator('#login-frame');
    await expect(frame.locator('#email')).toBeVisible();
    const inner = page.frames().find(candidate => candidate.url().includes('06-iframe-login.html'));
    if (!inner) throw new Error('login frame missing');
    await pickOnce(page, inner.locator('#email'), ALICE.login, inner);
    await signedInAs(page, ALICE.login);
  });

  for (const shape of ['single', 'split'] as const) {
    test(`7. one-time code step (${shape})`, async ({ sitePage: page }) => {
      const secret = vaultEntry('login.qafl.test').totpSecret ?? '';
      await page.goto(fixtureUrl('login.qafl.test', `autosignin/07-otp-${shape}.html`));
      await pickOnce(page, page.locator('#email'), ALICE.login);
      const state = await signedInAs(page, ALICE.login);
      expect(totpCodesAround(secret)).toContain(state.otp);
    });
  }

  test('8. an account chip with "Not you?" and "Switch account" is never pressed', async ({ sitePage: page }) => {
    await page.goto(fixtureUrl('accounts.qafl.test', 'autosignin/08-not-you-chip.html'));
    await pickOnce(page, page.locator('#email'), HOME.login);
    const state = await signedInAs(page, HOME.login);
    expect(state.changedAccount).toBe('0');
  });

  test('9. a wrong password is submitted once, then Qafl stops', async ({ sitePage: page }) => {
    await page.goto(fixtureUrl('login.qafl.test', 'autosignin/09-wrong-password.html'));
    await pickOnce(page, page.locator('#email'), ALICE.login);
    await expect.poll(async () => (await pageState(page)).passwordSubmits, { timeout: 15_000 }).toBe('1');
    // The password step is drawn again with an error: nothing more happens.
    await page.waitForTimeout(3000);
    const state = await pageState(page);
    expect(state.identifierSubmits).toBe('1');
    expect(state.passwordSubmits).toBe('1');
    await expect(page.locator('#password')).toHaveValue('');
  });

  for (const mode of ['captcha', 'passkey'] as const) {
    test(`10. a ${mode} on the password step stops before Sign in`, async ({ sitePage: page }) => {
      await page.goto(fixtureUrl('login.qafl.test', `autosignin/10-stop-step.html?mode=${mode}`));
      await pickOnce(page, page.locator('#email'), ALICE.login);
      await expect.poll(async () => (await pageState(page)).identifierSubmits, { timeout: 15_000 }).toBe('1');
      await expect(page.locator('#password')).toBeVisible();
      await page.waitForTimeout(2500);
      expect((await pageState(page)).passwordSubmits).toBe('0');
    });
  }

  test('11. account B picked on step one is the only account used on step two', async ({ sitePage: page }) => {
    await page.goto(fixtureUrl('accounts.qafl.test', 'autosignin/01-spa-animated.html'));
    await pickOnce(page, page.locator('#email'), HOME.login);
    const state = await signedInAs(page, HOME.login);
    expect(state.submits).toBe('1');
  });

  test('11. a step two that names another account is never filled', async ({ sitePage: page }) => {
    await page.goto(fixtureUrl('accounts.qafl.test', `autosignin/11-other-account.html?shown=${WORK.login}`));
    await pickOnce(page, page.locator('#email'), HOME.login);
    await expect(page.locator('#password')).toBeVisible({ timeout: 15_000 });
    await page.waitForTimeout(2500);
    const state = await pageState(page);
    expect(state.passwordFilled).toBe('0');
    expect(state.passwordSubmits).toBe('0');
  });
});

test.describe('auto sign-in respects the off switches', () => {
  test('an item marked "never submit" fills the account and presses nothing', async ({ sitePage: page }) => {
    await page.goto(fixtureUrl('skip.qafl.test', 'autosignin/01-spa-animated.html'));
    await pickOnce(page, page.locator('#email'), 'manual@qafl.test');
    await expect(page.locator('#email')).toHaveValue('manual@qafl.test');
    await page.waitForTimeout(2000);
    await expect(page.locator('#step-email')).toHaveClass(/active/);
    expect((await pageState(page)).submits).toBe('0');
  });

  test('a site on the "fill only" list fills the account and presses nothing', async ({ extContext, sitePage: page }) => {
    const worker = extContext.serviceWorkers()[0];
    await worker.evaluate(async () => {
      const data = await chrome.storage.sync.get('settings');
      const settings = (data.settings ?? {}) as Record<string, unknown>;
      await chrome.storage.sync.set({ settings: { ...settings, autoSignInOffSites: ['login.qafl.test'] } });
    });
    await page.goto(fixtureUrl('login.qafl.test', 'autosignin/01-spa-animated.html'));
    await pickOnce(page, page.locator('#email'), ALICE.login);
    await expect(page.locator('#email')).toHaveValue(ALICE.login);
    await page.waitForTimeout(2000);
    await expect(page.locator('#step-email')).toHaveClass(/active/);
  });
});
