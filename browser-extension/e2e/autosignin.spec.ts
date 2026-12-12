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

import { expect, test } from './fixtures';
import { clickFieldIcon, pageState, pickMenuLogin, resetPageEvents, setAutoSignIn, siteUrl } from './helpers';

// "Sign in automatically": one pick on step one signs in, across two pages.
const HOST = 'accounts.qafl.test';
const HOME = { login: 'shefo.home@qafl.test', password: 'e2e-accounts-home-1' };

test.beforeEach(async ({ extContext }) => {
  await resetPageEvents(extContext);
  await setAutoSignIn(extContext, true);
});

test.afterEach(async ({ extContext }) => {
  await setAutoSignIn(extContext, false);
});

test('one pick on the identifier step fills, presses Next, fills the password and signs in', async ({ sitePage: page }) => {
  await page.goto(siteUrl(HOST, '/accounts-step1.html'));
  await clickFieldIcon(page, page.locator('#identifier'));
  await pickMenuLogin(page, HOME.login);
  // Step two is a new page; the sign-in lands on the welcome page.
  await page.waitForURL(/welcome\.html/, { timeout: 20_000 });
});

test('a wrong password is submitted once and never retried', async ({ sitePage: page }) => {
  // login.qafl.test has one saved login; this page rejects every password.
  await page.goto(siteUrl('login.qafl.test', '/auto-wrong.html'));
  await clickFieldIcon(page, page.locator('#username'));
  await pickMenuLogin(page, 'alice@qafl.test');
  await expect.poll(async () => (await pageState(page)).submits, { timeout: 10_000 }).toBe('1');
  await page.waitForTimeout(2500);
  expect((await pageState(page)).submits).toBe('1');
});

test('a CAPTCHA on the page: the login is filled but nothing is pressed', async ({ sitePage: page }) => {
  await page.goto(siteUrl('login.qafl.test', '/auto-captcha.html'));
  await clickFieldIcon(page, page.locator('#username'));
  await pickMenuLogin(page, 'alice@qafl.test');
  await expect.poll(() => page.locator('#password').inputValue()).toBe('e2e-login-password-1');
  await page.waitForTimeout(1500);
  expect((await pageState(page)).submits).toBe('0');
});
