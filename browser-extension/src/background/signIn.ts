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

import type { AccountMatch, EntrySummary } from '../shared/contract';
import { registrableDomain } from '../shared/psl';
import { PersistedMap } from './sessionStore';
import type { KeyValueArea } from './sessionStore';

/**
 * A sign-in in progress on one tab and one site. It remembers which item
 * the person picked, or which account they typed, on the first step of a
 * two-step sign-in, so the password step offers that account and no other.
 *
 * Kept by the background only, in memory and chrome.storage.session (never
 * in the page, never in local storage). It holds no secret: an item id, the
 * account name and the account the page shows. It ends after a few minutes,
 * when the sign-in succeeds, when the vault locks, or when the tab leaves
 * the site.
 */
export interface SignInSession {
  tabId: number;
  /** Registrable domain the sign-in belongs to. */
  site: string;
  /** Item the person picked on an earlier step. */
  pickedUuid?: string;
  /** That item's account name, kept to check it against the page. */
  pickedUsername?: string;
  /** Account the person typed on the identifier step. */
  identifier?: string;
  /** Account the page itself shows (Google and Microsoft print the email). */
  pageAccount?: string;
  startedAt: number;
  expiresAt: number;
}

export const SIGN_IN_TTL_MS = 5 * 60_000;

/** Lower case, no spaces of any kind, no invisible direction marks. */
export function normalizeIdentifier(value: string): string {
  return value.normalize('NFKC').toLowerCase()
    .replace(/[\s​-‏‪-‮⁦-⁩﻿]+/g, '');
}

function phoneDigits(value: string): string | undefined {
  // A phone number: digits with optional +, spaces, dots, dashes and brackets.
  if (!/^\+?[\d\s().-]{7,}$/.test(value)) return undefined;
  const digits = value.replace(/\D/g, '');
  return digits.length >= 7 && digits.length <= 15 ? digits : undefined;
}

/**
 * Whether a saved account name and an account seen on the page (typed or
 * shown) are the same account. Case and spaces never matter. A name saved
 * without its domain ("shefo") matches the full address ("Shefo@mail.example"),
 * and phone numbers match on their national part, so "+20 100 123 4567"
 * and "01001234567" are the same.
 */
export function sameAccount(saved: string, seen: string): boolean {
  const a = normalizeIdentifier(saved);
  const b = normalizeIdentifier(seen);
  if (!a || !b) return false;
  if (a === b) return true;
  const aAt = a.lastIndexOf('@');
  const bAt = b.lastIndexOf('@');
  if (aAt < 0 && bAt > 0 && b.slice(0, bAt) === a) return true;
  if (bAt < 0 && aAt > 0 && a.slice(0, aAt) === b) return true;
  const aPhone = phoneDigits(saved.trim());
  const bPhone = phoneDigits(seen.trim());
  if (aPhone && bPhone) {
    const tail = Math.min(aPhone.length, bPhone.length, 10);
    // Compare the national number; never fewer than 7 digits.
    return tail >= 7 && aPhone.slice(-tail) === bPhone.slice(-tail);
  }
  return false;
}

export interface AccountHints {
  /** The item last picked on this site in this browser session ("Last used here"). */
  lastUsedUuid?: string;
  pickedUuid?: string;
  pickedUsername?: string;
  pageAccount?: string;
  identifier?: string;
}

/**
 * Which of a site's logins to offer, given what is known about the account
 * being signed in to. Order: the item picked on an earlier step, the
 * account the page shows, then the account that was typed. When the page
 * and the picked item disagree, the page wins. With no hint at all, every
 * login is offered as before ("open").
 *
 * "none" never puts another account first: matches is empty and the other
 * logins are only listed under "others", behind a link.
 */
export function resolveAccount(entries: EntrySummary[], hints: AccountHints): AccountMatch {
  const page = hints.pageAccount?.trim();
  const picked = hints.pickedUuid ? entries.find(entry => entry.uuid === hints.pickedUuid) : undefined;
  const split = (match: (entry: EntrySummary) => boolean) => {
    const matches = entries.filter(match);
    return { matches, others: entries.filter(entry => !matches.includes(entry)) };
  };
  const byAccount = (account: string, basis: 'page' | 'typed'): AccountMatch => {
    const { matches, others } = split(entry => sameAccount(entry.username, account));
    if (!matches.length) return { mode: 'none', basis, identifier: account, matches: [], others };
    return { mode: matches.length === 1 ? 'exact' : 'several', basis, identifier: account, matches, others };
  };

  if (picked && (!page || sameAccount(picked.username, page))) {
    return { mode: 'exact', basis: 'picked', identifier: picked.username || undefined,
      matches: [picked], others: entries.filter(entry => entry !== picked) };
  }
  if (page) return byAccount(page, 'page');
  if (hints.pickedUuid && !picked && hints.pickedUsername) {
    // The picked item is not a login for this exact page (another subdomain
    // of the site): fall back to its account name.
    return byAccount(hints.pickedUsername, 'typed');
  }
  const typed = hints.identifier?.trim();
  if (typed) return byAccount(typed, 'typed');
  // No account known: every login, the one last used on this site first.
  const last = hints.lastUsedUuid ? entries.find(entry => entry.uuid === hints.lastUsedUuid) : undefined;
  if (last) return { mode: 'open', lastUsed: last.uuid, matches: [last, ...entries.filter(entry => entry !== last)], others: [] };
  return { mode: 'open', matches: entries, others: [] };
}

