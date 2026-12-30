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

import type { SaveCandidate, Session } from './session';

/** The card stays for seconds; what it can take back is kept a little longer, never beyond a minute. */
const UNDO_TTL_MS = 60_000;

export interface MadeSave {
  url: string;
  username: string;
  password: string;
  title: string;
  /** The login that was updated, as it was; absent when a new one was saved. */
  old?: SaveCandidate;
  /** The site's logins before the save, so that only the new one can be taken out again. */
  before: ReadonlySet<string>;
}

/**
 * Undo for the save card's last save, one per tab and in memory only. A changed password is put back;
 * a new login goes to the recycle bin, and Qafl for desktop asks before it does that. Nothing else can
 * be undone, or deleted, from the browser.
 */
export class SaveUndo {
  private readonly last = new Map<number, MadeSave & { at: number }>();

  constructor(
    private readonly session: Pick<Session, 'findForSave' | 'saveLogin' | 'deleteLogin'>,
    private readonly now: () => number = Date.now,
  ) {}

  keep(tabId: number, save: MadeSave): void {
    this.last.set(tabId, { ...save, at: this.now() });
    setTimeout(() => {
      if ((this.last.get(tabId)?.at ?? Infinity) + UNDO_TTL_MS <= this.now()) this.last.delete(tabId);
    }, UNDO_TTL_MS + 100);
  }

  forget(tabId: number): void {
    this.last.delete(tabId);
  }

  forgetAll(): void {
    this.last.clear();
  }

  /** Takes the tab's last save back; true only when the vault really changed. */
  async undo(tabId: number): Promise<boolean> {
    const save = this.last.get(tabId);
    this.last.delete(tabId);
    if (!save || this.now() - save.at > UNDO_TTL_MS) return false;
    try {
      if (save.old) {
        await this.session.saveLogin({
          url: save.url, username: save.old.username, password: save.old.password, title: save.title, uuid: save.old.uuid,
        });
        return true;
      }
      const made = (await this.session.findForSave(save.url)).filter(login => !save.before.has(login.uuid)
        && login.username === save.username && login.password === save.password);
      return made.length === 1 && await this.session.deleteLogin(made[0].uuid);
    } catch {
      return false;
    }
  }
}
