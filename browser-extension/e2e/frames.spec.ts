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
  clickBadge, clickMenuEntry, expectBadgeVisible, expectNoMenuFrame, hostLog, menuFrame, menuText, siteUrl, vaultEntry,
} from './helpers';

const LOGIN_HOST = 'login.qafl.test';
const SHOP_HOST = 'shop.qafl.test';
const IDP_HOST = 'idp.qafl-auth.test';

test('same-origin iframe: fills without a confirmation prompt', async ({ sitePage: page }) => {
  const entry = vaultEntry(LOGIN_HOST);
  await page.goto(siteUrl(LOGIN_HOST, '/iframe-same.html'));
  const frame = page.frameLocator('#frame');
  await frame.locator('#username').click();
  await clickBadge(page, frame.locator('#username'), { frameElement: page.locator('#frame') });
  const text = await menuText(page);
  expect(text).toContain(entry.login);
  expect(text).not.toContain('inside');
  await clickMenuEntry(page, entry.login);
  await expect.poll(() => frame.locator('#username').inputValue()).toBe(entry.login);
  await expect.poll(() => frame.locator('#password').inputValue()).toBe(entry.password);
});

test('cross-origin iframe: confirmation names both origins, Cancel fills nothing', async ({ sitePage: page }) => {
  const entry = vaultEntry(IDP_HOST);
  await page.goto(siteUrl(SHOP_HOST, '/iframe-cross.html'));
  const frame = page.frameLocator('#frame');
  await frame.locator('#username').click();
  await clickBadge(page, frame.locator('#username'), { frameElement: page.locator('#frame') });
  const menu = await menuFrame(page);
  const text = await menu.locator('body').innerText();
  expect(text).toContain('https://' + IDP_HOST);
  expect(text).toContain('inside https://' + SHOP_HOST);
  expect(text).toContain('This sign-in form is from');
  expect(text).not.toContain(entry.login);
  await menu.getByRole('button', { name: 'Cancel', exact: true }).click();
  await expectNoMenuFrame(page);
  expect(await frame.locator('#username').inputValue()).toBe('');
  expect(await frame.locator('#password').inputValue()).toBe('');
});

test('cross-origin iframe: Fill lists the frame login and looks up only its origin', async ({ sitePage: page }) => {
  const entry = vaultEntry(IDP_HOST);
  await page.goto(siteUrl(SHOP_HOST, '/iframe-cross.html'));
  const frame = page.frameLocator('#frame');
  await frame.locator('#username').click();
  await expectBadgeVisible(page.frames().find(candidate => candidate.url().includes(IDP_HOST))!);
  await clickBadge(page, frame.locator('#username'), { frameElement: page.locator('#frame') });
  const menu = await menuFrame(page);
  await menu.getByRole('button', { name: 'Fill', exact: true }).click();
  await expect.poll(() => menu.locator('body').innerText()).toContain(entry.login);
  await clickMenuEntry(page, entry.login);
  await expect.poll(() => frame.locator('#username').inputValue()).toBe(entry.login);
  await expect.poll(() => frame.locator('#password').inputValue()).toBe(entry.password);
  const lookups = hostLog().filter(log => log.action === 'get-logins');
  expect(lookups.length).toBeGreaterThan(0);
  expect(lookups.every(log => log.url?.startsWith('https://' + IDP_HOST))).toBe(true);
  expect(lookups.some(log => log.url?.startsWith('https://' + SHOP_HOST))).toBe(false);
});
