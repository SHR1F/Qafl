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

import { mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { join } from 'node:path';
import { chromium, expect, test as base } from '@playwright/test';
import type { BrowserContext, Page } from '@playwright/test';
import { resetRun, setAutoSignIn } from './helpers';
import { TEST_HOST, readState } from './state';

interface E2EFixtures {
  extContext: BrowserContext;
  sitePage: Page;
}

async function pairViaPopup(context: BrowserContext, extId: string): Promise<void> {
  const popup = await context.newPage();
  try {
    await popup.goto('chrome-extension://' + extId + '/popup.html');
    // Browser 2.0 popup: an unlinked browser shows a Connect button (#state-action);
    // the status dot reports "unlocked" once the fake host has associated.
    const status = popup.locator('#popup-status');
    await expect.poll(() => status.getAttribute('data-status'), { timeout: 15_000 }).not.toBeNull();
    if ((await status.getAttribute('data-status')) === 'unassociated') {
      await popup.locator('#state-action').click();
    }
    await expect.poll(() => status.getAttribute('data-status'), { timeout: 15_000 }).toBe('unlocked');
  } finally {
    await popup.close().catch(() => {});
  }
}

export const test = base.extend<{}, E2EFixtures>({
  extContext: [async ({}, use) => {
    const state = readState();
    // A fresh profile per launch: if a worker ever restarts, its new launch
    // cannot collide with a previous browser still holding the profile lock.
    const userDataDir = join(state.runDir, 'profile-' + process.pid + '-' + Date.now());
    mkdirSync(userDataDir, { recursive: true });
    if (process.platform !== 'win32') {
      const hostsDir = join(userDataDir, 'NativeMessagingHosts');
      mkdirSync(hostsDir, { recursive: true });
      writeFileSync(join(hostsDir, TEST_HOST + '.json'), readFileSync(state.manifestPath, 'utf8'));
    }
    // New headless (full Chromium build) supports extensions and is never
    // window-occluded, which keeps IntersectionObserver visibility stable.
    // QAFL_E2E_HEADED=1 runs a visible browser instead.
    const headed = process.env.QAFL_E2E_HEADED === '1';
    const context = await chromium.launchPersistentContext(userDataDir, {
      ...(headed ? { headless: false } : { channel: 'chromium', headless: true }),
      viewport: { width: 1100, height: 800 },
      ignoreHTTPSErrors: true,
      args: [
        '--disable-extensions-except=' + state.extDir,
        '--load-extension=' + state.extDir,
        '--ignore-certificate-errors',
        '--host-resolver-rules=MAP login.qafl.test 127.0.0.1,MAP shop.qafl.test 127.0.0.1,MAP idp.qafl-auth.test 127.0.0.1,'
          + 'MAP *.qafl.test 127.0.0.1,MAP *.qafl-auth.test 127.0.0.1',
        '--no-first-run',
        '--no-default-browser-check',
      ],
    });
    try {
      await pairViaPopup(context, state.extId);
      // Fill tests check the filled form, so a pick must not submit it.
      await setAutoSignIn(context, false);
      await use(context);
    } finally {
      await context.close().catch(() => {});
    }
  }, { scope: 'worker' }],
  sitePage: async ({ extContext }, use) => {
    resetRun();
    const page = await extContext.newPage();
    try {
      await use(page);
    } finally {
      await page.close().catch(() => {});
    }
  },
});

export { expect };
