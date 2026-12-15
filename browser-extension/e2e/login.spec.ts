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
import { readState } from './state';
import {
  resetPageEvents, sendFillToTab, siteUrl, totpCodesAround, vaultEntry, waitForPageEvent,
} from './helpers';

const LOGIN_HOST = 'login.qafl.test';
const GENERATED = 'G2e-Generated-42x';

test.beforeEach(async ({ extContext }) => {
  await resetPageEvents(extContext);
});

test('login fill: detection reports the intent, then a fill fills both fields', async ({ sitePage: page, extContext: context }) => {
  const entry = vaultEntry(LOGIN_HOST);
  await page.goto(siteUrl(LOGIN_HOST, '/login.html'));
  await waitForPageEvent(context, 'fieldsDetected', event => event.intent === 'login');
  // A page click is the user gesture; the fill event then arrives from the
  // background exactly as after a popup/menu choice.
  await page.locator('#username').click();
  const delivered = await sendFillToTab(context, LOGIN_HOST, {
    type: 'fill', uuid: entry.uuid, username: entry.login, password: entry.password,
  });
  expect(delivered).toBe(true);
  await expect.poll(() => page.locator('#username').inputValue()).toBe(entry.login);
  await expect.poll(() => page.locator('#password').inputValue()).toBe(entry.password);
});

test('two-step login: identifierEntered on step 1, password fill on step 2', async ({ sitePage: page, extContext: context }) => {
  const entry = vaultEntry(LOGIN_HOST);
  await page.goto(siteUrl(LOGIN_HOST, '/two-step.html'));
  await waitForPageEvent(context, 'fieldsDetected', event => event.intent === 'identifierFirst');
  await page.locator('#email').click();
  await page.keyboard.type(entry.login);
  await page.locator('#continue').click();
  await waitForPageEvent(context, 'identifierEntered', event => event.username === entry.login);
  await page.locator('#password').click();
  await waitForPageEvent(context, 'fieldsDetected', event => event.intent === 'login');
  const delivered = await sendFillToTab(context, LOGIN_HOST, {
    type: 'fill', uuid: entry.uuid, username: entry.login, password: entry.password,
  });
  expect(delivered).toBe(true);
  await expect.poll(() => page.locator('#password').inputValue()).toBe(entry.password);
  expect(await page.locator('#email').inputValue()).toBe(entry.login);
});

test('split code boxes: one digit per box', async ({ sitePage: page, extContext: context }) => {
  const entry = vaultEntry(LOGIN_HOST);
  if (!entry.totpSecret) throw new Error('login fixture must carry a TOTP secret');
  await page.goto(siteUrl(LOGIN_HOST, '/otp.html'));
  await waitForPageEvent(context, 'fieldsDetected', event => event.intent === 'otp');
  await page.locator('#otp-1').click();
  const codes = totpCodesAround(entry.totpSecret);
  const delivered = await sendFillToTab(context, LOGIN_HOST, {
    type: 'fill', uuid: entry.uuid, totp: codes[1],
  });
  expect(delivered).toBe(true);
  const boxes = page.locator('.otp-box');
  const values = () => boxes.evaluateAll(elements =>
    elements.map(element => (element as HTMLInputElement).value));
  await expect.poll(async () => {
    const current = await values();
    return current.every(value => /^[0-9]$/.test(value)) ? current.join('') : '';
  }).toBe(codes[1]);
  expect(await values()).toHaveLength(6);
});

test('signup generated fill: both new-password fields receive the generated password', async ({ sitePage: page, extContext: context }) => {
  await page.goto(siteUrl(LOGIN_HOST, '/signup.html'));
  await waitForPageEvent(context, 'fieldsDetected', event => event.intent === 'signup');
  await page.locator('#new-password').click();
  // The generated fill arrives as a BackgroundEvent, as it would from the
  // inline menu's "Use a strong password" action once B5 lands.
  const delivered = await sendFillToTab(context, LOGIN_HOST, {
    type: 'fillGenerated', password: GENERATED,
  });
  expect(delivered).toBe(true);
  await expect.poll(() => page.locator('#new-password').inputValue()).toBe(GENERATED);
  await expect.poll(() => page.locator('#confirm-password').inputValue()).toBe(GENERATED);
});

test('the generate-password shortcut opens the popup on the Generator', async ({ extContext: context }) => {
  // The shortcut's handler leaves this flag and opens the popup; the popup starts on the Generator and clears it.
  const worker = context.serviceWorkers()[0];
  await worker.evaluate(() => chrome.storage.local.set({ popupView: 'generator' }));
  const popup = await context.newPage();
  try {
    await popup.goto('chrome-extension://' + readState().extId + '/popup.html');
    await expect(popup.locator('#tab-generator')).toHaveAttribute('aria-selected', 'true', { timeout: 15_000 });
    await expect(popup.locator('.search-row')).toBeHidden();
    await expect.poll(() => worker.evaluate(async () => (await chrome.storage.local.get('popupView')).popupView ?? null))
      .toBeNull();
  } finally {
    await popup.close();
  }
});
