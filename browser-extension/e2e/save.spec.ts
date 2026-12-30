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
  capturedPageEvents, hostLog, resetPageEvents, siteUrl, waitForPageEvent,
} from './helpers';

const LOGIN_HOST = 'login.qafl.test';
// Distinct credentials per test: resubmitting an already-saved pair correctly
// offers no save prompt. The save prompt itself is rendered by the in-page
// UI (B5) from the background's saveDraft event; this spec verifies the
// content-script side of the contract: loginSubmitted is sent with the
// typed username, success yields loginSucceeded, and a visible error yields
// loginFailed (which is what suppresses the prompt).
const NEW_USERNAME = 'new-user@qafl.test';
const NEW_PASSWORD = 'e2e-new-password-1';
const NAV_USERNAME = 'nav-user@qafl.test';
const NAV_PASSWORD = 'e2e-nav-password-1';
const WRONG_USERNAME = 'wrong-user@qafl.test';
const WRONG_PASSWORD = 'e2e-wrong-password-1';

test.beforeEach(async ({ extContext }) => {
  await resetPageEvents(extContext);
});

async function typeCredentials(
  page: import('@playwright/test').Page, username: string, password: string,
): Promise<void> {
  await page.locator('#username').click();
  await page.keyboard.type(username);
  await page.locator('#password').click();
  await page.keyboard.type(password);
}

test('no save after failure: wrong password reports loginFailed, never loginSucceeded', async ({ sitePage: page, extContext }) => {
  await page.goto(siteUrl(LOGIN_HOST, '/wrong.html'));
  await typeCredentials(page, WRONG_USERNAME, WRONG_PASSWORD);
  await page.locator('#sign-in').click();
  await expect(page.locator('#error')).toContainText('Invalid credentials');
  await waitForPageEvent(extContext, 'loginFailed');
  const events = await capturedPageEvents(extContext);
  expect(events.some(event => event.type === 'loginSubmitted' && event.username === WRONG_USERNAME)).toBe(true);
  expect(events.some(event => event.type === 'loginSucceeded')).toBe(false);
});

test('save after success: SPA login reports loginSucceeded after the form is removed', async ({ sitePage: page, extContext }) => {
  await page.goto(siteUrl(LOGIN_HOST, '/spa.html'));
  await typeCredentials(page, NEW_USERNAME, NEW_PASSWORD);
  await page.locator('#sign-in').click();
  await expect(page.locator('#done')).toBeVisible();
  await waitForPageEvent(extContext, 'loginSucceeded');
  const events = await capturedPageEvents(extContext);
  expect(events.some(event => event.type === 'loginSubmitted' && event.username === NEW_USERNAME)).toBe(true);
  expect(events.some(event => event.type === 'loginFailed')).toBe(false);
});

test('save after navigation success: loginSubmitted is reported before the redirect', async ({ sitePage: page, extContext }) => {
  await page.goto(siteUrl(LOGIN_HOST, '/login.html'));
  await typeCredentials(page, NAV_USERNAME, NAV_PASSWORD);
  await Promise.all([
    page.waitForURL('**/welcome.html'),
    page.locator('#sign-in').click(),
  ]);
  await expect(page.locator('#welcome')).toBeVisible();
  // The submitting document is gone after the redirect; the background holds
  // the draft from loginSubmitted and offers it on the new page itself.
  await waitForPageEvent(extContext, 'loginSubmitted', event => event.username === NAV_USERNAME);
});

test('save prompt: the card receives the draft and shows the typed username', async ({ sitePage: page, extContext }) => {
  // The card is an extension-origin iframe; the draft reaches it by
  // postMessage. A message aimed at the wrong origin is dropped silently,
  // which left the card empty in real Chromium.
  const username = 'prompt-user-' + Date.now() + '@qafl.test';
  await page.goto(siteUrl(LOGIN_HOST, '/spa.html'));
  await typeCredentials(page, username, 'e2e-prompt-password-1');
  await page.locator('#sign-in').click();
  await waitForPageEvent(extContext, 'loginSucceeded');
  await expect.poll(() => page.frames().some(frame => frame.url().includes('/prompt.html')),
    { timeout: 10_000 }).toBe(true);
  const prompt = page.frames().find(frame => frame.url().includes('/prompt.html'))!;
  await expect(prompt.locator('input.tech').first()).toHaveValue(username, { timeout: 10_000 });
});

test('undo after save: the new login leaves the vault, and nothing else does', async ({ sitePage: page, extContext }) => {
  const username = 'undo-user-' + Date.now() + '@qafl.test';
  await page.goto(siteUrl(LOGIN_HOST, '/spa.html'));
  await typeCredentials(page, username, 'e2e-undo-password-1');
  await page.locator('#sign-in').click();
  await waitForPageEvent(extContext, 'loginSucceeded');
  const card = page.frameLocator('iframe[src*="prompt.html"]');
  await card.locator('button.primary').click();
  await card.locator('.undo').click();
  await expect(card.locator('h2')).toHaveText(/^Undone/, { timeout: 10_000 });
  const saved = hostLog().filter(entry => entry.action === 'set-login');
  const gone = hostLog().filter(entry => entry.action === 'delete-entry');
  expect(saved).toHaveLength(1);
  expect(gone).toHaveLength(1);
  await expect(page.locator('iframe[src*="prompt.html"]')).toHaveCount(0, { timeout: 10_000 });
});
