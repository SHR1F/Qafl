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
import { clickFieldIcon, menuFrame, resetPageEvents, setAutoSignIn, siteUrl } from './helpers';
import { passwordFor, REAL_SITES } from './realSites';
import type { RealSite } from './realSites';
import { e2eDir } from './state';

/**
 * Every site fixture, two runs each, with "Sign in automatically" on:
 *
 * - pick: open the menu on the first step and pick the second saved
 *   account. Done when the page says that account signed in.
 * - typed: type the second account, press the page's own Next, then open
 *   the menu on the password field. Only that account may be offered.
 *
 * Results go to e2e/test-results/screens/site-fixtures/results.{json,md}. The last test
 * holds the targets: wrong account offered first or filled 0, right
 * account filled 100%, full sign-in completed at least 95%.
 */

interface SiteResult {
  site: string;
  name: string;
  shapes: string;
  pickSignedIn: string;
  pickCompleted: boolean;
  pickRight: boolean;
  typedOffered: string;
  typedRight: boolean;
  wrong: boolean;
  notes: string[];
}

const results: SiteResult[] = [];
const OUT = join(e2eDir, 'test-results', 'screens', 'site-fixtures');

function normal(value: string): string {
  return value.trim().toLowerCase().replace(/\s+/g, '');
}

interface Opened { top: Page; page: Page; holder: Page | Frame }

async function open(top: Page, site: RealSite): Promise<Opened> {
  await top.goto(siteUrl(site.host, site.start));
  let page = top;
  if (site.opener) {
    if (site.popup) {
      const popup = top.context().waitForEvent('page');
      await top.locator(site.opener).click();
      page = await popup;
      await page.waitForLoadState('domcontentloaded');
    } else {
      await top.locator(site.opener).click();
    }
  }
  let holder: Page | Frame = page;
  if (site.frame) {
    const handle = await page.locator(site.frame).elementHandle();
    const frame = await handle?.contentFrame();
    if (!frame) throw new Error('No sign-in frame');
    await frame.waitForLoadState('domcontentloaded');
    holder = frame;
  }
  await holder.locator(site.identifier).first().waitFor({ state: 'visible', timeout: 15_000 });
  return { top, page, holder };
}

/** Who the page says signed in ('' while nobody has). */
async function signedIn(top: Page, holder: Page | Frame): Promise<string> {
  for (const target of [top, holder]) {
    const who = await target.evaluate(() => {
      if (location.pathname.endsWith('/welcome.html')) return new URLSearchParams(location.search).get('account') ?? '';
      try {
        return (JSON.parse(document.getElementById('state')?.textContent || '{}') as { signedIn?: string }).signedIn ?? '';
      } catch {
        return '';
      }
    }).catch(() => '');
    if (who) return who;
  }
  return '';
}

async function waitSignedIn(top: Page, holder: Page | Frame, ms: number): Promise<string> {
  const until = Date.now() + ms;
  while (Date.now() < until) {
    const who = await signedIn(top, holder);
    if (who) return who;
    await top.waitForTimeout(250);
  }
  return '';
}

/** Pick a row in the open menu (and confirm it in a frame from another site). */
async function pick(page: Page, text: string): Promise<void> {
  const menu = await menuFrame(page);
  const row = menu.locator('.entry-row', { hasText: text }).first();
  await expect(row).toBeVisible({ timeout: 10_000 });
  await page.waitForTimeout(400);
  await row.click();
  const confirm = menu.locator('.confirm-fill');
  if (await confirm.isVisible({ timeout: 800 }).catch(() => false)) await confirm.click();
}

async function passwordValue(holder: Page | Frame, site: RealSite): Promise<string> {
  return holder.locator(site.password).first().inputValue({ timeout: 2000 }).catch(() => '');
}

test.describe.configure({ mode: 'serial' });

test.beforeAll(async ({ extContext }) => {
  await setAutoSignIn(extContext, true);
});

test.afterAll(async ({ extContext }) => {
  await setAutoSignIn(extContext, false);
});

