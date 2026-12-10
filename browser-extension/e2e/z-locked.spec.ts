// Copyright (C) 2026 Qafl contributors
//
// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License is free software: you
// can redistribute it and/or modify it under the terms of the GNU General
// Public License as published by the Free Software Foundation, either
// version 3 of the License, or (at your option) any later version.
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
  clickBadge, menuFrame, menuText, setHostLocked, siteUrl, vaultEntry, waitForHostLog,
} from './helpers';

const LOGIN_HOST = 'login.qafl.test';

test('locked vault: no credentials are ever filled', async ({ sitePage: page }) => {
  const entry = vaultEntry(LOGIN_HOST);
  await page.goto(siteUrl(LOGIN_HOST, '/login.html'));
  setHostLocked(true);
  await page.locator('#username').click();
  // Wait until the locked lookup has invalidated the session in the
  // extension; opening the menu before that would race the invalidation,
  // which closes any menu that is open at that moment.
  await waitForHostLog(log => log.errorCode === 1);
  await clickBadge(page, page.locator('#username'));
  const text = await menuText(page);
  expect(text).toContain('Locked');
  expect(text).not.toContain(entry.login);
  expect(await page.locator('#username').inputValue()).toBe('');
  expect(await page.locator('#password').inputValue()).toBe('');

  // Restore the shared context for any later test: unlock via the menu.
  setHostLocked(false);
  const menu = await menuFrame(page);
  await menu.getByRole('button', { name: 'Unlock Qafl', exact: true }).click();
  await expect.poll(async () => {
    const frame = page.frames().find(candidate => candidate.url().includes('/menu.html'));
    return frame ? frame.locator('body').innerText() : '';
  }).toContain(entry.login);
});
