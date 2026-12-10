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
  clickBadge, clickMenuEntry, expectBadgeVisible, hostLog, menuText, siteUrl, totpCodesAround, vaultEntry,
} from './helpers';

const LOGIN_HOST = 'login.qafl.test';

test('plain login: badge opens the menu and fills both fields', async ({ sitePage: page }) => {
  const entry = vaultEntry(LOGIN_HOST);
  await page.goto(siteUrl(LOGIN_HOST, '/login.html'));
  await page.locator('#username').click();
  await expectBadgeVisible(page);
  await clickBadge(page, page.locator('#username'));
  expect(await menuText(page)).toContain(entry.login);
  await clickMenuEntry(page, entry.login);
  await expect.poll(() => page.locator('#username').inputValue()).toBe(entry.login);
  await expect.poll(() => page.locator('#password').inputValue()).toBe(entry.password);
});

test('two-step login: step 1 fills the username, step 2 fills the password', async ({ sitePage: page }) => {
  const entry = vaultEntry(LOGIN_HOST);
  await page.goto(siteUrl(LOGIN_HOST, '/two-step.html'));
  await page.locator('#email').click();
  await expectBadgeVisible(page);
  await clickBadge(page, page.locator('#email'));
  await clickMenuEntry(page, entry.login);
  await expect.poll(() => page.locator('#email').inputValue()).toBe(entry.login);

  await page.locator('#continue').click();
  await page.locator('#password').click();
  await expectBadgeVisible(page);
  await clickBadge(page, page.locator('#password'));
  await clickMenuEntry(page, entry.login);
  await expect.poll(() => page.locator('#password').inputValue()).toBe(entry.password);
  expect(await page.locator('#email').inputValue()).toBe(entry.login);
});

test('split code boxes: badge on the last box opens the menu and fills one digit per box', async ({ sitePage: page }) => {
  const entry = vaultEntry(LOGIN_HOST);
  if (!entry.totpSecret) throw new Error('login fixture must carry a TOTP secret');
  await page.goto(siteUrl(LOGIN_HOST, '/otp.html'));
  await page.locator('#otp-1').click();
  await expectBadgeVisible(page);
  // The badge anchors to the last box of the group; clicking it must open.
  await clickBadge(page, page.locator('#otp-1'), { anchor: page.locator('#otp-6') });
  await clickMenuEntry(page, entry.login);
  await expect.poll(() => hostLog().some(log => log.action === 'get-totp' && log.uuid === entry.uuid)).toBe(true);
  const boxes = page.locator('.otp-box');
  const values = () => boxes.evaluateAll(elements =>
    elements.map(element => (element as HTMLInputElement).value));
  await expect.poll(async () => {
    const current = await values();
    const code = current.every(value => /^[0-9]$/.test(value)) ? current.join('') : '';
    return totpCodesAround(entry.totpSecret!).includes(code);
  }).toBe(true);
  expect(await values()).toHaveLength(6);
});

test('sign-up: badge on a new-password field offers generation, not a saved login', async ({ sitePage: page }) => {
  const entry = vaultEntry(LOGIN_HOST);
  await page.goto(siteUrl(LOGIN_HOST, '/signup.html'));
  await page.locator('#new-password').click();
  await expectBadgeVisible(page);
  await clickBadge(page, page.locator('#new-password'));
  const text = await menuText(page);
  expect(text).toContain('Generate strong password');
  expect(text).not.toContain(entry.login);
});
