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

import type { Group } from './contract';

/** Folders the app itself makes for what the browser saves, when nothing names a folder. */
export const APP_LOGIN_FOLDER = 'KeePassXC-Browser Passwords';
export const APP_PASSKEY_FOLDER = 'KeePassXC-Browser Passkeys';

/** A folder by its own name; by its whole path when another folder has that name. Empty for the top level. */
export function folderLabel(group: Group, groups: readonly Group[]): string {
  if (!group.path) return '';
  return group.name && groups.filter(other => other.name === group.name).length === 1 ? group.name : group.path;
}

/** Where a new login goes when nobody chose: the folder the browser's logins are already in, else the top level. */
export function usualFolder(groups: readonly Group[]): Group | undefined {
  return groups.find(group => group.name === APP_LOGIN_FOLDER) ?? groups.find(group => !group.path) ?? groups[0];
}