for (const site of REAL_SITES) {
  test(`site: ${site.name}`, async ({ sitePage, extContext }) => {
    test.setTimeout(120_000);
    await resetPageEvents(extContext);
    const saved = site.saved ?? site.accounts;
    const right = normal(site.accounts[1]);
    const other = normal(site.accounts[0]);
    const result: SiteResult = {
      site: site.id, name: site.name, shapes: site.shapes.join(', '), pickSignedIn: '', pickCompleted: false,
      pickRight: false, typedOffered: '', typedRight: false, wrong: false, notes: [],
    };
    results.push(result);

    // Run 1: one pick on the first step.
    try {
      const opened = await open(sitePage, site);
      await clickFieldIcon(opened.page, opened.holder.locator(site.identifier).first(), opened.holder);
      await pick(opened.page, saved[1]);
      const who = await waitSignedIn(opened.top, opened.holder, 25_000);
      result.pickSignedIn = who;
      result.pickCompleted = who === right;
      if (who === other) result.wrong = true;
      if (who) {
        result.pickRight = who === right;
      } else {
        const value = await passwordValue(opened.holder, site);
        result.pickRight = value === passwordFor(site, 1);
        if (value === passwordFor(site, 0)) result.wrong = true;
        result.notes.push(site.stopsBecause ?? 'pick: did not finish signing in');
      }
      if (opened.page !== opened.top) await opened.page.close().catch(() => {});
    } catch (error) {
      result.notes.push('pick: ' + (error instanceof Error ? error.message.split('\n')[0] : String(error)));
    }

    // Run 2: the account typed by hand, then the menu on the password field.
    try {
      const page = await sitePage.context().newPage();
      try {
        const opened = await open(page, site);
        const field = opened.holder.locator(site.identifier).first();
        await field.click();
        await opened.page.keyboard.type(site.accounts[1]);
        if (site.next) await opened.holder.locator(site.next).first().click();
        let holder = opened.holder;
        if (site.shapes.includes('two-page')) {
          await opened.page.waitForLoadState('domcontentloaded');
          holder = opened.page;
        }
        await holder.locator(site.password).first().waitFor({ state: 'visible', timeout: 15_000 });
        await clickFieldIcon(opened.page, holder.locator(site.password).first(), holder);
        const menu = await menuFrame(opened.page);
        await menu.locator('.entry-row, .account-none, .empty').first().waitFor({ timeout: 10_000 });
        const rows = await menu.locator('.entry-row').allInnerTexts();
        const none = await menu.locator('.account-none').count();
        if (none) result.typedOffered = 'none: ' + (await menu.locator('.account-none').innerText());
        else if (!rows.length) result.typedOffered = 'no rows';
        else if (rows[0].includes(saved[1])) result.typedOffered = rows.length === 1 ? 'only the right account' : `right first (${rows.length})`;
        else {
          result.typedOffered = 'WRONG account first';
          result.wrong = true;
        }
        if (rows.length && rows[0].includes(saved[1])) {
          await pick(opened.page, saved[1]);
          const who = await waitSignedIn(opened.top, holder, 20_000);
          if (who === other) result.wrong = true;
          result.typedRight = who === right
            || (!who && await passwordValue(holder, site) === passwordFor(site, 1));
          if (!result.typedRight) result.notes.push('typed: the right password did not land');
        }
        if (opened.page !== opened.top) await opened.page.close().catch(() => {});
      } finally {
        await page.close().catch(() => {});
      }
    } catch (error) {
      result.notes.push('typed: ' + (error instanceof Error ? error.message.split('\n')[0] : String(error)));
    }
  });
}

test('site fixtures: targets', async () => {
  mkdirSync(OUT, { recursive: true });
  const wrong = results.filter(result => result.wrong);
  const right = results.filter(result => result.pickRight && result.typedRight);
  const completed = results.filter(result => result.pickCompleted);
  const rows = results.map(result => `| ${result.name} | ${result.shapes} | ${result.pickCompleted ? 'yes' : 'no'} | `
    + `${result.typedOffered || '-'} | ${result.pickRight && result.typedRight ? 'yes' : 'no'} | ${result.wrong ? 'YES' : 'no'} | `
    + `${result.notes.join('; ').replace(/\|/g, '/') || ''} |`);
  const summary = [
    `Sites: ${results.length}. Wrong account offered first or filled: ${wrong.length}. `
      + `Right account filled: ${right.length}/${results.length}. `
      + `Full sign-in completed: ${completed.length}/${results.length} (${((completed.length / results.length) * 100).toFixed(1)}%).`,
    '',
    '| Site | Shape | Signed in after one pick | Typed account: menu offered | Right account filled | Wrong account | Notes |',
    '|---|---|---|---|---|---|---|',
    ...rows,
  ].join('\n');
  writeFileSync(join(OUT, 'results.json'), JSON.stringify(results, null, 2));
  writeFileSync(join(OUT, 'results.md'), summary + '\n');
  console.log('\n' + summary);
  expect(results).toHaveLength(REAL_SITES.length);
  expect(wrong.map(result => result.name), 'wrong account offered first or filled').toEqual([]);
  expect(right.length, 'right account filled on every site').toBe(results.length);
  expect(completed.length / results.length, 'full sign-in completed').toBeGreaterThanOrEqual(0.95);
});
