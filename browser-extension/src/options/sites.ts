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

/** A site the person typed, as a host name: "https://www.example.com/x" becomes "example.com". */
export function cleanSite(raw: string): string {
  const value = raw.trim().toLowerCase();
  if (!value) return '';
  try {
    const host = new URL(value.includes('://') ? value : 'https://' + value).hostname;
    return /^[a-z0-9.-]+$/.test(host) && host.includes('.') && host.length <= 253 ? host.replace(/^www\./, '') : '';
  } catch {
    return '';
  }
}
