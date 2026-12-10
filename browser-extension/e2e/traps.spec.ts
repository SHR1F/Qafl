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
  clickBadge, clickMenuEntry, expectBadgeHidden, expectBadgeVisible, siteUrl, vaultEntry,
} from './helpers';

const LOGIN_HOST = 'login.qafl.test';

test('traps: no badge on search, newsletter or coupon fields and the honeypot is never filled', async ({ sitePage: page }) => {
  const entry = vaultEntry(LOGIN_HOST);
  await page.goto(siteUrl(LOGIN_HOST, '/traps.html'));

  // Start from a real badge so each trap assertion observes it disappear.
  await page.locator('#username').click();
  await expectBadgeVisible(page);

  for (const selector of ['#search', '#newsletter', '#coupon']) {
    await page.locator(selector).click();
    await expectBadgeHidden(page);
    await page.locator('#username').click();
    await expectBadgeVisible(page);
  }

  await clickBadge(page, page.locator('#username'));
  await clickMenuEntry(page, entry.login);
  await expect.poll(() => page.locator('#username').inputValue()).toBe(entry.login);
  await expect.poll(() => page.locator('#password').inputValue()).toBe(entry.password);
  expect(await page.locator('#honeypot').inputValue()).toBe('');
  expect(await page.locator('#honeypot-text').inputValue()).toBe('');
  expect(await page.locator('#search').inputValue()).toBe('');
  expect(await page.locator('#newsletter').inputValue()).toBe('');
  expect(await page.locator('#coupon').inputValue()).toBe('');
});
