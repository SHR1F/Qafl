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
import { clickFieldIcon, menuFrame, pickMenuLogin, resetPageEvents, siteUrl, waitForPageEvent } from './helpers';

// A site with two saved accounts and a two-step sign-in whose password step
// is a new page: the account typed on step one must be the only one offered.
const HOST = 'accounts.qafl.test';
const WORK = { login: 'shefo.work@qafl.test', password: 'e2e-accounts-work-1' };
const HOME = { login: 'shefo.home@qafl.test', password: 'e2e-accounts-home-1' };

test.beforeEach(async ({ extContext }) => {
  await resetPageEvents(extContext);
});

async function typeOnStepOne(page: import('@playwright/test').Page, account: string, query = ''): Promise<void> {
  await page.goto(siteUrl(HOST, '/accounts-step1.html' + query));
  await page.locator('#identifier').click();
  await page.keyboard.type(account);
  await page.locator('#next').click();
  await page.waitForURL(/accounts-step2\.html/);
}

test('two accounts: the password step offers only the account typed on step one', async ({ sitePage: page, extContext }) => {
  await typeOnStepOne(page, HOME.login);
  await waitForPageEvent(extContext, 'fieldsDetected', event => event.intent === 'login');
  await clickFieldIcon(page, page.locator('#password'));
  const menu = await menuFrame(page);
  await expect(menu.locator('.entry-row')).toHaveCount(1);
  await expect(menu.locator('.entry-row').first()).toContainText(HOME.login);
  await expect(menu.locator('.account-for')).toContainText(HOME.login);
  await expect(menu.locator('.others-row')).toBeVisible();
  await pickMenuLogin(page, HOME.login);
  await expect.poll(() => page.locator('#password').inputValue()).toBe(HOME.password);
});

test('an account with no saved login: says so, offers no other account first, fills nothing', async ({ sitePage: page, extContext }) => {
  await typeOnStepOne(page, 'new.person@qafl.test');
  await waitForPageEvent(extContext, 'fieldsDetected', event => event.intent === 'login');
  await clickFieldIcon(page, page.locator('#password'));
  const menu = await menuFrame(page);
  await expect(menu.locator('.account-none')).toContainText('No saved password for new.person@qafl.test');
  await expect(menu.locator('.entry-row')).toHaveCount(0);
  await page.keyboard.press('ArrowDown');
  await page.keyboard.press('Enter');
  await page.waitForTimeout(500);
  expect(await page.locator('#password').inputValue()).toBe('');
});

test('the page beats the session: the account the page prints is the one offered', async ({ sitePage: page, extContext }) => {
  // Typed WORK, but the provider switched to HOME on the next page.
  await page.goto(siteUrl(HOST, '/accounts-step1.html'));
  await page.locator('#identifier').click();
  await page.keyboard.type(WORK.login);
  await page.locator('#next').click();
  await waitForPageEvent(extContext, 'identifierEntered', event => event.username === WORK.login);
  await page.goto(siteUrl(HOST, '/accounts-step2.html?identifier=' + encodeURIComponent(WORK.login)
    + '&shown=' + encodeURIComponent(HOME.login)));
  await waitForPageEvent(extContext, 'fieldsDetected', event => event.intent === 'login');
  await clickFieldIcon(page, page.locator('#password'));
  const menu = await menuFrame(page);
  await expect(menu.locator('.entry-row')).toHaveCount(1);
  await expect(menu.locator('.entry-row').first()).toContainText(HOME.login);
});
