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

/** An item's address as a page to open: http(s) only, never javascript:, data: or a file. */
export function openableUrl(raw: string): string | undefined {
  const trimmed = raw.trim();
  if (!trimmed) return undefined;
  const hasScheme = /^[a-z][a-z0-9+.-]*:/i.test(trimmed);
  const isHostPort = /^[a-z0-9.-]+:\d+(?:[/?#]|$)/i.test(trimmed)
    && (trimmed.includes('.') || /^localhost:/i.test(trimmed));
  if (hasScheme && !trimmed.includes('://') && !isHostPort) return undefined;
  try {
    const url = new URL(trimmed.includes('://') ? trimmed : 'https://' + trimmed);
    if (url.protocol !== 'https:' && url.protocol !== 'http:') return undefined;
    if (!url.hostname || url.username || url.password) return undefined;
    return url.href;
  } catch {
    return undefined;
  }
}
