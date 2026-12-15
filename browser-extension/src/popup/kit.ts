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

import type { EntrySummary, GeneratorOptions } from '../shared/contract';
import { crest, hashTint, icon, node, tileLetter, type IconName } from '../shared/ui';
import type { Translator } from './strings';

export { hashTint, icon, type IconName, type Translator };

export type CopyField = 'username' | 'password' | 'totp';

export interface PopupEnv {
  t: Translator;
  rtl: boolean;
  tabId: number;
  tabUrl: string;
  toast(text: string, error?: boolean): void;
  copyField(entry: EntrySummary, field: CopyField): Promise<void>;
  /** Copy a local secret value (notes, generated password) and arm clipboard auto-clear. */
  copyText(value: string, kind?: 'password' | 'notes'): Promise<void>;
  /** Whether the connected desktop supports the qafl-show-entry action. */
  supportsShowEntry?: boolean;
  fillEntry(entry: EntrySummary, kind: 'login' | 'otp'): Promise<void>;
  /** Open the item's site in a new tab and sign in there. */
  openAndFill(entry: EntrySummary): Promise<void>;
  /** Whether the item belongs to the page in the current tab. */
  forThisSite(entry: EntrySummary): boolean;
  fillGenerated(password: string): Promise<void>;
  openDetail(entry: EntrySummary): void;
  closeDetail(): void;
  refreshSession(): Promise<void>;
  connect(): Promise<void>;
  unlock(): Promise<void>;
  persistGenerator(options: GeneratorOptions): void;
}


export function applySystemTheme(root: HTMLElement): void {
  root.dataset.theme = matchMedia('(prefers-color-scheme: dark)').matches ? 'dark' : 'light';
}

export const el = node;

const svgNS = 'http://www.w3.org/2000/svg';

/** The Qafl mark shown in the popup header: the approved app icon. */
export function mark(size = 24): SVGSVGElement {
  return crest(size);
}

/**
 * Site tile. The extension bundle carries no per-site logos locally, and
 * no network fetching is done: initials on a tint hashed from the title.
 */
export function tile(title: string, large = false): HTMLSpanElement {
  const element = el('span', `tile tile-${hashTint(title)}${large ? ' tile-large' : ''}`, tileLetter(title));
  element.setAttribute('aria-hidden', 'true');
  return element;
}

export interface CountdownRing {
  svg: SVGSVGElement;
  set(remaining: number, period: number): void;
}

export function countdownRing(size = 18): CountdownRing {
  const svg = document.createElementNS(svgNS, 'svg');
  svg.setAttribute('viewBox', '0 0 24 24');
  svg.setAttribute('width', String(size));
  svg.setAttribute('height', String(size));
  svg.setAttribute('aria-hidden', 'true');
  svg.setAttribute('class', 'ring');
  const track = document.createElementNS(svgNS, 'circle');
  const arc = document.createElementNS(svgNS, 'circle');
  for (const circle of [track, arc]) {
    circle.setAttribute('cx', '12');
    circle.setAttribute('cy', '12');
    circle.setAttribute('r', '9');
    circle.setAttribute('fill', 'none');
    circle.setAttribute('pathLength', '100');
  }
  track.setAttribute('class', 'ring-track');
  track.setAttribute('stroke-width', '2');
  arc.setAttribute('class', 'ring-arc');
  arc.setAttribute('stroke-width', '2');
  arc.setAttribute('stroke-linecap', 'round');
  arc.setAttribute('transform', 'rotate(-90 12 12)');
  svg.append(track, arc);
  return {
    svg,
    set(remaining: number, period: number) {
      const fraction = period > 0 ? Math.min(1, Math.max(0, remaining / period)) : 0;
      arc.setAttribute('stroke-dasharray', `${(fraction * 100).toFixed(1)} 100`);
    },
  };
}

export function domainOf(url: string): string {
  try {
    return new URL(url).hostname;
  } catch {
    return '';
  }
}

export function formatCode(code: string): string {
  const chunks: string[] = [];
  for (let i = 0; i < code.length; i += 3) chunks.push(code.slice(i, i + 3));
  return chunks.join(' ');
}

export function clampIndex(index: number, count: number): number {
  if (count <= 0) return -1;
  if (index < 0) return 0;
  return Math.min(index, count - 1);
}

export function moveIndex(index: number, count: number, delta: number): number {
  if (count <= 0) return -1;
  if (index < 0 || index >= count) return delta < 0 ? count - 1 : 0;
  return (index + delta + count) % count;
}
