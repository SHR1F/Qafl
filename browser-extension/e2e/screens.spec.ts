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
import type { Frame, Locator, Page } from '@playwright/test';
import { expect, test } from './fixtures';
import {
  clickFieldIcon, fixtureUrl, menuFrame, pickMenuLogin, setHostLocked, setLanguageSetting, siteUrl,
} from './helpers';
import { e2eDir, readState } from './state';

/**
 * Pictures of every extension surface in light, dark, Arabic and Arabic in
 * the dark, for design review: the popup (this page's login, two accounts,
 * nothing saved, off the web, an item, search, no results, site options, a new
 * login, the generator, a copied password, locked, waiting for the app, not
 * running, not connected, an empty vault, keyboard focus), the
 * options page, the inline menu (logins, search, a strong password, a
 * one-time code, a login of another site, a frame from another site, the
 * account of step two, nothing saved, an address that dresses up as a saved
 * one, locked, Qafl not running, keyboard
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
type PopupState = 'live' | 'disconnected' | 'unassociated' | 'empty' | 'waiting';

async function forceState(page: Page, state: PopupState): Promise<void> {
  if (state === 'live') return;
  await page.addInitScript((wanted: string) => {
    const runtime = (globalThis as unknown as {
      chrome?: { runtime?: { sendMessage?: (message: unknown) => Promise<unknown> } };
    }).chrome?.runtime;
    const send = runtime?.sendMessage?.bind(runtime);
    if (!runtime || !send) return;
    runtime.sendMessage = async (message: unknown) => {
      if (wanted === 'waiting' && (message as { type?: string } | null)?.type === 'unlock') return new Promise(() => {});
      const reply = await send(message) as { ok?: boolean; value?: Record<string, unknown> } | undefined;
      const type = (message as { type?: string } | null)?.type;
      if (!reply?.ok || !reply.value) return reply;
      if ((type === 'getSession' || type === 'connect') && wanted !== 'empty' && wanted !== 'waiting') {
        const connection = wanted === 'disconnected'
          ? { kind: 'disconnected', reason: 'noHost' }
          : { kind: 'unassociated', databaseName: 'Personal' };
        return { ...reply, value: { ...reply.value, connection } };
      }
      if (type === 'popupHome' && wanted === 'empty') {
        return { ...reply, value: { site: reply.value.site, forSite: [], favorites: [], recent: [], total: 0 } };
      }
      if (type === 'search' && wanted === 'empty') return { ...reply, value: [] };
      return reply;
    };
  }, state);
}

/** The popup speaks for the tab in front. Here that is the popup itself, so name the page it opened over. */
async function openOver(page: Page, host: string): Promise<void> {
  await page.addInitScript((wanted: string) => {
    type Tab = { url?: string };
    const tabs = (globalThis as unknown as { chrome?: { tabs?: { query?: (q: object) => Promise<Tab[]> } } }).chrome?.tabs;
    const query = tabs?.query?.bind(tabs);
    if (!tabs || !query) return;
    tabs.query = async () => (await query({})).filter(tab => tab.url?.includes('//' + wanted));
  }, host);
}

async function popupShot(page: Page, name: string): Promise<void> {
  await page.waitForTimeout(700);
  const clip = await page.locator('body').boundingBox();
  if (!clip) throw new Error('The popup has no box');
  save(name, await page.screenshot({ clip }));
}

