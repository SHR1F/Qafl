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

import { appendFileSync, existsSync, readFileSync, readdirSync } from 'node:fs';
import { join } from 'node:path';
import type { Frame, Page } from '@playwright/test';
import { expect, test } from './fixtures';
import {
  clickFieldIcon, expectNoMenuFrame, fixtureUrl, menuFrame, pageState, pickMenuLogin, resetPageEvents,
  totpCodesAround, vaultEntry,
} from './helpers';
import { e2eDir, readState } from './state';

/**
 * The real-world fill corpus (e2e/fixtures/corpus). Every page reproduces
 * the structure of a common sign-in page, with React, Vue or Angular
 * owning the inputs where the original does. Each test takes the path a
 * person takes (hover the field, click the Qafl icon, choose in the menu)
 * and checks both the field values and what the page's own code received.
 *
 * A page that the extension cannot handle yet carries `"known": "<why>"`
 * in its manifest; it runs as an expected failure and counts against the
 * score. The summary at the end prints the score and requires 95 %.
 */

interface Manifest {
  title: string;
  framework: string;
  flow: 'login' | 'identifier-first' | 'otp' | 'signup' | 'change-password';
  icon: string;
  icon2?: string;
  next?: string;
  open?: string;
  frame?: string;
  entryHost?: string;
  /** The form is in a frame from another site: the menu asks before filling. */
  crossOrigin?: boolean;
  fields: Record<string, string>;
  state: string[];
  note?: string;
  known?: string;
}

const LOGIN_HOST = 'login.qafl.test';
const CORPUS_DIR = join(e2eDir, 'fixtures', 'corpus');

const pages = readdirSync(CORPUS_DIR).filter(name => name.endsWith('.html')).sort().map(file => {
  const html = readFileSync(join(CORPUS_DIR, file), 'utf8');
  const match = /<script type="application\/json" id="qafl-fixture">([\s\S]*?)<\/script>/.exec(html);
  if (!match) throw new Error('Corpus page without a manifest: ' + file);
  return { file, manifest: JSON.parse(match[1]) as Manifest };
});

// Results go to a file in this run's directory: Playwright starts a fresh
// worker process after an unexpected failure, so module state would not
// see the whole run.
const resultsFile = () => join(readState().runDir, 'corpus-results.jsonl');

function record(file: string, passed: boolean): void {
  appendFileSync(resultsFile(), JSON.stringify({ file, passed }) + '\n');
}

function recorded(): Map<string, boolean> {
  const results = new Map<string, boolean>();
  if (!existsSync(resultsFile())) return results;
  for (const line of readFileSync(resultsFile(), 'utf8').split('\n').filter(Boolean)) {
    const { file, passed } = JSON.parse(line) as { file: string; passed: boolean };
    results.set(file, passed);
  }
  return results;
}

test.beforeEach(async ({ extContext }) => {
  await resetPageEvents(extContext);
});

// Recorded after each page, also when it timed out or failed.
test.afterEach(async ({}, testInfo) => {
  const file = testInfo.title.split(':')[0];
  if (pages.some(page => page.file === file)) record(file, testInfo.status === 'passed');
});

async function frameOf(page: Page, manifest: Manifest): Promise<Page | Frame> {
  if (!manifest.frame) return page;
  const element = page.locator(manifest.frame);
  await expect(element).toBeVisible();
  const handle = await element.elementHandle();
  const frame = await handle?.contentFrame();
  if (!frame) throw new Error('No frame behind ' + manifest.frame);
  await frame.waitForLoadState('domcontentloaded');
  return frame;
}

async function pickGenerated(page: Page): Promise<void> {
  const frame = await menuFrame(page);
  const row = frame.locator('.generated-main');
  await expect(row).toBeVisible();
  await page.waitForTimeout(400);
  await row.click();
}

async function pickCode(page: Page): Promise<void> {
  const frame = await menuFrame(page);
  const button = frame.locator('.fill-code');
  await expect(button).toBeVisible();
  await page.waitForTimeout(400);
  await button.click();
}

async function valueOf(target: Page | Frame, selector: string): Promise<string> {
  const values = await target.locator(selector).evaluateAll(elements =>
    elements.map(element => (element as HTMLInputElement).value));
  return values.join('');
}

async function expectValues(
  target: Page | Frame, fields: Record<string, string>, expected: Record<string, string>, why: string,
): Promise<void> {
  for (const [key, value] of Object.entries(expected)) {
    await expect.poll(() => valueOf(target, fields[key]), { message: why + ': field ' + key }).toBe(value);
  }
  await expect.poll(() => pageState(target), { message: why + ': page state' }).toMatchObject(expected);
}

