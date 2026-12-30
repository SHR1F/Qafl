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

import type { FieldKind, FormIntent, SaveDraft, Settings } from '../shared/contract';
import { hostOf, registrableDomain } from '../shared/psl';
import type { Session } from './session';
import { normalizeIdentifier, sameAccount } from './signIn';

const DRAFT_TTL_MS = 120_000;
const IDENTIFIER_TTL_MS = 120_000;
const NAVIGATION_WINDOW_MS = 10_000;
/** How long the page after a sign-in may take to show that it is the sign-in form again. */
const RETURN_WINDOW_MS = 30_000;

interface PendingSubmit {
  url: string;
  username: string;
  password: string;
  intent?: FormIntent;
  ts: number;
}

interface StoredDraft {
  draft: SaveDraft;
  expiresAt: number;
  /** True once the top frame has accepted the saveDraft message on the current page. */
  delivered?: boolean;
}

/** Sign-ins that succeeded while the vault was locked, by tab. In memory only, like the drafts. */
type Waiting = Record<string, PendingSubmit>;
const WAITING_KEY = 'waitingSaves';
/** How long a sign-in waits for the vault, and how long a card that could not save keeps its draft. */
export const WAIT_TTL_MS = 10 * 60_000;

export interface SessionStorageLike {
  get(key: string): Promise<Record<string, unknown>>;
  set(items: Record<string, unknown>): Promise<void>;
  remove(key: string): Promise<void>;
}

export interface SavePipelineDeps {
  session: Session;
  getSettings(): Promise<Settings>;
  /** chrome.storage.session (or a fallback with the same shape). */
  storage: SessionStorageLike;
  /** Send the saveDraft event to the tab's top frame. */
  sendToTopFrame(tabId: number, draft: SaveDraft): Promise<unknown>;
  /** Close a prompt already shown in the tab's top frame. */
  withdraw?(tabId: number): Promise<unknown>;
  /** The address the tab shows now. */
  tabUrl?(tabId: number): Promise<string | undefined>;
  now?(): number;
}

function draftKey(tabId: number): string {
  return 'draft:' + tabId;
}

/**
 * Save pipeline: a submitted login becomes a SaveDraft only after success
 * (loginSucceeded, or a navigation within 10 s with no loginFailed), is
 * suppressed for never-save sites and for logins that already exist
 * unchanged, and carries updateUuid when the username exists with another
 * password. A navigation is only a guess: when the page it leads to asks for
 * the password again, the sign-in failed and the draft is withdrawn. Drafts live 2 minutes in session storage so the prompt
 * survives one navigation.
 *
 * With the vault locked nothing can be compared, so the sign-in waits, for up to ten minutes and as
 * long as its tab lives. When the vault opens it is looked at like any other: offered when it is new,
 * dropped without a word when it was saved all along.
 */
export class SavePipeline {
  private pending = new Map<number, PendingSubmit>();
  /** Sign-ins taken as successful because the page navigated; the next page can still say otherwise. */
  private guessed = new Map<number, { site: string; ts: number }>();
  private identifiers = new Map<number, { site: string; username: string; ts: number }>();

  constructor(private readonly deps: SavePipelineDeps) {}

  private now(): number {
    return this.deps.now?.() ?? Date.now();
  }

  onIdentifierEntered(tabId: number, event: { url: string; username: string }): void {
    this.identifiers.set(tabId, {
      site: registrableDomain(event.url),
      username: event.username,
      ts: this.now(),
    });
  }

  onLoginSubmitted(tabId: number, event: {
    url: string; username: string; password: string; intent?: FormIntent;
  }): void {
    let username = event.username;
    if (!username) {
      const remembered = this.identifiers.get(tabId);
      const site = registrableDomain(event.url);
      if (remembered && remembered.site === site && this.now() - remembered.ts <= IDENTIFIER_TTL_MS) {
        username = remembered.username;
      }
    }
    this.guessed.delete(tabId);
    this.pending.set(tabId, {
      url: event.url, username, password: event.password, intent: event.intent, ts: this.now(),
    });
  }

  onLoginFailed(tabId: number): void {
    this.pending.delete(tabId);
  }