/** The sign-in sessions of every tab, one per tab. */
export class SignInSessions {
  private readonly map: PersistedMap<SignInSession>;

  constructor(area?: KeyValueArea, private readonly now: () => number = Date.now) {
    this.map = new PersistedMap<SignInSession>('signin:', area);
    this.last = new PersistedMap<string>('lastused:', area);
  }

  /** Per site: the item last picked there, until the browser closes (session storage). */
  private readonly last: PersistedMap<string>;

  /** The tab's live session for the site of `url`, if any. */
  async get(tabId: number, url: string): Promise<SignInSession | undefined> {
    const session = await this.map.get(String(tabId));
    if (!session) return undefined;
    if (session.expiresAt <= this.now()) {
      await this.map.delete(String(tabId));
      return undefined;
    }
    const site = registrableDomain(url);
    return site && session.site === site ? session : undefined;
  }

  private async update(tabId: number, url: string, change: Partial<SignInSession>): Promise<SignInSession | undefined> {
    const site = registrableDomain(url);
    if (!site) return undefined;
    const current = await this.get(tabId, url);
    const now = this.now();
    const next: SignInSession = {
      ...(current ?? { tabId, site, startedAt: now }),
      ...change,
      tabId,
      site,
      expiresAt: now + SIGN_IN_TTL_MS,
    };
    await this.map.set(String(tabId), next);
    return next;
  }

  /** The person picked an item (inline menu, popup or keyboard command). */
  async picked(tabId: number, url: string, uuid: string, username: string): Promise<SignInSession | undefined> {
    const site = registrableDomain(url);
    if (site) await this.last.set(site, uuid);
    return this.update(tabId, url, { pickedUuid: uuid, pickedUsername: username, identifier: username || undefined });
  }

  /** The person typed an account and moved on to the next step. */
  async typed(tabId: number, url: string, identifier: string): Promise<SignInSession | undefined> {
    const current = await this.get(tabId, url);
    // Typing a different account replaces an earlier pick.
    const keepPick = current?.pickedUuid && current.pickedUsername
      && sameAccount(current.pickedUsername, identifier);
    return this.update(tabId, url, {
      identifier,
      pickedUuid: keepPick ? current.pickedUuid : undefined,
      pickedUsername: keepPick ? current.pickedUsername : undefined,
    });
  }

  /**
   * The account the page shows on this step ('' when it shows none). It is
   * recorded only for a sign-in in progress or a page that names an account;
   * it never starts a session by itself when empty.
   */
  async pageAccount(tabId: number, url: string, account: string): Promise<void> {
    const current = await this.get(tabId, url);
    if (!account) {
      if (current?.pageAccount) await this.update(tabId, url, { pageAccount: undefined });
      return;
    }
    if (current?.pageAccount === account) return;
    await this.update(tabId, url, { pageAccount: account });
  }

  /** The hints to resolve an account with, for a page of this tab. */
  async hints(tabId: number, url: string): Promise<AccountHints> {
    const site = registrableDomain(url);
    const lastUsedUuid = site ? await this.last.get(site) : undefined;
    const last = lastUsedUuid ? { lastUsedUuid } : {};
    const session = await this.get(tabId, url);
    if (!session) return last;
    return {
      ...last,
      pickedUuid: session.pickedUuid,
      pickedUsername: session.pickedUsername,
      pageAccount: session.pageAccount,
      identifier: session.identifier,
    };
  }

  /** The tab moved to `url`: a different site ends the sign-in. */
  async navigated(tabId: number, url: string): Promise<void> {
    const session = await this.map.get(String(tabId));
    if (!session) return;
    if (session.site !== registrableDomain(url) || session.expiresAt <= this.now()) {
      await this.map.delete(String(tabId));
    }
  }

  /** A full page load: the page account belonged to the old page. */
  async pageLoaded(tabId: number): Promise<void> {
    const session = await this.map.get(String(tabId));
    if (session?.pageAccount) await this.map.set(String(tabId), { ...session, pageAccount: undefined });
  }

  async end(tabId: number): Promise<void> {
    await this.map.delete(String(tabId));
  }

  /** The vault locked or changed: every sign-in ends. */
  async endAll(): Promise<void> {
    for (const [key] of await this.map.entries()) await this.map.delete(key);
  }
}
