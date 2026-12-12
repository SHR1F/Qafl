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

import { createHmac } from 'node:crypto';
import { readFileSync, writeFileSync } from 'node:fs';
import { expect } from '@playwright/test';
import type { Frame, Locator, Page } from '@playwright/test';
import { readState } from './state';

export interface VaultEntry {
  uuid: string;
  name: string;
  host: string;
  login: string;
  password: string;
  totpSecret?: string;
}

export function siteUrl(host: string, path: string): string {
  return `https://${host}:${readState().port}${path}`;
}

export function vaultEntry(host: string): VaultEntry {
  const vault = JSON.parse(readFileSync(readState().vaultPath, 'utf8')) as { entries: VaultEntry[] };
  const entry = vault.entries.find(candidate => candidate.host === host);
  if (!entry) throw new Error('No e2e vault entry for ' + host);
  return entry;
}

export interface HostLogEntry {
  ts: number;
  action: string;
  url?: string;
  login?: string;
  uuid?: string | null;
  id?: string;
  origin?: string;
  errorCode?: number;
}

export function hostLog(): HostLogEntry[] {
  try {
    return readFileSync(readState().hostLog, 'utf8')
      .split('\n').filter(Boolean)
      .flatMap(line => {
        try {
          return [JSON.parse(line) as HostLogEntry];
        } catch {
          return [];
        }
      });
  } catch {
    return [];
  }
}

export function hostLogText(): string {
  try {
    return readFileSync(readState().hostLog, 'utf8');
  } catch {
    return '';
  }
}

let controlEpoch = 1;

/** Rewrites the fake-host control file; every write changes the host's latch. */
export function setHostLocked(locked: boolean): void {
  writeFileSync(readState().controlPath, JSON.stringify({ locked, epoch: Date.now() * 1000 + ++controlEpoch }) + '\n');
}

export function resetRun(): void {
  writeFileSync(readState().hostLog, '');
  setHostLocked(false);
}

export async function waitForHostLog(predicate: (entry: HostLogEntry) => boolean): Promise<void> {
  await expect.poll(() => hostLog().some(predicate), { timeout: 10_000 }).toBe(true);
}

// --- Accessibility-tree probes (the badge and save card live in closed
// shadow DOM, which page JS and locators cannot pierce, but the AX tree
// the browser builds for assistive technology includes them). ---

interface AxNode {
  role?: { value?: string };
  name?: { value?: string };
  backendDOMNodeId?: number;
}

async function axNodes(target: Page | Frame): Promise<AxNode[]> {
  const anyTarget = target as Page & Frame;
  const context = typeof anyTarget.page === 'function' ? anyTarget.page().context() : anyTarget.context();
  const session = await context.newCDPSession(target as Page);
  try {
    await session.send('Accessibility.enable');
    const tree = await session.send('Accessibility.getFullAXTree') as { nodes?: AxNode[] };
    return tree.nodes ?? [];
  } finally {
    await session.detach().catch(() => {});
  }
}

export async function axButtonVisible(target: Page | Frame, name: string): Promise<boolean> {
  return (await axNodes(target)).some(node => node.role?.value === 'button' && node.name?.value === name);
}

export async function badgeVisible(target: Page | Frame): Promise<boolean> {
  return axButtonVisible(target, 'Open Qafl autofill');
}

export async function expectBadgeVisible(target: Page | Frame): Promise<void> {
  await expect.poll(() => badgeVisible(target), { timeout: 10_000 }).toBe(true);
}

export async function expectBadgeHidden(target: Page | Frame): Promise<void> {
  await expect.poll(() => badgeVisible(target), { timeout: 10_000 }).toBe(false);
}

