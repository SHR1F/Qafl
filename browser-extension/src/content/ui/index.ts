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

import type { FieldKind, SaveDraft } from '../../shared/contract';

/**
 * Stub of the in-page UI bridge (B5 owns the real implementation in this
 * file). Until it lands, every function is a no-op: no icon is attached, no
 * menu opens and no save prompt is shown, so detection and filling keep
 * working through the popup/keyboard paths alone.
 */
export function attachFieldIcon(
  _input: HTMLInputElement,
  _kind: FieldKind,
  _onOpen: () => void,
): () => void {
  return () => {};
}

export function openInlineMenu(_anchor: HTMLInputElement, _kind: FieldKind, _url: string): void {
  // No-op stub; the real menu is owned by B5.
}

export function closeInlineMenu(): void {
  // No-op stub; the real menu is owned by B5.
}

export function showSavePrompt(_draft: SaveDraft): void {
  // No-op stub; the real save prompt is owned by B5.
}
