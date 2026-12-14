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
import { clickFieldIcon, menuFrame, setLanguageSetting, siteUrl } from './helpers';

// "Why is it always in Arabic?": the page's language must never decide.
test.afterEach(async ({ extContext }) => {
  await setLanguageSetting(extContext, 'auto');
});

test('on an Arabic page, the menu follows Settings → Language, not the page', async ({ sitePage: page, extContext }) => {
  await setLanguageSetting(extContext, 'en');
  await page.goto(siteUrl('login.qafl.test', '/corpus-17-arabic-rtl-login.html'));
  await page.evaluate(() => { document.documentElement.lang = 'ar'; document.documentElement.dir = 'rtl'; });
  await clickFieldIcon(page, page.locator('#f1'));
  let menu = await menuFrame(page);
  await expect.poll(() => menu.evaluate(() => document.documentElement.lang)).toBe('en');
  await expect.poll(() => menu.evaluate(() => document.documentElement.dir)).toBe('ltr');

  // Switching to العربية re-labels the open menu at once.
  await setLanguageSetting(extContext, 'ar');
  menu = await menuFrame(page);
  await expect.poll(() => menu.evaluate(() => document.documentElement.lang)).toBe('ar');
  await expect.poll(() => menu.evaluate(() => document.documentElement.dir)).toBe('rtl');
});