/** Clicks a button found in the AX tree by the coordinates of its real box. */
export async function clickAxButton(page: Page, name: string): Promise<void> {
  const session = await page.context().newCDPSession(page);
  try {
    await session.send('Accessibility.enable');
    await session.send('DOM.enable');
    const tree = await session.send('Accessibility.getFullAXTree') as { nodes?: AxNode[] };
    const node = (tree.nodes ?? []).find(candidate =>
      candidate.role?.value === 'button' && candidate.name?.value === name && candidate.backendDOMNodeId !== undefined);
    if (!node?.backendDOMNodeId) throw new Error('AX button not found: ' + name);
    const model = await session.send('DOM.getBoxModel', { backendNodeId: node.backendDOMNodeId }) as {
      model?: { content?: number[]; border?: number[] };
    };
    const quad = model.model?.content ?? model.model?.border;
    if (!quad || quad.length < 8) throw new Error('No box for AX button: ' + name);
    const x = (quad[0] + quad[2] + quad[4] + quad[6]) / 4;
    const y = (quad[1] + quad[3] + quad[5] + quad[7]) / 4;
    await page.mouse.click(x, y);
  } finally {
    await session.detach().catch(() => {});
  }
}

// --- Badge clicking by coordinates ---

interface BadgeClickOptions {
  /** Element the badge anchors to (the last code box for split OTP fields). */
  anchor?: Locator;
  /** The iframe element in the top page when the field is in a subframe. */
  frameElement?: Locator;
}

/**
 * Clicks where the badge is rendered for `field`: inside the field when it
 * has room (padding >= 28px), otherwise just outside its right edge; for a
 * split code group the anchor is the last box. Coordinates are derived from
 * the rendered field, then a real trusted mouse click is issued.
 */
export async function clickBadge(page: Page, field: Locator, options: BadgeClickOptions = {}): Promise<void> {
  const anchor = options.anchor ?? field;
  const info = await anchor.evaluate(element => {
    const rect = element.getBoundingClientRect();
    const computed = getComputedStyle(element);
    return {
      left: rect.left, top: rect.top, right: rect.right, height: rect.height,
      direction: computed.direction, paddingLeft: computed.paddingLeft,
      paddingRight: computed.paddingRight, innerWidth: window.innerWidth,
    };
  });
  const rtl = info.direction === 'rtl';
  const edge = Number.parseFloat(rtl ? info.paddingLeft : info.paddingRight) || 0;
  const outside = edge < 28 && (rtl ? info.left >= 28 : info.right <= info.innerWidth - 28);
  const inset = outside ? -27 : Math.min(10, Math.max(3, edge - 26));
  let x = (rtl ? info.left + inset : info.right - 24 - inset) + 12;
  let y = info.top + (info.height - 24) / 2 + 12;
  if (options.frameElement) {
    const box = await options.frameElement.boundingBox();
    const client = await options.frameElement.evaluate(element => ({
      left: element.clientLeft, top: element.clientTop,
    }));
    if (!box) throw new Error('Frame element has no bounding box');
    x += box.x + client.left;
    y += box.y + client.top;
  }
  await page.mouse.click(x, y);
}

// --- Inline menu (real frame in the browser frame tree) ---

export async function menuFrame(page: Page): Promise<Frame> {
  await expect.poll(() => page.frames().filter(frame => frame.url().includes('/menu.html')).length,
    { timeout: 10_000 }).toBeGreaterThan(0);
  const frame = page.frames().find(candidate => candidate.url().includes('/menu.html'));
  if (!frame) throw new Error('Menu frame missing');
  return frame;
}

export async function expectNoMenuFrame(page: Page): Promise<void> {
  await expect.poll(() => page.frames().some(frame => frame.url().includes('/menu.html')),
    { timeout: 10_000 }).toBe(false);
}

export async function menuText(page: Page): Promise<string> {
  const frame = await menuFrame(page);
  return frame.locator('body').innerText();
}

export async function clickMenuEntry(page: Page, username: string): Promise<void> {
  await menuFrame(page);
  // The content script ignores menu clicks sooner than 500ms after the menu
  // appears (anti-clickjacking gate) and keeps the menu open, so poll-click
  // until a click is honoured and the menu closes.
  await expect.poll(async () => {
    const frame = page.frames().find(candidate => candidate.url().includes('/menu.html'));
    if (!frame) return true;
    await frame.getByText(username, { exact: true }).first().click({ timeout: 2000 }).catch(() => {});
    return !page.frames().some(candidate => candidate.url().includes('/menu.html'));
  }, { timeout: 10_000, intervals: [100, 250, 500, 1000] }).toBe(true);
}

// --- Content-script PageEvents, captured in the service worker ---
// The content script reports detection and login outcomes to the background
// as fire-and-forget PageEvents (contract.ts). Tests install a passive
// listener in the extension service worker so those events are observable
// without depending on the background worker's handling of them.

