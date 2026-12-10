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
const IDP_HOST = 'idp.qafl-auth.test';

test.beforeEach(async ({ extContext }) => {
  await resetPageEvents(extContext);
});

test('same-origin iframe: its own content script detects and fills the login', async ({ sitePage: page, extContext }) => {
  const entry = vaultEntry(LOGIN_HOST);
  await page.goto(siteUrl(LOGIN_HOST, '/iframe-same.html'));
  // The frame's own scanner reports the login from the frame URL.
  await waitForPageEvent(extContext, 'fieldsDetected', event =>
    event.intent === 'login' && (event.frameUrl ?? '').includes('/login.html'));
  const frame = page.frameLocator('#frame');
  await frame.locator('#username').click();
  const events = await capturedPageEvents(extContext);
  const frameEvent = events.find(event => (event.frameUrl ?? '').includes('/login.html'));
  const delivered = await sendFillToTab(extContext, LOGIN_HOST, {
    type: 'fill', uuid: entry.uuid, username: entry.login, password: entry.password,
  }, frameEvent?.frameId ?? 0);
  expect(delivered).toBe(true);
  await expect.poll(() => frame.locator('#username').inputValue()).toBe(entry.login);
  await expect.poll(() => frame.locator('#password').inputValue()).toBe(entry.password);
});

test('cross-origin iframe: its own content script still detects the login', async ({ sitePage: page, extContext }) => {
  await page.goto(siteUrl(LOGIN_HOST, '/iframe-cross.html'));
  await waitForPageEvent(extContext, 'fieldsDetected', event =>
    event.intent === 'login' && (event.frameUrl ?? '').includes(IDP_HOST));
  // Detection is read-only here: the captured events come from the frame's
  // document only; the top page reports no intent of its own.
  const events = await capturedPageEvents(extContext);
  expect(events.every(event => (event.frameUrl ?? '').includes(IDP_HOST)
    || !(event.frameUrl ?? '').includes(LOGIN_HOST) || (event.frameUrl ?? '').includes('/login.html'))).toBe(true);
});
