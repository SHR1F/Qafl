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
 * Pictures of every extension surface in light, dark, Arabic and Arabic in
 * the dark, for design review: the popup (home, an entry, the generator,
 * settings, locked, not connected, not paired, empty, keyboard focus), the
 * options page, the inline menu (logins, search, a strong password, a
 * one-time code, a login of another site, a frame from another site, the
 * account of step two, nothing saved, locked, Qafl not running, keyboard
 * focus) and the save card.
 * They are written to e2e/test-results/screens/ and the run checks only
 * that each surface appeared.
 */

const LOGIN_HOST = 'login.qafl.test';
const OUT = join(e2eDir, 'test-results', 'screens');
type Look = 'light' | 'dark' | 'ar' | 'ar-dark';
const LOOKS: Look[] = ['light', 'dark', 'ar', 'ar-dark'];
const isDark = (look: Look) => look.endsWith('dark');
const isArabic = (look: Look) => look.startsWith('ar');

function save(name: string, png: Buffer): void {
  mkdirSync(OUT, { recursive: true });
  writeFileSync(join(OUT, name + '.png'), png);
}

async function dress(page: Page, look: Look): Promise<void> {
  await page.emulateMedia({ colorScheme: isDark(look) ? 'dark' : 'light' });
  // Settings → Language decides every surface; the page's language never does.
  await setLanguageSetting(page.context(), isArabic(look) ? 'ar' : 'en');
  if (isArabic(look)) {
    await page.addInitScript(() => {
      const scope = globalThis as unknown as { chrome?: { i18n?: { getUILanguage?: () => string } } };
      if (scope.chrome?.i18n) scope.chrome.i18n.getUILanguage = () => 'ar';
      Object.defineProperty(navigator, 'language', { get: () => 'ar' });
      Object.defineProperty(navigator, 'languages', { get: () => ['ar'] });
    });
  }
}

/** A popup state the fake host cannot reach on its own, set by rewriting the background's replies. */
type PopupState = 'live' | 'disconnected' | 'unassociated' | 'empty';

async function forceState(page: Page, state: PopupState): Promise<void> {
  if (state === 'live') return;
  await page.addInitScript((wanted: string) => {
    const runtime = (globalThis as unknown as {
      chrome?: { runtime?: { sendMessage?: (message: unknown) => Promise<unknown> } };
    }).chrome?.runtime;
    const send = runtime?.sendMessage?.bind(runtime);
    if (!runtime || !send) return;
    runtime.sendMessage = async (message: unknown) => {
      const reply = await send(message) as { ok?: boolean; value?: Record<string, unknown> } | undefined;
      const type = (message as { type?: string } | null)?.type;
      if (!reply?.ok || !reply.value) return reply;
      if ((type === 'getSession' || type === 'connect') && wanted !== 'empty') {
        const connection = wanted === 'disconnected'
          ? { kind: 'disconnected', reason: 'noHost' }
          : { kind: 'unassociated', databaseName: 'Personal' };
        return { ...reply, value: { ...reply.value, connection } };
      }
      if (type === 'popupHome' && wanted === 'empty') {
        return { ...reply, value: { site: reply.value.site, forSite: [], favorites: [], recent: [] } };
      }
      if (type === 'search' && wanted === 'empty') return { ...reply, value: [] };
      return reply;
    };
  }, state);
}