for (const { file, manifest } of pages) {
  test(`${file}: ${manifest.title}`, async ({ sitePage: page }) => {
    if (manifest.known) test.fail(true, manifest.known);
    {
      const entry = vaultEntry(manifest.entryHost ?? LOGIN_HOST);
      await page.goto(fixtureUrl(LOGIN_HOST, 'corpus/' + file));
      if (manifest.open) await page.locator(manifest.open).click();
      const target = await frameOf(page, manifest);
      const why = manifest.title;

      switch (manifest.flow) {
        case 'login': {
          await clickFieldIcon(page, target.locator(manifest.icon).first(), target);
          await pickMenuLogin(page, entry.login);
          if (manifest.crossOrigin) {
            const menu = await menuFrame(page);
            await expect(menu.locator('.cross-notice')).toContainText(manifest.entryHost ?? '');
            // Nothing is filled before the person confirms the other site.
            await page.waitForTimeout(300);
            expect(await valueOf(target, manifest.fields.password)).toBe('');
            await menu.locator('.confirm-fill').click();
          }
          const expected: Record<string, string> = {};
          if (manifest.fields.username) expected.username = entry.login;
          expected.password = entry.password;
          await expectValues(target, manifest.fields, expected, why);
          await page.waitForTimeout(500);
          await expectNoMenuFrame(page);
          break;
        }
        case 'identifier-first': {
          await clickFieldIcon(page, target.locator(manifest.icon).first(), target);
          await pickMenuLogin(page, entry.login);
          await expect.poll(() => pageState(target), { message: why + ': step 1' })
            .toMatchObject({ username: entry.login });
          await target.locator(manifest.next!).click();
          await clickFieldIcon(page, target.locator(manifest.icon2!).first(), target);
          await pickMenuLogin(page, entry.login);
          await expect.poll(() => valueOf(target, manifest.icon2!), { message: why + ': step 2 field' })
            .toBe(entry.password);
          await expect.poll(() => pageState(target), { message: why + ': step 2 state' })
            .toMatchObject({ username: entry.login, password: entry.password });
          break;
        }
        case 'otp': {
          if (!entry.totpSecret) throw new Error('OTP pages need an entry with a TOTP secret');
          await clickFieldIcon(page, target.locator(manifest.icon).first(), target);
          await pickCode(page);
          await expect.poll(async () => {
            const code = await valueOf(target, manifest.fields.otp);
            return totpCodesAround(entry.totpSecret!).includes(code) ? 'a current code' : code;
          }, { message: why + ': code field' }).toBe('a current code');
          const code = await valueOf(target, manifest.fields.otp);
          await expect.poll(() => pageState(target), { message: why + ': page state' }).toMatchObject({ otp: code });
          break;
        }
        case 'signup': {
          await clickFieldIcon(page, target.locator(manifest.fields.new), target);
          await pickGenerated(page);
          await expect.poll(() => valueOf(target, manifest.fields.new), { message: why + ': new password' })
            .toMatch(/^.{12,}$/);
          const generated = await valueOf(target, manifest.fields.new);
          await expectValues(target, manifest.fields, { new: generated, confirm: generated }, why);
          // The sign-up's email field is not a login field to overwrite.
          expect(await valueOf(target, manifest.fields.email)).toBe('');
          break;
        }
        case 'change-password': {
          await clickFieldIcon(page, target.locator(manifest.fields.current), target);
          await pickMenuLogin(page, entry.login);
          // A saved login goes into the current-password field only.
          await expectValues(target, manifest.fields, { current: entry.password, new: '', confirm: '' }, why + ' (saved login)');
          await clickFieldIcon(page, target.locator(manifest.fields.new), target);
          await pickGenerated(page);
          await expect.poll(() => valueOf(target, manifest.fields.new)).toMatch(/^.{12,}$/);
          const generated = await valueOf(target, manifest.fields.new);
          await expectValues(target, manifest.fields, { current: entry.password, new: generated, confirm: generated },
            why + ' (generated)');
          break;
        }
      }
    }
  });
}

test.afterAll(() => {
  const results = recorded();
  // Only the worker that ran the last page sees every result.
  if (results.size < pages.length) return;
  const passed = [...results.values()].filter(Boolean).length;
  const score = passed / pages.length;
  const failed = [...results].filter(([, ok]) => !ok).map(([file]) => file);
  console.log(`Fill corpus: ${passed}/${pages.length} pages filled correctly (${(score * 100).toFixed(1)} %)`
    + (failed.length ? '. Not yet: ' + failed.join(', ') : ''));
  expect(pages.length, 'the corpus has at least 40 pages').toBeGreaterThanOrEqual(40);
  expect(score, 'at least 95 % of the corpus fills correctly').toBeGreaterThanOrEqual(0.95);
});
