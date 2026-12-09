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

export interface LoginLike {
  title: string;
  username: string;
}

export function filterLogins<T extends LoginLike>(entries: readonly T[], query: string): T[] {
  const q = query.trim().toLocaleLowerCase();
  return entries.filter(entry => (entry.title + '\n' + entry.username).toLocaleLowerCase().includes(q));
}

export function clampSelected(selected: number, count: number): number {
  if (count <= 0) return -1;
  if (selected < 0) return 0;
  return Math.min(selected, count - 1);
}

export function moveSelected(selected: number, count: number, delta: number): number {
  if (count <= 0) return -1;
  if (selected < 0 || selected >= count) return delta < 0 ? count - 1 : 0;
  return (selected + delta + count) % count;
}

export function escapeAction(query: string): 'clear' | 'close' {
  return query ? 'clear' : 'close';
}

export interface ShortcutKeys {
  key: string;
  ctrlKey: boolean;
  metaKey: boolean;
  altKey: boolean;
}

export function popupShortcut(keys: ShortcutKeys): 'moveDown' | 'moveUp' | 'copyPassword' | 'copyUsername' | undefined {
  if (keys.altKey || keys.metaKey) return undefined;
  if (keys.key === 'ArrowDown') return 'moveDown';
  if (keys.key === 'ArrowUp') return 'moveUp';
  if (!keys.ctrlKey) return undefined;
  const key = keys.key.toLowerCase();
  if (key === 'c') return 'copyPassword';
  if (key === 'b') return 'copyUsername';
  return undefined;
}