  async onLoginSucceeded(tabId: number): Promise<void> {
    const pending = this.pending.get(tabId);
    if (!pending) return;
    this.pending.delete(tabId);
    await this.buildAndOffer(tabId, pending);
  }

  /** A navigation within 10 s of the submit, with no failure, counts as success. */
  async onNavigation(tabId: number): Promise<void> {
    const pending = this.pending.get(tabId);
    if (pending) {
      this.pending.delete(tabId);
      if (this.now() - pending.ts <= NAVIGATION_WINDOW_MS) {
        // After signing up or changing a password many sites ask to sign in: that is no failure.
        const guess = pending.intent === 'login'
          ? { site: registrableDomain(pending.url), ts: this.now() } : undefined;
        if (guess) this.guessed.set(tabId, guess);
        await this.buildAndOffer(tabId, pending, () => !guess || this.guessed.get(tabId) === guess);
      }
      return;
    }
    // If a draft was already shown on the previous page and the tab navigated
    // again, mark it undelivered so onTabComplete re-shows it on the loaded page.
    const stored = await this.readStored(tabId);
    if (stored?.delivered) {
      await this.deps.storage.set({ [draftKey(tabId)]: { ...stored, delivered: false } }).catch(() => {});
    }
  }

  /** A freshly loaded page reported its fields: the password form again means the sign-in failed. */
  async onPageFields(tabId: number, page: { url: string; intent: FormIntent; kinds: FieldKind[] }): Promise<void> {
    const guess = this.guessed.get(tabId);
    if (!guess) return;
    if (this.now() - guess.ts > RETURN_WINDOW_MS) {
      this.guessed.delete(tabId);
      return;
    }
    if (page.intent !== 'login' || !page.kinds.includes('password') || registrableDomain(page.url) !== guess.site) return;
    this.guessed.delete(tabId);
    await this.dropWaiting(tabId);
    const stored = await this.readStored(tabId);
    if (!stored) return;
    await this.clearDraft(tabId);
    await this.deps.withdraw?.(tabId).catch(() => {});
  }

  /** Deliver a pending undelivered draft once the top frame finishes loading. */
  async onTabComplete(tabId: number): Promise<void> {
    const stored = await this.readStored(tabId);
    if (!stored) {
      await this.offerWaiting(tabId);
      return;
    }
    if (stored.delivered) return;
    await this.deliver(tabId, stored);
  }

  /** The app can say "open" several times in a row: each tab is looked at once. */
  private readonly offering = new Set<number>();

  /** The vault opened: the sign-ins that waited for it are looked at now. */
  async onUnlocked(): Promise<void> {
    for (const tabId of Object.keys(await this.waiting())) await this.offerWaiting(Number(tabId));
  }

  /** The card could not save its login: it keeps the draft for as long as a sign-in may wait. */
  async holdDraft(tabId: number): Promise<void> {
    const stored = await this.readStored(tabId);
    if (!stored) return;
    await this.deps.storage.set({ [draftKey(tabId)]: { ...stored, expiresAt: this.now() + WAIT_TTL_MS } }).catch(() => {});
  }

  private async waiting(): Promise<Waiting> {
    const data = await this.deps.storage.get(WAITING_KEY).catch((): Record<string, unknown> => ({}));
    const all = (data[WAITING_KEY] ?? {}) as Waiting;
    return Object.fromEntries(Object.entries(all).filter(([, pending]) => this.now() - pending.ts <= WAIT_TTL_MS));
  }

  private async setWaiting(all: Waiting): Promise<void> {
    await (Object.keys(all).length ? this.deps.storage.set({ [WAITING_KEY]: all }) : this.deps.storage.remove(WAITING_KEY))
      .catch(() => {});
  }

  private async dropWaiting(tabId: number): Promise<PendingSubmit | undefined> {
    const { [tabId]: pending, ...rest } = await this.waiting();
    if (pending) await this.setWaiting(rest);
    return pending;
  }