async function openPopup(page: Page, look: Look, state: PopupState = 'live'): Promise<void> {
  await dress(page, look);
  await forceState(page, state);
  // The popup is a fixed 680 x 500 px two-pane workspace.
  await page.setViewportSize({ width: 680, height: 500 });
  await page.goto('chrome-extension://' + readState().extId + '/popup.html');
  await expect.poll(() => page.locator('body').getAttribute('data-state'), { timeout: 15_000 })
    .not.toBe('loading');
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
    // Keyboard focus: visible 2 px accent focus ring in the header.
    await page.keyboard.press('Tab');
    await page.waitForTimeout(200);
    save(`popup-focus-${look}`, await page.screenshot());
    // Detail pane: arrow to an item so the right pane renders its details.
    await page.locator('#popup-search').focus();
    await page.keyboard.press('ArrowDown');
    await expect(page.locator('#popup-detail .detail-title')).toBeVisible({ timeout: 10_000 });
    await page.waitForTimeout(400);
    save(`popup-detail-${look}`, await page.screenshot());
    // Generator opens in the right pane via the header icon button.
    await page.locator('#open-generator').click();
    await expect(page.locator('#gen-copy')).toBeVisible({ timeout: 10_000 });
    await page.waitForTimeout(400);
    save(`popup-generator-${look}`, await page.screenshot());
    // Settings opens via the header 3-dot overflow menu.
    await page.locator('#header-menu-btn').click();
    const [optionsPage] = await Promise.all([
      page.context().waitForEvent('page'),
      page.locator('#menu-settings').click(),
    ]);
    try {
      await optionsPage.waitForLoadState('domcontentloaded');
      expect(optionsPage.url()).toContain('/options.html');
      await optionsPage.emulateMedia({ colorScheme: isDark(look) ? 'dark' : 'light' });
      await expect(optionsPage.locator('.page-title svg')).toBeVisible({ timeout: 15_000 });
      await optionsPage.waitForTimeout(400);
      save(`popup-settings-${look}`, await optionsPage.screenshot());
    } finally {
      await optionsPage.close().catch(() => {});
    }
  });

  for (const state of ['disconnected', 'unassociated', 'empty'] as const) {
    test(`screens: popup ${state} (${look})`, async ({ extContext }) => {
      const page = await extContext.newPage();
      try {
        await openPopup(page, look, state);
        await expect(page.locator('body')).toHaveAttribute('data-state',
          state === 'empty' ? 'unlocked' : state, { timeout: 15_000 });
        save(`popup-${state}-${look}`, await page.screenshot());
      } finally {
        await page.close();
      }
    });
  }

  test(`screens: options (${look})`, async ({ sitePage: page }) => {
    await dress(page, look);
    await page.setViewportSize({ width: 900, height: 900 });
    await page.goto('chrome-extension://' + readState().extId + '/options.html');
    await expect(page.locator('.page-title svg')).toBeVisible({ timeout: 15_000 });
    await page.waitForTimeout(400);
    save(`options-${look}`, await page.screenshot());
    save(`logo-options-${look}`, await page.locator('.page-title').screenshot());
    await page.setViewportSize({ width: 680, height: 500 });
    await page.goto('chrome-extension://' + readState().extId + '/popup.html');
    await page.waitForTimeout(600);
    save(`logo-popup-${look}`, await page.locator('#popup-header, header').first().screenshot());
  });

  test(`screens: inline menu (${look})`, async ({ sitePage: page }) => {
    test.setTimeout(120_000);
    await dress(page, look);
    const file = isArabic(look) ? 'corpus/27-react-arabic-rtl.html' : 'corpus/24-react-dev-tools-login.html';
    await page.goto(fixtureUrl(LOGIN_HOST, file));
    await clickFieldIcon(page, page.locator('#email').first());
    await menuShot(page, `menu-logins-${look}`);

    // Search over the whole vault, then a login saved for another site: the menu asks first.
    const search = await menuFrame(page);
    await search.locator('.footer-action').first().click();
    await search.locator('.search-input').fill('shop');
    await expect(search.locator('.result-row').first()).toBeVisible();
    await menuShot(page, `menu-search-${look}`);
    await search.locator('.result-row').first().click();
    await expect(search.locator('.confirm-fill')).toBeVisible();
    await menuShot(page, `menu-other-site-${look}`);

    await page.goto(fixtureUrl('nothing.qafl.test', file));
    await clickFieldIcon(page, page.locator('#email').first());
    await expect((await menuFrame(page)).locator('.nothing-saved')).toBeVisible();
    await menuShot(page, `menu-nothing-saved-${look}`);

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

    // Keyboard focus inside the menu: ArrowDown from the field moves into it.
    await page.goto(fixtureUrl(LOGIN_HOST, file));
    await clickFieldIcon(page, page.locator('#email').first());
    await menuFrame(page);
    await page.locator('#email').first().focus();
    await page.keyboard.press('ArrowDown');
    await menuShot(page, `menu-focus-${look}`);
  });

  test(`screens: save card (${look})`, async ({ sitePage: page }) => {
    await dress(page, look);
    await page.goto(siteUrl(LOGIN_HOST, '/spa.html'));
    await page.locator('#username').click();
    await page.keyboard.type(`screens-${look}-` + Date.now() + '@qafl.test');
    await page.locator('#password').click();
    await page.keyboard.type('e2e-screens-password-1');
    await page.locator('#sign-in').click();
    await expect.poll(() => page.frames().some(frame => frame.url().includes('/prompt.html')),
      { timeout: 10_000 }).toBe(true);
    await page.waitForTimeout(800);
    const box = await page.locator('iframe[src*="prompt.html"]').boundingBox();
    expect(box, 'the save card shows').not.toBeNull();
    if (box) save(`save-card-${look}`, await page.screenshot({ clip: box }));
  });
}

test.afterAll(async ({ extContext }) => {
  await setLanguageSetting(extContext, 'auto');
});

for (const look of LOOKS) {
  test(`screens: locked popup (${look})`, async ({ extContext }) => {
    setHostLocked(true);
    const popup = await extContext.newPage();
    try {
      await openPopup(popup, look);
      await expect(popup.locator('body')).toHaveAttribute('data-state', 'locked', { timeout: 15_000 });
      save(`popup-locked-${look}`, await popup.screenshot());
    } finally {
      await popup.close();
      setHostLocked(false);
    }
  });
}

for (const look of LOOKS) {
  test(`screens: inline menu, vault out of reach (${look})`, async ({ extContext }) => {
    const file = isArabic(look) ? 'corpus/27-react-arabic-rtl.html' : 'corpus/24-react-dev-tools-login.html';
    const shoot = async (name: string, state: PopupState, row: string) => {
      const page = await extContext.newPage();
      try {
        await dress(page, look);
        await forceState(page, state);
        await page.goto(fixtureUrl(LOGIN_HOST, file));
        await clickFieldIcon(page, page.locator('#email').first());
        await expect((await menuFrame(page)).locator(row)).toBeVisible({ timeout: 10_000 });
        await menuShot(page, `menu-${name}-${look}`);
      } finally {
        await page.close();
      }
    };
    await shoot('not-running', 'disconnected', '.not-running');
    await shoot('not-paired', 'unassociated', '.not-paired');
    setHostLocked(true);
    try {
      await shoot('locked', 'live', '.locked-row');
    } finally {
      setHostLocked(false);
    }
  });
}
