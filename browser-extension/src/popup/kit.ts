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
import type { Language } from '../shared/messages';
import type { Translator } from './strings';

export type { Translator };

export type CopyField = 'username' | 'password' | 'totp';

export interface PopupEnv {
  t: Translator;
  rtl: boolean;
  tabId: number;
  tabUrl: string;
  toast(text: string, error?: boolean): void;
  copyField(entry: EntrySummary, field: CopyField): Promise<void>;
  fillEntry(entry: EntrySummary, kind: 'login' | 'otp'): Promise<void>;
  fillGenerated(password: string): Promise<void>;
  openDetail(entry: EntrySummary): void;
  closeDetail(): void;
  refreshSession(): Promise<void>;
  connect(): Promise<void>;
  unlock(): Promise<void>;
  persistGenerator(options: GeneratorOptions): void;
}

export function detectLanguage(): Language {
  const ui = (globalThis as { chrome?: { i18n?: { getUILanguage?: () => string } } })
    .chrome?.i18n?.getUILanguage?.();
  const source = ui ?? navigator.language ?? 'en';
  return source.toLowerCase().startsWith('ar') ? 'ar' : 'en';
}

export function applySystemTheme(root: HTMLElement): void {
  root.dataset.theme = matchMedia('(prefers-color-scheme: dark)').matches ? 'dark' : 'light';
}

export function el<K extends keyof HTMLElementTagNameMap>(
  tag: K,
  className = '',
  ...children: (Node | string)[]
): HTMLElementTagNameMap[K] {
  const element = document.createElement(tag);
  if (className) element.className = className;
  element.append(...children);
  return element;
}

const svgNS = 'http://www.w3.org/2000/svg';
const iconPaths = {
  copy: 'M8 8h12v13H8zM16 8V3H3v13h5',
  eye: 'M2 12s4-7 10-7 10 7 10 7-4 7-10 7S2 12 2 12Zm13 0a3 3 0 1 1-6 0 3 3 0 0 1 6 0Z',
  eyeOff: 'M3 3l18 18M10 5.2a10.5 10.5 0 0 1 2-.2c6 0 10 7 10 7a17 17 0 0 1-3 3.7M6 7a17 17 0 0 0-4 5s4 7 10 7a9 9 0 0 0 4-.9',
  lock: 'M6 11V7a6 6 0 0 1 12 0v4M4 11h16v10H4z',
  back: 'M19 11H5m6-6-6 6 6 6',
  refresh: 'M20 7v5h-5m5 0a8 8 0 1 0-2 6',
  check: 'm4 13 5 5L20 6',
  key: 'M14 10a5 5 0 1 0-4 4l-7 7h5l2-2v-2h2l2-2Z',
  link: 'm10 13 4-4m-6 6-2 2a4 4 0 0 1-6-6l4-4a4 4 0 0 1 6 0m4 2 2-2a4 4 0 0 1-6 0',
  external: 'M14 4h6v6M20 4 10 14M9 5H5a1 1 0 0 0-1 1v13a1 1 0 0 0 1 1h13a1 1 0 0 0 1-1v-4',
} as const;

export type IconName = keyof typeof iconPaths;

export function icon(name: IconName, size = 16): SVGSVGElement {
  const svg = document.createElementNS(svgNS, 'svg');
  svg.setAttribute('viewBox', '0 0 24 24');
  svg.setAttribute('width', String(size));
  svg.setAttribute('height', String(size));
  svg.setAttribute('aria-hidden', 'true');
  svg.setAttribute('fill', 'none');
  svg.setAttribute('stroke', 'currentColor');
  svg.setAttribute('stroke-width', '1.75');
  svg.setAttribute('stroke-linecap', 'round');
  svg.setAttribute('stroke-linejoin', 'round');
  const path = document.createElementNS(svgNS, 'path');
  path.setAttribute('d', iconPaths[name]);
  svg.append(path);
  return svg;
}

/** The Qafl mark shown in the popup header. */
export function mark(size = 24): SVGSVGElement {
  const svg = document.createElementNS(svgNS, 'svg');
  svg.setAttribute('viewBox', '0 0 24 24');
  svg.setAttribute('width', String(size));
  svg.setAttribute('height', String(size));
  svg.setAttribute('aria-hidden', 'true');
  const shield = document.createElementNS(svgNS, 'path');
  shield.setAttribute('d', 'M12 1 21.5 4v7c0 5.6-4 9.8-9.5 12C6.5 20.8 2.5 16.6 2.5 11V4Z');
  shield.setAttribute('fill', 'var(--accent)');
  const letter = document.createElementNS(svgNS, 'path');
  letter.setAttribute('d', 'M9 16.5v-6c0-1.4 1.1-2.5 2.5-2.5H14m0 0v8.5m0-5h2.5a1 1 0 0 1 1 1v4');
  letter.setAttribute('stroke', 'var(--accent-on)');
  letter.setAttribute('stroke-width', '1.9');
  letter.setAttribute('stroke-linecap', 'round');
  letter.setAttribute('stroke-linejoin', 'round');
  letter.setAttribute('fill', 'none');
  svg.append(shield, letter);
  return svg;
}

export function hashTint(title: string): number {
  let hash = 0x811c9dc5;
  for (const byte of new TextEncoder().encode(title)) hash = Math.imul(hash ^ byte, 0x01000193);
  return (hash >>> 0) % 6;
}

/**
 * Site tile. The extension bundle carries no per-site logos locally, so and
 * no network fetching is done: initials on a tint hashed from the title.
 */
export function tile(title: string, large = false): HTMLSpanElement {
  const initial = Array.from(title.trim())[0]?.toLocaleUpperCase() ?? 'Q';
  const element = el('span', `tile tile-${hashTint(title)}${large ? ' tile-large' : ''}`, initial);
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