async function openPopup(page: Page, look: Look, state: PopupState = 'live'): Promise<void> {
  await dress(page, look);
  await forceState(page, state);
  // Room for the widest popup; each picture is cut to the popup's own size.
  await page.setViewportSize({ width: 760, height: 620 });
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
  test(`screens: popup (${look})`, async ({ extContext }) => {
    test.setTimeout(120_000);
    const site = await extContext.newPage();
    const page = await extContext.newPage();
    try {
      await site.goto(siteUrl(LOGIN_HOST, '/login.html'));
      await openOver(page, LOGIN_HOST);
      await openPopup(page, look);
      await expect(page.locator('.site-card')).toBeVisible({ timeout: 10_000 });
      await popupShot(page, `popup-home-${look}`);
      await page.locator('[data-copy="password"]').click();
      await expect(page.locator('#island-count')).toBeVisible({ timeout: 10_000 });
      await popupShot(page, `popup-copied-${look}`);
      await page.locator('#site-options').click();
      await popupShot(page, `popup-site-${look}`);
      await page.keyboard.press('Escape');
      await page.locator('#new-item').click();
      await popupShot(page, `popup-new-${look}`);
      await page.keyboard.press('Escape');
      await page.locator('#open-generator').click();
      await expect(page.locator('#gen-copy')).toBeVisible({ timeout: 10_000 });
      await popupShot(page, `popup-generator-${look}`);
      await page.keyboard.press('Escape');
      await page.locator('.site-card-details').click();
      await expect(page.locator('#popup-detail .detail-title')).toBeVisible({ timeout: 10_000 });
      await popupShot(page, `popup-item-${look}`);
      await page.locator('#popup-back').click();
      await page.locator('#popup-search').fill('qafl');
      await expect(page.locator('.row').nth(2)).toBeVisible({ timeout: 10_000 });
      await popupShot(page, `popup-search-${look}`);
      await page.locator('#popup-search').fill('nothing here');
      await expect(page.locator('.row')).toHaveCount(0, { timeout: 10_000 });
      await popupShot(page, `popup-nothing-${look}`);
      // Keyboard focus: a visible ring on the next button.
      await page.locator('#popup-search').fill('');
      await expect(page.locator('.site-card')).toBeVisible({ timeout: 10_000 });
      await page.locator('#popup-search').focus();
      await page.keyboard.press('Tab');
      await popupShot(page, `popup-focus-${look}`);
      const [optionsPage] = await Promise.all([
        page.context().waitForEvent('page'),
        page.locator('#open-settings').click(),
      ]);
      try {
        await optionsPage.waitForLoadState('domcontentloaded');
        expect(optionsPage.url()).toContain('/options.html');
      } finally {
        await optionsPage.close().catch(() => {});
      }
    } finally {
      await page.close();
      await site.close();
    }
  });

  test(`screens: popup, two accounts, then none (${look})`, async ({ extContext }) => {
    for (const [host, name, sign] of [['accounts.qafl.test', 'accounts', '.row'],
      ['nothing.qafl.test', 'none', '#add-login']] as const) {
      const site = await extContext.newPage();
      const page = await extContext.newPage();
      try {
        await site.goto(fixtureUrl(host, 'corpus/24-react-dev-tools-login.html'));
        await openOver(page, host);
        await openPopup(page, look);
        await expect(page.locator(sign).first()).toBeVisible({ timeout: 10_000 });
        await popupShot(page, `popup-${name}-${look}`);
      } finally {
        await page.close();
        await site.close();
      }
    }
  });

  for (const state of ['live', 'disconnected', 'unassociated', 'empty'] as const) {
    test(`screens: popup ${state} (${look})`, async ({ extContext }) => {
      const page = await extContext.newPage();
      try {
        await openPopup(page, look, state);
        await expect(page.locator('body')).toHaveAttribute('data-state',
          state === 'empty' || state === 'live' ? 'unlocked' : state, { timeout: 15_000 });
        await popupShot(page, `popup-${state === 'live' ? 'off-site' : state}-${look}`);
      } finally {
        await page.close();
      }
    });
  }

  test(`screens: options (${look})`, async ({ sitePage: page }) => {
    await dress(page, look);
    await page.setViewportSize({ width: 820, height: 760 });
    await page.goto('chrome-extension://' + readState().extId + '/options.html');
    await expect(page.locator('#in-fields')).toBeEnabled({ timeout: 15_000 });
    await page.waitForTimeout(400);
    save(`options-none-${look}`, await page.screenshot({ fullPage: true }));
    save(`logo-options-${look}`, await page.locator('.page-title').screenshot());
    // Two sites with their own rules, then something that is not a site.
    for (const [site, rule] of [['docs.example', 0], ['lumen-bank.example', 2]] as const) {
      await page.locator('#add-site').fill(site);
      await page.keyboard.press('Enter');
      await page.locator(`[id="rule-${rule}-${site}"]`).click();
    }
    await page.locator('#add-site').fill('my bank');
    await page.keyboard.press('Enter');
    await expect(page.locator('#add-site')).toHaveAttribute('aria-invalid', 'true');
    await page.waitForTimeout(400);
    save(`options-${look}`, await page.screenshot({ fullPage: true }));
    await page.setViewportSize({ width: 420, height: 760 });
    await page.waitForTimeout(200);
    save(`options-narrow-${look}`, await page.screenshot({ fullPage: true }));
    // Back to no exceptions, for the tests that follow.
    for (let left = await page.locator('.remove-site').count(); left > 0; left--) {
      await page.locator('.remove-site').first().click();
      await expect(page.locator('.remove-site')).toHaveCount(left - 1);
    }
    await page.setViewportSize({ width: 760, height: 620 });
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

    // Keyboard focus inside the menu: ArrowDown from the field moves into it.
    await page.goto(fixtureUrl(LOGIN_HOST, file));
    await clickFieldIcon(page, page.locator('#email').first());
    await menuFrame(page);
    await page.locator('#email').first().focus();
    await page.keyboard.press('ArrowDown');
    await menuShot(page, `menu-focus-${look}`);

    // A page that waits for a passkey picked from its field.
    await page.goto(siteUrl('accounts.qafl.test', '/accounts-step1.html'));
    await page.evaluate(() => {
      const publicKey = { challenge: new Uint8Array(32), rpId: location.hostname };
      void navigator.credentials.get({ mediation: 'conditional', publicKey } as CredentialRequestOptions).catch(() => {});
    });
    await page.waitForTimeout(300);
    await clickFieldIcon(page, page.locator('#identifier'));
    await expect((await menuFrame(page)).locator('.use-passkey')).toBeVisible({ timeout: 10_000 });
    await menuShot(page, `menu-passkey-${look}`);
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

  test(`screens: save card (${look})`, async ({ sitePage: page }) => {
    test.setTimeout(60_000);
    await dress(page, look);
    const card = async (name: string) => {
      await page.waitForTimeout(700);
      const box = await page.locator('iframe[src*="prompt.html"]').boundingBox();
      expect(box, 'the save card shows').not.toBeNull();
      if (box) {
        const clip = { x: box.x - 16, y: Math.max(0, box.y - 12), width: box.width + 32, height: box.height + 40 };
        save(`${name}-${look}`, await page.screenshot({ clip }));
      }
    };
    const signIn = async (host: string, account: string, password: string) => {
      await page.goto(siteUrl(host, '/spa.html'));
      await page.locator('#username').click();
      await page.keyboard.type(account);
      await page.locator('#password').click();
      await page.keyboard.type(password);
      await page.locator('#sign-in').click();
      await expect.poll(() => page.frames().some(frame => frame.url().includes('/prompt.html')),
        { timeout: 10_000 }).toBe(true);
      const prompt = page.frames().find(frame => frame.url().includes('/prompt.html'))!;
      await expect(prompt.locator('.prompt-heading')).toBeVisible({ timeout: 10_000 });
      return prompt;
    };
    // The answer takes the card away, and with it the frame that a click still waits on.
    const dismiss = async (answer: Locator) => {
      void answer.click().catch(() => undefined);
      await expect(page.locator('iframe[src*="prompt.html"]')).toHaveCount(0, { timeout: 10_000 });
    };
    // Another account on a site with one saved: a new login, or a new password for the saved one.
    const fresh = await signIn(LOGIN_HOST, 'sara.khalid@qafl.test', 'e2e-screens-password-1');
    await card('save-card');
    await fresh.locator('#to-update').click();
    await card('save-which');
    await fresh.locator('.choice').first().click();
    await card('save-update');
    await fresh.locator('#save-new').click();
    await dismiss(fresh.locator('button.ghost', { hasText: isArabic(look) ? 'ليس الآن' : 'Not now' }));
    // The vault locks before Save is pressed: the login waits on the card.
    const kept = await signIn('kept.qafl.test', `kept-${look}@qafl.test`, 'e2e-screens-password-3');
    setHostLocked(true);
    try {
      await kept.locator('button.primary').click();
      await expect(kept.locator('#prompt')).toHaveAttribute('data-view', 'kept', { timeout: 10_000 });
      await card('save-kept');
      await dismiss(kept.locator('button.ghost').last());
    } finally {
      setHostLocked(false);
    }
    // Saved, and what the card says last: on a site of its own, so no other picture finds this login.
    const done = await signIn('saved.qafl.test', `screens-${look}@qafl.test`, 'e2e-screens-password-2');
    await done.locator('button.primary').click();
    await expect(done.locator('#prompt[data-view="said"]')).toBeVisible({ timeout: 10_000 });
    await card('save-done');
    await done.locator('.undo').click();
    await expect(done.locator('.undo')).toHaveCount(0, { timeout: 10_000 });
    await card('save-undone');
    await expect(page.locator('iframe[src*="prompt.html"]')).toHaveCount(0, { timeout: 10_000 });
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
      await popupShot(popup, `popup-locked-${look}`);
      // The app opens the vault: the door folds into the logo.
      await popup.locator('#state-action').click();
      await expect(popup.locator('body')).toHaveAttribute('data-state', 'unlocked', { timeout: 15_000 });
      await expect(popup.locator('.door-layer')).toHaveCount(0, { timeout: 5_000 });
      // The logo locks it again.
      setHostLocked(true);
      await popup.locator('#popup-mark').click();
      await expect(popup.locator('body')).toHaveAttribute('data-state', 'locked', { timeout: 15_000 });
    } finally {
      await popup.close();
      setHostLocked(false);
    }
  });
}

/**
 * The real motions, one picture every 40 ms: the page's own clock for them is held, and moved by hand.
 * The numbers are checked by tests/motion.test.ts; these are for looking at.
 */
async function holdMotion(target: Page | Frame): Promise<void> {
  await target.evaluate(() => {
    const held = globalThis as unknown as { heldFrame?: FrameRequestCallback; heldAnimations: Animation[] };
    held.heldAnimations = [];
    window.requestAnimationFrame = callback => {
      held.heldFrame = callback;
      return 1;
    };
    const animate = Element.prototype.animate;
    Element.prototype.animate = function (this: Element, ...options: Parameters<Element['animate']>) {
      const animation = animate.apply(this, options);
      animation.pause();
      held.heldAnimations.push(animation);
      return animation;
    };
  });
}

async function moveMotion(target: Page | Frame, at: number): Promise<void> {
  await target.evaluate(ms => {
    const held = globalThis as unknown as { heldFrame?: FrameRequestCallback; heldAnimations: Animation[] };
    const frame = held.heldFrame;
    held.heldFrame = undefined;
    frame?.(1000 + ms);
    for (const animation of held.heldAnimations) {
      if (animation.playState === 'paused') animation.currentTime = ms;
    }
  }, at);
}

test('motion: the vault opens, locks, and a login is saved', async ({ extContext }) => {
  test.setTimeout(120_000);
  const look: Look = 'ar-dark';
  setHostLocked(true);
  const popup = await extContext.newPage();
  const shoot = async (name: string, at: number) => {
    const clip = await popup.locator('body').boundingBox();
    if (clip) save(`motion-${name}-${String(at).padStart(3, '0')}`, await popup.screenshot({ clip }));
  };
  try {
    await openPopup(popup, look);
    await expect(popup.locator('body')).toHaveAttribute('data-state', 'locked', { timeout: 15_000 });
    // As wide as the real popup: the door folds from its edges.
    await popup.setViewportSize({ width: 380, height: 600 });
    await holdMotion(popup);
    await popup.locator('#state-action').click();
    await expect(popup.locator('.door-layer')).toHaveCount(1, { timeout: 15_000 });
    for (let at = 0; at < 520; at += 40) {
      await moveMotion(popup, at);
      await expect(popup.locator('.door-layer')).toHaveCount(1);
      await shoot('open', at);
    }
    await moveMotion(popup, 520);
    await expect(popup.locator('.door-layer')).toHaveCount(0);
    await shoot('open', 520);
    await holdMotion(popup);
    setHostLocked(true);
    await popup.locator('#popup-mark').click();
    await expect(popup.locator('.door-lock')).toBeVisible();
    for (let at = 0; at <= 400; at += 40) {
      await moveMotion(popup, at);
      await shoot('lock', at);
    }
  } finally {
    await popup.close();
    setHostLocked(false);
  }
});

for (const look of LOOKS) {
  test(`screens: popup waiting for the app (${look})`, async ({ extContext }) => {
    setHostLocked(true);
    const popup = await extContext.newPage();
    try {
      await openPopup(popup, look, 'waiting');
      await popup.locator('#state-action').click();
      await expect(popup.locator('#state-cancel')).toBeVisible({ timeout: 10_000 });
      await popupShot(popup, `popup-waiting-${look}`);
    } finally {
      await popup.close();
      setHostLocked(false);
    }
  });
}

for (const look of LOOKS) {
  test(`screens: an address that dresses up as a saved one (${look})`, async ({ extContext }) => {
    const host = 'www.qafl-login.test';
    const page = await extContext.newPage();
    const popup = await extContext.newPage();
    try {
      await dress(page, look);
      await page.goto(fixtureUrl(host, isArabic(look) ? 'corpus/27-react-arabic-rtl.html' : 'corpus/24-react-dev-tools-login.html'));
      await openOver(popup, host);
      await openPopup(popup, look);
      await expect(popup.locator('.look-alike')).toBeVisible({ timeout: 10_000 });
      await popupShot(popup, `popup-look-alike-${look}`);
      // The popup made the window narrow; a click beyond its edge would reach nothing.
      await popup.close();
      await page.bringToFront();
      // Another height than before, or Playwright leaves the window as it is.
      await page.setViewportSize({ width: 1100, height: 780 });
      await clickFieldIcon(page, page.locator('#email').first());
      const menu = await menuFrame(page);
      await expect(menu.locator('.look-alike[role="alert"]')).toBeVisible({ timeout: 10_000 });
      await menuShot(page, `menu-look-alike-${look}`);
      // Both answers are as tall, so the page cannot tell that another site is saved.
      const height = () => page.locator('iframe[src*="menu.html"]').evaluate(frame => frame.getBoundingClientRect().height);
      const alarmed = await height();
      await menu.locator('.look-alike .ghost').click();
      await expect(menu.locator('.nothing-saved')).toBeVisible();
      expect(await height()).toBe(alarmed);
      await menuShot(page, `menu-is-right-${look}`);
    } finally {
      await popup.close();
      await page.close();
      // The next look starts with the warning again.
      await extContext.serviceWorkers()[0]?.evaluate(() => chrome.storage.local.remove('rightSites'));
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
