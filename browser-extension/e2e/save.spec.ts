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
import {
  axButtonVisible, clickAxButton, hostLog, hostLogText, siteUrl, vaultEntry, waitForHostLog,
} from './helpers';

const LOGIN_HOST = 'login.qafl.test';
// Distinct credentials per test: the shared fake host remembers saved
// logins, and resubmitting an already-saved pair correctly offers no draft.
const NEW_USERNAME = 'new-user@qafl.test';
const NEW_PASSWORD = 'e2e-new-password-1';
const NAV_USERNAME = 'nav-user@qafl.test';
const NAV_PASSWORD = 'e2e-nav-password-1';
const WRONG_USERNAME = 'wrong-user@qafl.test';
const WRONG_PASSWORD = 'e2e-wrong-password-1';

async function typeCredentials(
  page: import('@playwright/test').Page, username: string, password: string,
): Promise<void> {
  await page.locator('#username').click();
  await page.keyboard.type(username);
  await page.locator('#password').click();
  await page.keyboard.type(password);
}

test('save prompt: wrong password shows no prompt and sends no set-login', async ({ sitePage: page }) => {
  await page.goto(siteUrl(LOGIN_HOST, '/wrong.html'));
  await typeCredentials(page, WRONG_USERNAME, WRONG_PASSWORD);
  await page.locator('#sign-in').click();
  await expect(page.locator('#error')).toContainText('Invalid credentials');
  await expect(page.locator('#wrong-form')).toBeVisible();
  // The submit lookup reaches the fake desktop; the held draft is then
  // dropped because the new alert appeared, so no card and no set-login.
  await waitForHostLog(log => log.action === 'get-logins' && log.url === siteUrl(LOGIN_HOST, '/wrong.html'));
  expect(await axButtonVisible(page, 'Save login')).toBe(false);
  expect(await axButtonVisible(page, 'Update password')).toBe(false);
  expect(hostLog().some(log => log.action === 'set-login')).toBe(false);
});

test('save prompt: SPA success prompts and Save sends set-login with url and username', async ({ sitePage: page }) => {
  await page.goto(siteUrl(LOGIN_HOST, '/spa.html'));
  await typeCredentials(page, NEW_USERNAME, NEW_PASSWORD);
  await page.locator('#sign-in').click();
  await expect(page.locator('#done')).toBeVisible();
  await expect.poll(() => axButtonVisible(page, 'Save login'), { timeout: 10_000 }).toBe(true);
  await clickAxButton(page, 'Save login');
  await waitForHostLog(log => log.action === 'set-login'
    && log.url === siteUrl(LOGIN_HOST, '/spa.html') && log.login === NEW_USERNAME);
  const text = hostLogText();
  expect(text).not.toContain(NEW_PASSWORD);
  expect(text).not.toContain(vaultEntry(LOGIN_HOST).password);
});

test('save prompt: navigation success prompts on the next page', async ({ sitePage: page }) => {
  await page.goto(siteUrl(LOGIN_HOST, '/login.html'));
  await typeCredentials(page, NAV_USERNAME, NAV_PASSWORD);
  await Promise.all([
    page.waitForURL('**/welcome.html'),
    page.locator('#sign-in').click(),
  ]);
  await expect(page.locator('#welcome')).toBeVisible();
  await expect.poll(() => axButtonVisible(page, 'Save login'), { timeout: 10_000 }).toBe(true);
  await clickAxButton(page, 'Save login');
  await waitForHostLog(log => log.action === 'set-login'
    && log.url === siteUrl(LOGIN_HOST, '/login.html') && log.login === NAV_USERNAME);
});