  private async offerWaiting(tabId: number): Promise<void> {
    if (this.offering.has(tabId) || this.deps.session.getState?.().connection.kind !== 'unlocked') return;
    this.offering.add(tabId);
    try {
      const pending = (await this.waiting())[tabId];
      if (!pending) return;
      // On another site the question would come out of nowhere: it waits for the way back.
      const url = await this.deps.tabUrl?.(tabId).catch(() => undefined);
      if (url !== undefined && registrableDomain(url) !== registrableDomain(pending.url)) return;
      await this.dropWaiting(tabId);
      await this.buildAndOffer(tabId, pending);
    } finally {
      this.offering.delete(tabId);
    }
  }

  async forgetTab(tabId: number): Promise<void> {
    this.pending.delete(tabId);
    this.guessed.delete(tabId);
    this.identifiers.delete(tabId);
    await this.dropWaiting(tabId);
    await this.clearDraft(tabId);
  }

  private async readStored(tabId: number): Promise<StoredDraft | undefined> {
    const data = await this.deps.storage.get(draftKey(tabId)).catch((): Record<string, unknown> => ({}));
    const stored = data[draftKey(tabId)] as StoredDraft | undefined;
    if (!stored?.draft || stored.expiresAt <= this.now()) {
      if (stored) await this.clearDraft(tabId);
      return undefined;
    }
    return stored;
  }

  async getDraft(tabId: number): Promise<SaveDraft | undefined> {
    return (await this.readStored(tabId))?.draft;
  }

  async clearDraft(tabId: number): Promise<void> {
    await this.deps.storage.remove(draftKey(tabId)).catch(() => {});
  }

  private async deliver(tabId: number, stored: StoredDraft): Promise<void> {
    try {
      await this.deps.sendToTopFrame(tabId, stored.draft);
      // Confirm draft wasn't cleared while sendToTopFrame was in flight.
      const current = await this.readStored(tabId);
      if (current && current.expiresAt === stored.expiresAt) {
        await this.deps.storage.set({ [draftKey(tabId)]: { ...current, delivered: true } }).catch(() => {});
      }
    } catch {
      // Top frame content script is not ready yet (mid-navigation); onTabComplete will deliver it.
    }
  }

  private async buildAndOffer(
    tabId: number, pending: PendingSubmit, stillGood: () => boolean = () => true,
  ): Promise<void> {
    if (!pending.password) return;
    const settings = await this.deps.getSettings().catch(() => undefined);
    if (!settings?.offerToSave) return;
    const site = registrableDomain(pending.url);
    const origin = originOf(pending.url);
    if (settings.neverSaveSites.includes(site) || settings.neverSaveSites.includes(origin)
      || settings.neverSaveSites.includes(hostOf(pending.url))) return;

    const existing = await this.deps.session.findForSave(pending.url).catch(() => undefined);
    if (!existing) {
      if (this.deps.session.getState?.().connection.kind === 'locked' && stillGood()) {
        await this.setWaiting({ ...(await this.waiting()), [tabId]: pending });
      }
      return;
    }
    // "Alice@Mail.example " and "alice@mail.example" are one account: never offer to save it twice.
    if (existing.some(entry => entry.password === pending.password
      && (entry.username === pending.username || sameAccount(entry.username, pending.username)))) {
      return; // already saved, unchanged
    }
    const typed = normalizeIdentifier(pending.username);
    // The login with this username; else a generated password kept before
    // the account was typed (same password, no username yet).
    const target = existing.find(entry => entry.username === pending.username)
      ?? (typed ? existing.find(entry => normalizeIdentifier(entry.username) === typed) : undefined)
      ?? existing.find(entry => !entry.username && entry.password === pending.password);
    const draft: SaveDraft = {
      site,
      url: pending.url,
      // An update keeps the account name the way it was saved.
      username: target?.username || pending.username,
      password: pending.password,
      ...(target ? { updateUuid: target.uuid } : {}),
    };
    if (!stillGood()) return; // the sign-in form came back while the vault was asked
    const stored: StoredDraft = { draft, expiresAt: this.now() + DRAFT_TTL_MS, delivered: false };
    await this.deps.storage.set({ [draftKey(tabId)]: stored }).catch(() => {});
    await this.deliver(tabId, stored);
  }
}

function originOf(url: string): string {
  try {
    return new URL(url).origin;
  } catch {
    return '';
  }
}
