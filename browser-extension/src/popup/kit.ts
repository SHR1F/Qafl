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
import type { UiLanguage } from '../shared/language';
import { avatar, icon, node, savedText, type IconName } from '../shared/ui';
import { openableUrl } from '../shared/url';
import type { Translator } from './strings';

export type CopyField = 'username' | 'password' | 'totp';
export type StrengthLevel = 'veryWeak' | 'weak' | 'good' | 'strong';
export type PopupIconName = IconName;

export interface PopupEnv {
  t: Translator;
  language: UiLanguage;
  rtl: boolean;
  tabId: number;
  tabUrl: string;
  /** One short message beside the logo; an error stays longer. */
  toast(text: string, error?: boolean): void;
  copyField(entry: EntrySummary, field: CopyField): Promise<void>;
  /** Copy a local secret value (notes, generated password) and arm clipboard auto-clear. */
  copyText(value: string, kind?: 'password' | 'notes'): Promise<void>;
  /** Copy a non-secret string (such as a website URL) without secret auto-clear. */
  copyPlainText(value: string, toastMessage: string): Promise<void>;
  fillEntry(entry: EntrySummary, kind: 'login' | 'otp'): Promise<void>;
  /** Open the item's site in a new tab and sign in there. */
  openAndFill(entry: Pick<EntrySummary, 'uuid'>): Promise<void>;
  /** Whether the item belongs to the page in the current tab. */
  forThisSite(entry: EntrySummary): boolean;
  fillGenerated(password: string): Promise<void>;
  openOptions(): void;
  openSaveForm(prefill?: { site?: string; url?: string }): void;
  /** Back to the small popup: the site's login, or the results of what is typed. */
  goHome(): void;
  refreshSession(): Promise<void>;
  connect(): Promise<void>;
  unlock(): Promise<void>;
  lock(): Promise<void>;
  persistGenerator(options: GeneratorOptions): void;
}

export function applySystemTheme(root: HTMLElement): void {
  root.dataset.theme = matchMedia('(prefers-color-scheme: dark)').matches ? 'dark' : 'light';
}

export const el = node;

export { icon, savedText };

const svgNS = 'http://www.w3.org/2000/svg';

/** Normalized hostname without leading www., or empty string when url has none. */
export function displayHost(url: string): string {
  const safe = openableUrl(url);
  if (safe) {
    try {
      return new URL(safe).hostname.replace(/^www\./i, '').toLowerCase();
    } catch {
      return '';
    }
  }
  try {
    return new URL(url).hostname.replace(/^www\./i, '').toLowerCase();
  } catch {
    return '';
  }
}

export function domainOf(url: string): string {
  try {
    return new URL(url).hostname;
  } catch {
    return '';
  }
}

/** The letter tile: the same shape and the same colour as in the menu in the page. */
export function siteTile(
  entry: Pick<EntrySummary, 'title' | 'username' | 'url'>, size: 'sm' | 'lg' = 'sm',
): HTMLSpanElement {
  const tile = avatar(entry.title.trim() || displayHost(entry.url) || entry.username.trim());
  tile.classList.add('site-tile', `site-tile-${size}`);
  return tile;
}

/** What to call an item: its title, else its site, else its account. */
export function nameOf(entry: Pick<EntrySummary, 'title' | 'username' | 'url'>): string {
  return entry.title.trim() || displayHost(entry.url) || entry.username;
}

export interface CountdownRing {
  svg: SVGSVGElement;
  set(remaining: number, period: number): void;
}

/** 16 px circular TOTP countdown ring that switches to warning state under 6 s. */
export function countdownRing(size = 16): CountdownRing {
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
  track.setAttribute('stroke-width', '2.5');
  arc.setAttribute('class', 'ring-arc');
  arc.setAttribute('stroke-width', '2.5');
  arc.setAttribute('stroke-linecap', 'round');
  arc.setAttribute('transform', 'rotate(-90 12 12)');
  svg.append(track, arc);
  return {
    svg,
    set(remaining: number, period: number) {
      const fraction = period > 0 ? Math.min(1, Math.max(0, remaining / period)) : 0;
      arc.setAttribute('stroke-dasharray', `${(fraction * 100).toFixed(1)} 100`);
      svg.dataset.warning = String(remaining > 0 && remaining < 6);
    },
  };
}

/** The four strengths, on the same steps as the Qafl app and the phone. */
export const STRENGTHS: readonly StrengthLevel[] = ['veryWeak', 'weak', 'good', 'strong'];

export function strengthFromBits(bits: number): StrengthLevel {
  if (bits < 40) return 'veryWeak';
  if (bits < 75) return 'weak';
  if (bits < 100) return 'good';
  return 'strong';
}

