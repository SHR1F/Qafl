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

import type { Page } from '@playwright/test';
import { expect, test } from './fixtures';
import {
  clickFieldIcon, expectNoMenuFrame, fixtureUrl, pageState, pickMenuLogin, resetPageEvents, siteUrl,
  vaultEntry, waitForPageEvent,
} from './helpers';

/**
 * The fill path a person takes: hover the field, click the Qafl icon, pick
 * the login in the inline menu. Each case here reproduces one reason that
 * path used to leave fields empty, and asserts both the DOM value and the
 * page framework's own state.
 */

const LOGIN_HOST = 'login.qafl.test';

test.beforeEach(async ({ extContext }) => {
  await resetPageEvents(extContext);
});

const cases: Array<{ name: string; file: string; field: string; why: string }> = [
  { name: 'plain form', file: 'js-action.html', field: '#username',
    why: 'form action="javascript:..." used to be treated as a foreign destination and refused' },
  { name: 'React controlled inputs', file: 'react-login.html', field: '#username',
    why: 'React must see the value through its own change tracking' },
  { name: 'React that drops the first change', file: 'react-reset-once.html', field: '#username',
    why: 'the framework puts the old value back; the fill must notice and write again' },
  { name: 'Vue v-model', file: 'vue-login.html', field: '#password',
    why: 'Vue listens to input events on the field' },
  { name: 'Angular ngModel and reactive forms', file: 'angular-login.html', field: '#username',
    why: 'Angular forms with updateOn blur only commit when focus leaves the field' },
  { name: 'fields re-rendered on blur', file: 'rerender-on-blur.html', field: '#username',
    why: 'clicking the menu blurs the field and the page replaces it with a new element' },
  { name: 'show-password button inside the field', file: 'eye-button.html', field: '#password',
    why: 'the icon used to hide itself when the page had a control at the field edge' },
];

for (const item of cases) {
  test(`icon then menu fills: ${item.name}`, async ({ sitePage: page, extContext }) => {
    const entry = vaultEntry(LOGIN_HOST);
    await page.goto(fixtureUrl(LOGIN_HOST, item.file));
    await waitForPageEvent(extContext, 'fieldsDetected', event => event.intent === 'login');
    await clickFieldIcon(page, page.locator(item.field));
    await pickMenuLogin(page, entry.login);
    await expect.poll(() => page.locator('#username').inputValue(), { message: item.why }).toBe(entry.login);
    await expect.poll(() => page.locator('#password').inputValue(), { message: item.why }).toBe(entry.password);
    await expect.poll(() => pageState(page), { message: item.why })
      .toMatchObject({ username: entry.login, password: entry.password });
    // The menu must not pop open again on the focus the fill leaves behind.
    await page.waitForTimeout(600);
    await expectNoMenuFrame(page);
  });
}

test('icon then menu fills a login inside a same-origin iframe', async ({ sitePage: page, extContext }) => {
  const entry = vaultEntry(LOGIN_HOST);
  await page.goto(siteUrl(LOGIN_HOST, '/iframe-same.html'));
  await waitForPageEvent(extContext, 'fieldsDetected', event =>
    event.intent === 'login' && (event.frameUrl ?? '').includes('/login.html'));
  const frame = page.frames().find(candidate => candidate.url().includes('/login.html'));
  if (!frame) throw new Error('login frame missing');
  await clickFieldIcon(page, frame.locator('#username'), frame);
  await pickMenuLogin(page, entry.login);
  await expect.poll(() => frame.locator('#username').inputValue()).toBe(entry.login);
  await expect.poll(() => frame.locator('#password').inputValue()).toBe(entry.password);
});

/**
 * Stops the extension's service worker the way Chrome does after 30 idle
 * seconds. Returns how it was stopped, or '' when no way worked.
 */
async function stopExtensionWorker(page: Page): Promise<string> {
  const cdp = await page.context().newCDPSession(page);
  try {
    const versions: Array<{ versionId: string; scriptURL: string }> = [];
    cdp.on('ServiceWorker.workerVersionUpdated', event => {
      for (const version of (event as { versions: Array<{ versionId: string; scriptURL: string }> }).versions) {
        versions.push(version);
      }
    });
    await cdp.send('ServiceWorker.enable').catch(() => {});
    await page.waitForTimeout(300);
    const ours = versions.filter(version => version.scriptURL.startsWith('chrome-extension://'));
    for (const version of ours) {
      await cdp.send('ServiceWorker.stopWorker', { versionId: version.versionId }).catch(() => {});
    }
    if (ours.length) return 'ServiceWorker.stopWorker';
    const targets = await cdp.send('Target.getTargets').catch(() => ({ targetInfos: [] })) as {
      targetInfos: Array<{ targetId: string; type: string; url: string }>;
    };
    const worker = targets.targetInfos.find(info => info.type === 'service_worker' && info.url.startsWith('chrome-extension://'));
    if (worker) {
      await cdp.send('Target.closeTarget', { targetId: worker.targetId }).catch(() => {});
      return 'Target.closeTarget';
    }
    await cdp.send('ServiceWorker.stopAllWorkers').catch(() => {});
    return 'ServiceWorker.stopAllWorkers';
  } finally {
    await cdp.detach().catch(() => {});
  }
}

test('a choice still fills after the background worker restarted', async ({ sitePage: page, extContext }) => {
  const entry = vaultEntry(LOGIN_HOST);
  await page.goto(fixtureUrl(LOGIN_HOST, 'react-login.html'));
  await waitForPageEvent(extContext, 'fieldsDetected', event => event.intent === 'login');
  await clickFieldIcon(page, page.locator('#username'));
  await expect.poll(() => page.frames().some(candidate => candidate.url().includes('/menu.html'))).toBe(true);
  const menu = page.frames().find(candidate => candidate.url().includes('/menu.html'));
  await expect(menu!.locator('.entry-row').first()).toBeVisible();
  // Mark the running worker; a restarted worker starts without the mark.
  const before = extContext.serviceWorkers()[0];
  await before.evaluate(() => { (globalThis as unknown as { __qaflMark?: number }).__qaflMark = 1; });
  const how = await stopExtensionWorker(page);
  test.info().annotations.push({ type: 'worker stop', description: how });
  // A stopped worker no longer answers; give it a moment to go.
  const alive = async () => Promise.race([
    before.evaluate(() => (globalThis as unknown as { __qaflMark?: number }).__qaflMark === 1),
    new Promise<boolean>(resolve => setTimeout(() => resolve(false), 1000)),
  ]).catch(() => false);
  await expect.poll(alive, { message: 'the extension worker stopped (' + how + ')', timeout: 8_000 }).toBe(false);
  await pickMenuLogin(page, entry.login);
  await expect.poll(() => pageState(page)).toMatchObject({ username: entry.login, password: entry.password });
  // The fill was served by a fresh worker, without the mark.
  const marks = await Promise.all(extContext.serviceWorkers().map(worker => worker.evaluate(() =>
    (globalThis as unknown as { __qaflMark?: number }).__qaflMark ?? 0).catch(() => -1)));
  expect(marks).toContain(0);
});