export interface CapturedPageEvent {
  type: string;
  intent?: string;
  kinds?: string[];
  url?: string;
  username?: string;
  frameUrl?: string;
  frameId?: number;
}

const PAGE_EVENT_TYPES = ['fieldsDetected', 'identifierEntered', 'loginSubmitted', 'loginSucceeded', 'loginFailed'];

async function serviceWorker(context: import('@playwright/test').BrowserContext) {
  const existing = context.serviceWorkers()[0];
  if (existing) return existing;
  return context.waitForEvent('serviceworker', { timeout: 15_000 });
}

/**
 * Turn "Sign in automatically" on or off. The fill tests keep it off, so a
 * pick fills and leaves the form on the page for them to check; the
 * auto-sign-in tests turn it on.
 */
export async function setAutoSignIn(context: import('@playwright/test').BrowserContext, on: boolean): Promise<void> {
  const worker = await serviceWorker(context);
  await worker.evaluate(async value => {
    const data = await chrome.storage.sync.get('settings');
    const settings = (data.settings ?? {}) as Record<string, unknown>;
    await chrome.storage.sync.set({ settings: { ...settings, autoSignIn: value } });
  }, on);
}

/** Settings → Language: 'auto' (the browser's language), 'en' or 'ar'. */
export async function setLanguageSetting(
  context: import('@playwright/test').BrowserContext, language: 'auto' | 'en' | 'ar',
): Promise<void> {
  const worker = await serviceWorker(context);
  await worker.evaluate(async value => {
    const data = await chrome.storage.sync.get('settings');
    const settings = (data.settings ?? {}) as Record<string, unknown>;
    await chrome.storage.sync.set({ settings: { ...settings, language: value } });
  }, language);
}

export async function resetPageEvents(context: import('@playwright/test').BrowserContext): Promise<void> {
  const worker = await serviceWorker(context);
  await worker.evaluate(types => {
    const store = globalThis as unknown as { __qaflPageEvents?: unknown[]; __qaflCapture?: boolean };
    store.__qaflPageEvents = [];
    if (!store.__qaflCapture) {
      store.__qaflCapture = true;
      chrome.runtime.onMessage.addListener((message: { type?: string }, sender) => {
        if ((types as string[]).includes(message?.type ?? '')) {
          store.__qaflPageEvents?.push({
            ...message, frameUrl: sender.url, frameId: sender.frameId,
          });
        }
      });
    }
  }, PAGE_EVENT_TYPES);
}

export async function capturedPageEvents(
  context: import('@playwright/test').BrowserContext,
): Promise<CapturedPageEvent[]> {
  const worker = await serviceWorker(context);
  return worker.evaluate(() =>
    (globalThis as unknown as { __qaflPageEvents?: CapturedPageEvent[] }).__qaflPageEvents ?? []);
}

export async function waitForPageEvent(
  context: import('@playwright/test').BrowserContext,
  type: string,
  predicate: (event: CapturedPageEvent) => boolean = () => true,
): Promise<void> {
  await expect.poll(async () =>
    (await capturedPageEvents(context)).some(event => event.type === type && predicate(event)),
  { timeout: 10_000 }).toBe(true);
}

/**
 * Sends a BackgroundEvent ('fill' / 'fillGenerated') to a tab frame (the
 * top frame by default; pass the frameId captured from a PageEvent sender
 * for subframes) from the service worker, exactly as the background worker
 * would after a popup/menu fill.
 */
export async function sendFillToTab(
  context: import('@playwright/test').BrowserContext,
  tabUrlPart: string,
  message: Record<string, unknown>,
  frameId = 0,
): Promise<boolean> {
  const worker = await serviceWorker(context);
  return worker.evaluate(async ({ tabUrlPart, message, frameId }) => {
    const tabs = await chrome.tabs.query({});
    const tab = tabs.find(candidate => candidate.url?.includes(tabUrlPart));
    if (!tab?.id) return false;
    return chrome.tabs.sendMessage(tab.id, message, { frameId })
      .then(() => true).catch(() => false);
  }, { tabUrlPart, message, frameId });
}

// --- TOTP expectation (RFC 6238, computed independently of the fake host) ---

