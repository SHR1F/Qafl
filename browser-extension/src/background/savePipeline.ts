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

import type { SaveDraft, Settings } from '../shared/contract';
import { hostOf, registrableDomain } from '../shared/psl';
import type { Session } from './session';

const DRAFT_TTL_MS = 120_000;
const IDENTIFIER_TTL_MS = 120_000;
const NAVIGATION_WINDOW_MS = 10_000;

interface PendingSubmit {
  url: string;
  username: string;
  password: string;
  ts: number;
}

interface StoredDraft {
  draft: SaveDraft;
  expiresAt: number;
  /** True once the top frame has accepted the saveDraft message on the current page. */
  delivered?: boolean;
}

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
 * password. Drafts live 2 minutes in session storage so the prompt
 * survives one navigation.
 */
export class SavePipeline {
  private pending = new Map<number, PendingSubmit>();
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

  onLoginSubmitted(tabId: number, event: { url: string; username: string; password: string }): void {
    let username = event.username;
    if (!username) {
      const remembered = this.identifiers.get(tabId);
      const site = registrableDomain(event.url);
      if (remembered && remembered.site === site && this.now() - remembered.ts <= IDENTIFIER_TTL_MS) {
        username = remembered.username;
      }
    }
    this.pending.set(tabId, { url: event.url, username, password: event.password, ts: this.now() });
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
        await this.buildAndOffer(tabId, pending);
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

  /** Deliver a pending undelivered draft once the top frame finishes loading. */
  async onTabComplete(tabId: number): Promise<void> {
    const stored = await this.readStored(tabId);
    if (!stored || stored.delivered) return;
    await this.deliver(tabId, stored);
  }

  async forgetTab(tabId: number): Promise<void> {
    this.pending.delete(tabId);
    this.identifiers.delete(tabId);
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

  private async buildAndOffer(tabId: number, pending: PendingSubmit): Promise<void> {
    if (!pending.password) return;
    const settings = await this.deps.getSettings().catch(() => undefined);
    if (!settings?.offerToSave) return;
    const site = registrableDomain(pending.url);
    const origin = originOf(pending.url);
    if (settings.neverSaveSites.includes(site) || settings.neverSaveSites.includes(origin)
      || settings.neverSaveSites.includes(hostOf(pending.url))) return;

    const existing = await this.deps.session.findForSave(pending.url).catch(() => undefined);
    if (!existing) return;
    if (existing.some(entry => entry.username === pending.username && entry.password === pending.password)) {
      return; // already saved, unchanged
    }
    // The login with this username; else a generated password kept before
    // the account was typed (same password, no username yet).
    const target = existing.find(entry => entry.username === pending.username)
      ?? existing.find(entry => !entry.username && entry.password === pending.password);
    const draft: SaveDraft = {
      site,
      url: pending.url,
      username: pending.username,
      password: pending.password,
      ...(target ? { updateUuid: target.uuid } : {}),
    };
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
