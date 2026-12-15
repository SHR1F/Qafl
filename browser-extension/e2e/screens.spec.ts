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

import { mkdirSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';
import type { Frame, Page } from '@playwright/test';
import { expect, test } from './fixtures';
import {
  clickFieldIcon, fixtureUrl, menuFrame, pickMenuLogin, setHostLocked, setLanguageSetting, siteUrl,
} from './helpers';
import { e2eDir, readState } from './state';

/**
 * Pictures of every extension surface in light, dark and Arabic, for design
 * review: the popup (home, an entry, the generator, locked), the inline menu
 * (logins, a strong password, a one-time code, a frame from another site)
 * and the save card. They are written to e2e/test-results/screens/ and the
 * run checks only that each surface appeared.
 */

const LOGIN_HOST = 'login.qafl.test';
const OUT = join(e2eDir, 'test-results', 'screens');
type Look = 'light' | 'dark' | 'ar';
const LOOKS: Look[] = ['light', 'dark', 'ar'];

function save(name: string, png: Buffer): void {
  mkdirSync(OUT, { recursive: true });
  writeFileSync(join(OUT, name + '.png'), png);
}

async function dress(page: Page, look: Look): Promise<void> {
  await page.emulateMedia({ colorScheme: look === 'dark' ? 'dark' : 'light' });
  // Settings → Language decides every surface; the page's language never does.
  await setLanguageSetting(page.context(), look === 'ar' ? 'ar' : 'en');
  if (look === 'ar') {
    await page.addInitScript(() => {
      const scope = globalThis as unknown as { chrome?: { i18n?: { getUILanguage?: () => string } } };
      if (scope.chrome?.i18n) scope.chrome.i18n.getUILanguage = () => 'ar';
      Object.defineProperty(navigator, 'language', { get: () => 'ar' });
      Object.defineProperty(navigator, 'languages', { get: () => ['ar'] });
    });
  }
}

async function openPopup(page: Page, look: Look): Promise<void> {
  await dress(page, look);
  await page.setViewportSize({ width: 380, height: 560 });
  await page.goto('chrome-extension://' + readState().extId + '/popup.html');
  await expect.poll(() => page.locator('#popup-status').getAttribute('data-status'), { timeout: 15_000 })
    .not.toBeNull();
  await page.waitForTimeout(500);
}

async function menuShot(page: Page, name: string, host: Page | Frame = page): Promise<void> {
  const frame = await menuFrame(page);
  await frame.locator('body').waitFor();
  await page.waitForTimeout(600);
  const box = await host.locator('iframe[src*="menu.html"]').boundingBox();
  if (!box) throw new Error('The menu has no box');
  const x = Math.max(0, box.x - 24);
  const y = Math.max(0, box.y - 64);
  save(name, await page.screenshot({ clip: { x, y, width: box.width + 48, height: box.height + 88 } }));
}

async function idpFrame(page: Page): Promise<Frame> {
  const handle = await page.locator('#idp-frame').elementHandle();
  const frame = await handle?.contentFrame();
  if (!frame) throw new Error('No sign-in frame');
  await frame.waitForLoadState('domcontentloaded');
  return frame;
}

for (const look of LOOKS) {
  test(`screens: popup (${look})`, async ({ sitePage: page }) => {
    await openPopup(page, look);
    save(`popup-home-${look}`, await page.screenshot());
    await page.locator('#tab-generator').click();
    await page.waitForTimeout(500);
    save(`popup-generator-${look}`, await page.screenshot());
    const [optionsPage] = await Promise.all([
      page.context().waitForEvent('page'),
      page.locator('#tab-settings').click(),
    ]);
    try {
      await optionsPage.waitForLoadState('domcontentloaded');
      expect(optionsPage.url()).toContain('/options.html');
      await optionsPage.emulateMedia({ colorScheme: look === 'dark' ? 'dark' : 'light' });
      await expect(optionsPage.locator('.page-title svg')).toBeVisible({ timeout: 15_000 });
      await optionsPage.waitForTimeout(400);
      save(`popup-settings-${look}`, await optionsPage.screenshot());
    } finally {
      await optionsPage.close().catch(() => {});
    }
  });

  test(`screens: options (${look})`, async ({ sitePage: page }) => {
    await dress(page, look);
    await page.setViewportSize({ width: 900, height: 900 });
    await page.goto('chrome-extension://' + readState().extId + '/options.html');
    await expect(page.locator('.page-title svg')).toBeVisible({ timeout: 15_000 });
    await page.waitForTimeout(400);
    save(`options-${look}`, await page.screenshot());
    save(`logo-options-${look}`, await page.locator('.page-title').screenshot());
    await page.goto('chrome-extension://' + readState().extId + '/popup.html');
    await page.waitForTimeout(600);
    save(`logo-popup-${look}`, await page.locator('#popup-header, header').first().screenshot());
  });

  test(`screens: inline menu (${look})`, async ({ sitePage: page }) => {
    test.setTimeout(120_000);
    await dress(page, look);
    const file = look === 'ar' ? 'corpus/27-react-arabic-rtl.html' : 'corpus/24-react-dev-tools-login.html';
    await page.goto(fixtureUrl(LOGIN_HOST, file));
    await clickFieldIcon(page, page.locator('#email').first());
    await menuShot(page, `menu-logins-${look}`);

    await page.goto(fixtureUrl(LOGIN_HOST, 'corpus/47-react-signup.html'));
    await clickFieldIcon(page, page.locator('#new-password'));
    await menuShot(page, `menu-generated-${look}`);

    await page.goto(fixtureUrl(LOGIN_HOST, 'corpus/45-angular-one-time-code.html'));
    await clickFieldIcon(page, page.locator('#totp').first());
    await menuShot(page, `menu-code-${look}`);

    await page.goto(fixtureUrl(LOGIN_HOST, 'corpus/42-cross-origin-idp-iframe.html'));
    const idp = await idpFrame(page);
    await clickFieldIcon(page, idp.locator('#account_name_text_field'), idp);
    await pickMenuLogin(page, 'ida@qafl-auth.test');
    const menu = await menuFrame(page);
    await expect(menu.locator('.confirm-fill')).toBeVisible();
    // The menu for a field inside a frame lives in that frame's document.
    await menuShot(page, `menu-cross-site-${look}`, idp);

    // Two-step sign-in with two saved accounts: only the typed one.
    for (const [account, name] of [['shefo.home@qafl.test', 'account'], ['new.person@qafl.test', 'no-account']]) {
      await page.goto(siteUrl('accounts.qafl.test', '/accounts-step1.html'));
      await page.locator('#identifier').click();
      await page.keyboard.type(account);
      await page.locator('#next').click();
      await page.waitForURL(/accounts-step2\.html/);
      await clickFieldIcon(page, page.locator('#password'));
      await menuShot(page, `menu-${name}-${look}`);
    }
  });
}

test.afterAll(async ({ extContext }) => {
  await setLanguageSetting(extContext, 'auto');
});

test('screens: save card and locked popup', async ({ sitePage: page }) => {
  await setLanguageSetting(page.context(), 'en');
  await page.goto(siteUrl(LOGIN_HOST, '/spa.html'));
  await page.locator('#username').click();
  await page.keyboard.type('screens-' + Date.now() + '@qafl.test');
  await page.locator('#password').click();
  await page.keyboard.type('e2e-screens-password-1');
  await page.locator('#sign-in').click();
  await expect.poll(() => page.frames().some(frame => frame.url().includes('/prompt.html')),
    { timeout: 10_000 }).toBe(true);
  await page.waitForTimeout(800);
  const box = await page.locator('iframe[src*="prompt.html"]').boundingBox();
  if (box) save('save-card-light', await page.screenshot({ clip: box }));

  setHostLocked(true);
  try {
    const popup = await page.context().newPage();
    await openPopup(popup, 'light');
    save('popup-locked-light', await popup.screenshot());
    await popup.close();
  } finally {
    setHostLocked(false);
  }
});