function base32Decode(value: string): Buffer {
  const alphabet = 'ABCDEFGHIJKLMNOPQRSTUVWXYZ234567';
  const bits: number[] = [];
  for (const char of value.toUpperCase().replace(/=+$/, '')) {
    const digit = alphabet.indexOf(char);
    if (digit < 0) throw new Error('Invalid base32 secret in e2e fixture');
    for (let i = 4; i >= 0; i--) bits.push((digit >> i) & 1);
  }
  const bytes: number[] = [];
  for (let i = 0; i + 8 <= bits.length; i += 8) {
    bytes.push(bits.slice(i, i + 8).reduce((acc, bit) => (acc << 1) | bit, 0));
  }
  return Buffer.from(bytes);
}

export function totpCode(secret: string, at: number): string {
  const counter = Math.floor(at / 30000);
  const message = Buffer.alloc(8);
  message.writeBigUInt64BE(BigInt(counter));
  const digest = createHmac('sha1', base32Decode(secret)).update(message).digest();
  const offset = digest[digest.length - 1] & 0x0f;
  // Dynamic truncation masks the high bit, per RFC 4226.
  const value = (((digest[offset] & 0x7f) << 24) | (digest[offset + 1] << 16)
    | (digest[offset + 2] << 8) | digest[offset + 3]) % 1000000;
  return String(value).padStart(6, '0');
}

export function totpCodesAround(secret: string, at = Date.now()): string[] {
  return [at - 30000, at, at + 30000].map(instant => totpCode(secret, instant));
}

// --- Real icon-and-menu fills (the path a person takes) ---

/** The URL of a page in the real-world fill corpus (e2e/fixtures). */
export function fixtureUrl(host: string, name: string): string {
  return siteUrl(host, '/fixtures/' + name);
}

/**
 * Hover a field so its Qafl icon shows, then click the icon with a real,
 * trusted mouse click. The icon host is a light-DOM element the page can
 * see (its button sits in a closed shadow root), so its box is readable;
 * `frame` is the frame that holds the field (the page itself by default).
 */
export async function clickFieldIcon(page: Page, field: Locator, frame: Page | Frame = page): Promise<void> {
  await field.scrollIntoViewIfNeeded();
  await field.hover();
  // The field's box and the icon's box are both reported in page
  // coordinates, so frames need no offset arithmetic here. Another field
  // that keeps focus also shows its icon, so take the one on this field.
  const icons = frame.locator('[data-qafl-field-icon]').filter({ visible: true });
  const found: { box?: { x: number; y: number; width: number; height: number } } = {};
  await expect.poll(async () => {
    const fieldBox = await field.boundingBox();
    if (!fieldBox) return false;
    for (const icon of await icons.all()) {
      const candidate = await icon.boundingBox();
      if (!candidate) continue;
      const centreY = candidate.y + candidate.height / 2;
      if (centreY >= fieldBox.y && centreY <= fieldBox.y + fieldBox.height) {
        found.box = candidate;
        return true;
      }
    }
    return false;
  }, { message: 'the Qafl icon shows on the field', timeout: 10_000 }).toBe(true);
  const box = found.box;
  if (!box) throw new Error('Field icon has no box');
  await page.mouse.move(box.x + box.width / 2, box.y + box.height / 2);
  await page.mouse.click(box.x + box.width / 2, box.y + box.height / 2);
}

/**
 * Pick a login in the open inline menu by its username, with a real click.
 * The menu ignores clicks sooner than 300 ms after it appears (the
 * clickjacking guard), so wait for that before clicking once.
 */
export async function pickMenuLogin(page: Page, username: string): Promise<void> {
  const frame = await menuFrame(page);
  const row = frame.locator('.entry-row', { hasText: username }).first();
  await expect(row).toBeVisible({ timeout: 10_000 });
  await page.waitForTimeout(400);
  await row.click();
}

/** The page's own record of what its framework state holds (#state JSON). */
export async function pageState(target: Page | Frame): Promise<Record<string, string>> {
  const text = await target.locator('#state').textContent({ timeout: 5_000 }).catch(() => '');
  try {
    return JSON.parse(text || '{}') as Record<string, string>;
  } catch {
    return {};
  }
}
