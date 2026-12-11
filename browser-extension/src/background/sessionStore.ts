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

/**
 * Small state that must outlive a service-worker restart. MV3 stops an idle
 * worker after about 30 seconds and starts it again on the next message,
 * with empty module state. An inline menu that stays open longer than that,
 * or a popup fill after a quiet minute, would otherwise find its menu token
 * or the tab's frame list gone, and the fill would silently do nothing.
 *
 * Values are kept in memory and written through to chrome.storage.session,
 * which survives worker restarts, is cleared when the browser closes, and is
 * not readable by content scripts. Nothing secret is stored here.
 */

export interface KeyValueArea {
  get(key: string | null): Promise<Record<string, unknown>>;
  set(items: Record<string, unknown>): Promise<void>;
  remove(keys: string | string[]): Promise<void>;
}

export class PersistedMap<T> {
  private memory = new Map<string, T>();

  constructor(private readonly prefix: string, private readonly area?: KeyValueArea) {}

  async get(key: string): Promise<T | undefined> {
    const cached = this.memory.get(key);
    if (cached !== undefined || !this.area) return cached;
    try {
      const stored = (await this.area.get(this.prefix + key))[this.prefix + key] as T | undefined;
      if (stored !== undefined) this.memory.set(key, stored);
      return stored;
    } catch {
      return undefined;
    }
  }

  async set(key: string, value: T): Promise<void> {
    this.memory.set(key, value);
    await this.area?.set({ [this.prefix + key]: value }).catch(() => {});
  }

  async delete(key: string): Promise<void> {
    this.memory.delete(key);
    await this.area?.remove(this.prefix + key).catch(() => {});
  }

  /** Every stored entry (memory merged over storage), for scans and purges. */
  async entries(): Promise<Array<[string, T]>> {
    const merged = new Map<string, T>();
    if (this.area) {
      try {
        for (const [key, value] of Object.entries(await this.area.get(null))) {
          if (key.startsWith(this.prefix)) merged.set(key.slice(this.prefix.length), value as T);
        }
      } catch {
        // Storage unavailable: memory only.
      }
    }
    for (const [key, value] of this.memory) merged.set(key, value);
    return [...merged];
  }
}

/** chrome.storage.session where available (Chromium, Firefox 128+). */
export function sessionArea(): KeyValueArea | undefined {
  const area = (globalThis.chrome as typeof chrome | undefined)?.storage?.session;
  if (!area) return undefined;
  return {
    get: key => area.get(key),
    set: items => area.set(items),
    remove: keys => area.remove(keys),
  };
}
