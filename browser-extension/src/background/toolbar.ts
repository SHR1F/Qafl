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

import type { SessionState } from '../shared/contract';
import type { UiLanguage } from '../shared/language';
import { hostOf } from '../shared/psl';

/**
 * The toolbar button tells the state at a glance: the locked or
 * disconnected icon when the vault cannot fill, and, when it can, the
 * number of saved logins for the page in the tab (nothing when there are
 * none). The count is a number only; no name, account or secret is shown.
 *
 * The toolbar never asks the vault itself: asking for a site's logins can
 * make the desktop show its access dialog, so a count is shown only when
 * the extension already asked for its own reasons (a page with a sign-in
 * form, or the popup).
 */

export type ToolbarLook = 'ready' | 'locked' | 'disconnected';

export interface ToolbarDeps {
  state(): SessionState;
  language(): Promise<UiLanguage>;
  setIcon(look: ToolbarLook): Promise<void>;
  setBadge(tabId: number, text: string): Promise<void>;
  setTitle(tabId: number | undefined, title: string): Promise<void>;
}

const TITLES = {
  en: {
    ready: 'Qafl Browser',
    one: 'Qafl: 1 login for {site}',
    many: 'Qafl: {count} logins for {site}',
    locked: 'Qafl is locked',
    disconnected: 'Qafl for desktop is not connected',
  },
  ar: {
    ready: 'قفل للمتصفح',
    one: 'قفل: بيانات دخول واحدة لموقع {site}',
    many: 'قفل: {count} من بيانات الدخول لموقع {site}',
    locked: 'قفل مقفل',
    disconnected: 'قفل لسطح المكتب غير متصل',
  },
} as const;

function lookOf(state: SessionState): ToolbarLook {
  if (state.connection.kind === 'unlocked') return 'ready';
  if (state.connection.kind === 'locked') return 'locked';
  return 'disconnected';
}

/** Shown on the button: up to 9, then "9+". */
export function badgeText(count: number): string {
  if (!Number.isFinite(count) || count <= 0) return '';
  return count > 9 ? '9+' : String(Math.trunc(count));
}

export class Toolbar {
  private look: ToolbarLook | undefined;
  private stateSeq = 0;
  /** Tabs that show a count, with the page it is for. */
  private readonly counted = new Map<number, string>();

  constructor(private readonly deps: ToolbarDeps) {}

  private async titles() {
    return TITLES[await this.deps.language().catch((): UiLanguage => 'en')];
  }

  /** The vault's state changed: new icon; counts go when it can no longer fill. */
  async stateChanged(): Promise<void> {
    const look = lookOf(this.deps.state());
    if (look === this.look) return;
    const seq = ++this.stateSeq;
    this.look = look;
    const titles = await this.titles();
    if (seq !== this.stateSeq) return;
    await this.deps.setIcon(look).catch(() => {});
    if (seq !== this.stateSeq) return;
    await this.deps.setTitle(undefined, titles[look]).catch(() => {});
    if (seq !== this.stateSeq) return;
    if (look !== 'ready') {
      for (const tabId of [...this.counted.keys()]) {
        if (seq !== this.stateSeq) return;
        await this.clear(tabId, titles[look]);
      }
    }
  }

  /** The extension learned how many logins the page in a tab has. */
  async loginCount(tabId: number, url: string, count: number): Promise<void> {
    if (lookOf(this.deps.state()) !== 'ready') return;
    const seq = this.stateSeq;
    const titles = await this.titles();
    // Re-check after the async language read so a lock/disconnect mid-flight is never overwritten.
    if (seq !== this.stateSeq || lookOf(this.deps.state()) !== 'ready') return;
    let site = '';
    try {
      site = hostOf(url).replace(/^www\./, '');
    } catch {
      site = '';
    }
    if (count > 0) this.counted.set(tabId, url);
    else this.counted.delete(tabId);
    await this.deps.setBadge(tabId, badgeText(count)).catch(() => {});
    const title = count === 1 ? titles.one.replace('{site}', site)
      : count > 1 ? titles.many.replace('{count}', String(count)).replace('{site}', site)
        : titles.ready;
    await this.deps.setTitle(tabId, title).catch(() => {});
  }

  /** The tab went to another page: its count no longer holds. */
  async navigated(tabId: number, url: string): Promise<void> {
    const shown = this.counted.get(tabId);
    if (shown === undefined || shown === url) return;
    await this.clear(tabId, (await this.titles())[lookOf(this.deps.state())]);
  }

  private async clear(tabId: number, title: string): Promise<void> {
    this.counted.delete(tabId);
    await this.deps.setBadge(tabId, '').catch(() => {});
    await this.deps.setTitle(tabId, title).catch(() => {});
  }

  forget(tabId: number): void {
    this.counted.delete(tabId);
  }
}
