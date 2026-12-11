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
  capturedPageEvents, resetPageEvents, sendFillToTab, siteUrl, vaultEntry, waitForPageEvent,
} from './helpers';

const LOGIN_HOST = 'login.qafl.test';

test.beforeEach(async ({ extContext }) => {
  await resetPageEvents(extContext);
});

test('traps page: only the real login is detected and filled; search/newsletter/coupon stay untouched', async ({ sitePage: page, extContext }) => {
  const entry = vaultEntry(LOGIN_HOST);
  await page.goto(siteUrl(LOGIN_HOST, '/traps.html'));
  await waitForPageEvent(extContext, 'fieldsDetected', event =>
    event.intent === 'login' && (event.kinds ?? []).includes('password'));
  const events = await capturedPageEvents(extContext);
  // No detection event may claim the trap forms as login fields.
  expect(events.filter(event => event.type === 'fieldsDetected')
    .every(event => event.intent === 'login')).toBe(true);

  await page.locator('#username').click();
  const delivered = await sendFillToTab(extContext, LOGIN_HOST, {
    type: 'fill', uuid: entry.uuid, username: entry.login, password: entry.password,
  });
  expect(delivered).toBe(true);
  await expect.poll(() => page.locator('#username').inputValue()).toBe(entry.login);
  await expect.poll(() => page.locator('#password').inputValue()).toBe(entry.password);
  expect(await page.locator('#search').inputValue()).toBe('');
  expect(await page.locator('#newsletter').inputValue()).toBe('');
  expect(await page.locator('#coupon').inputValue()).toBe('');
});