/** Estimate password strength locally without logging or retaining the value. */
export function passwordStrength(password: string): { level: StrengthLevel; bits: number } {
  if (!password) return { level: 'veryWeak', bits: 0 };
  const chars = Array.from(password);
  let pool = 0;
  if (/[a-z]/.test(password)) pool += 26;
  if (/[A-Z]/.test(password)) pool += 26;
  if (/[0-9]/.test(password)) pool += 10;
  if (/[^A-Za-z0-9]/.test(password)) pool += 32;
  if (pool === 0) return { level: 'veryWeak', bits: 0 };
  // Penalise trivial repetition (e.g. "aaaaaaaaaaaa") so repeated chars never read Strong.
  const uniqueRatio = new Set(chars).size / chars.length;
  const effectiveLength = chars.length * (0.35 + 0.65 * uniqueRatio);
  const bits = Math.round(effectiveLength * Math.log2(pool));
  const level = chars.length < 8 ? 'veryWeak' : strengthFromBits(bits);
  return { level, bits };
}

export function strengthLabel(level: StrengthLevel, t: Translator): string {
  const keys = {
    veryWeak: 'strengthVeryWeak',
    weak: 'strengthWeak',
    good: 'strengthGood',
    strong: 'strengthStrong',
  } as const;
  return t(keys[level]);
}

export function formatCode(code: string): string {
  const chunks: string[] = [];
  for (let i = 0; i < code.length; i += 3) chunks.push(code.slice(i, i + 3));
  return chunks.join(' ');
}

export function formatDate(raw: string | undefined, language: UiLanguage): string | undefined {
  if (!raw) return undefined;
  const parsed = new Date(raw);
  if (Number.isNaN(parsed.getTime())) return undefined;
  try {
    return new Intl.DateTimeFormat(language === 'ar' ? 'ar' : 'en', {
      year: 'numeric',
      month: 'short',
      day: 'numeric',
    }).format(parsed);
  } catch {
    return parsed.toISOString().slice(0, 10);
  }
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

/** The copy icon of a pressed control becomes a tick at once, and goes back by itself. */
export function showCopied(control: HTMLElement): void {
  const badge = control.querySelector<HTMLElement>('.copy-badge');
  if (!badge) return;
  badge.dataset.copied = 'true';
  badge.replaceChildren(icon('check', 16));
  setTimeout(() => {
    delete badge.dataset.copied;
    badge.replaceChildren(icon('copy', 16));
  }, 1600);
}

export function copyBadge(): HTMLSpanElement {
  const badge = el('span', 'copy-badge', icon('copy', 16));
  badge.setAttribute('aria-hidden', 'true');
  return badge;
}

/** A row that is one button (or a plain line): icon, a title with a line under it, and its end. */
export function lineRow(
  options: { icon?: IconName; title: (Node | string)[]; detail?: string; end?: Node[]; id?: string },
  onPress?: () => void,
): HTMLElement {
  const text = el('span', 'line-text', el('span', 'line-title', ...options.title));
  if (options.detail) text.append(el('small', 'line-detail', options.detail));
  const parts: Node[] = options.icon ? [el('span', 'line-icon', icon(options.icon, 18)), text] : [text];
  if (options.end) parts.push(...options.end);
  if (!onPress) return el('div', 'line', ...parts);
  if (!options.end) {
    const go = icon('chevron', 16);
    go.classList.add('line-go', 'mirror');
    parts.push(go);
  }
  const button = el('button', 'line line-button', ...parts);
  button.type = 'button';
  if (options.id) button.id = options.id;
  button.addEventListener('click', onPress);
  return button;
}

/** A switch with its words; pressing the words flips it. */
export function switchRow(
  id: string, title: string, on: boolean, onChange: (on: boolean) => void, detail = '', disabled = false,
): HTMLElement {
  const input = el('input', 'qafl-switch');
  input.type = 'checkbox';
  input.id = id;
  input.setAttribute('role', 'switch');
  input.checked = on;
  input.disabled = disabled;
  input.addEventListener('change', () => onChange(input.checked));
  const text = el('span', 'line-text', el('span', 'line-title', title));
  if (detail) text.append(el('small', 'line-detail', detail));
  const row = el('label', 'line line-switch', text, input);
  row.htmlFor = id;
  return row;
}

/** A pane's first line: the way back, and what this is. */
export function paneTitle(title: (Node | string)[], back: string, onBack: () => void): HTMLElement {
  const arrow = icon('back', 18);
  arrow.classList.add('mirror');
  const button = el('button', 'ghost icon-button pane-back', arrow);
  button.type = 'button';
  button.setAttribute('aria-label', back);
  button.title = back;
  button.addEventListener('click', onBack);
  return el('div', 'pane-head', button, el('h2', 'pane-title', ...title));
}

/** The site that was searched for, when the words read as an address. */
export function siteTyped(words: string): string {
  if (!words.includes('.') || /[\s@]/.test(words)) return '';
  return displayHost(words.includes('://') ? words : `https://${words}`);
}
