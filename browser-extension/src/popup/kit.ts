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
import { crest, icon as sharedIcon, node, tileLetter, type IconName, type MarkState } from '../shared/ui';
import { openableUrl } from '../shared/url';
import type { Translator } from './strings';

export type CopyField = 'username' | 'password' | 'totp';
export type StrengthLevel = 'weak' | 'fair' | 'good' | 'strong';
export type PopupIconName = IconName | 'dice' | 'edit' | 'chevron' | 'moreVertical';

export interface PopupEnv {
  t: Translator;
  language: UiLanguage;
  rtl: boolean;
  tabId: number;
  tabUrl: string;
  toast(text: string, error?: boolean): void;
  copyField(entry: EntrySummary, field: CopyField): Promise<void>;
  /** Copy a local secret value (notes, generated password) and arm clipboard auto-clear. */
  copyText(value: string, kind?: 'password' | 'notes'): Promise<void>;
  /** Copy a non-secret string (such as a website URL) without secret auto-clear. */
  copyPlainText(value: string, toastMessage: string): Promise<void>;
  /** Whether the connected desktop supports the qafl-show-entry action. */
  supportsShowEntry?: boolean;
  fillEntry(entry: EntrySummary, kind: 'login' | 'otp'): Promise<void>;
  /** Open the item's site in a new tab and sign in there. */
  openAndFill(entry: EntrySummary): Promise<void>;
  /** Whether the item belongs to the page in the current tab. */
  forThisSite(entry: EntrySummary): boolean;
  fillGenerated(password: string): Promise<void>;
  openInQafl(uuid?: string): Promise<void>;
  openOptions(): void;
  openSaveForm(prefill?: { title?: string; site?: string; url?: string }): void;
  closeRightPane(): void;
  refreshSession(): Promise<void>;
  connect(): Promise<void>;
  unlock(): Promise<void>;
  lock(): Promise<void>;
  persistGenerator(options: GeneratorOptions): void;
}

export const TINT_COUNT = 6;

export function applySystemTheme(root: HTMLElement): void {
  root.dataset.theme = matchMedia('(prefers-color-scheme: dark)').matches ? 'dark' : 'light';
}

export const el = node;

const svgNS = 'http://www.w3.org/2000/svg';

/** The Qafl mark: the app icon, with its bolt closed when the vault is locked. */
export function mark(size = 20, state: MarkState = 'open'): SVGSVGElement {
  const svg = crest(size, state);
  svg.classList.add('qafl-mark');
  return svg;
}

const extraPaths: Record<'dice' | 'edit' | 'chevron' | 'moreVertical', string> = {
  dice: 'M5 3h14a2 2 0 0 1 2 2v14a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2Zm3.5 5.5h.01M12 12h.01M15.5 15.5h.01M15.5 8.5h.01M8.5 15.5h.01',
  edit: 'M12 20h9M16.5 3.5a2.1 2.1 0 0 1 3 3L7 19l-4 1 1-4 12.5-12.5Z',
  chevron: 'm9 6 6 6-6 6',
  moreVertical: 'M12 5a1.25 1.25 0 1 0 0 2.5A1.25 1.25 0 0 0 12 5Zm0 5.75a1.25 1.25 0 1 0 0 2.5 1.25 1.25 0 0 0 0-2.5Zm0 5.75a1.25 1.25 0 1 0 0 2.5 1.25 1.25 0 0 0 0-2.5Z',
};

/** Outline icon matching Qafl's 1.75 stroke system. */
export function icon(name: PopupIconName, size = 16): SVGSVGElement {
  if (name in extraPaths) {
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
    path.setAttribute('d', extraPaths[name as keyof typeof extraPaths]);
    svg.append(path);
    return svg;
  }
  return sharedIcon(name as IconName, size);
}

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

/** Deterministic calm tint index in [0, 5] derived from the host (or fallback label). */
export function hostTint(seed: string): number {
  const normalized = seed.trim().toLowerCase();
  let hash = 0x811c9dc5;
  for (const byte of new TextEncoder().encode(normalized)) {
    hash = Math.imul(hash ^ byte, 0x01000193);
  }
  return (hash >>> 0) % TINT_COUNT;
}

/**
 * Rounded-square (radius 8) monogram tile on one of 6 deterministic calm host tints.
 * Size is 32 px in list rows ('sm') and 40 px in the detail title block ('lg').
 */
export function siteTile(
  entry: Pick<EntrySummary, 'title' | 'username' | 'url'>,
  size: 'sm' | 'lg' = 'sm',
): HTMLSpanElement {
  const host = displayHost(entry.url);
  const label = entry.title.trim() || host || entry.username.trim();
  const tint = hostTint(host || label);
  const element = el('span', `site-tile site-tile-${size} tint-${tint}`, tileLetter(label));
  element.setAttribute('aria-hidden', 'true');
  return element;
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

/** Map entropy bits to the 4 semantic strength words (Weak / Fair / Good / Strong). */
export function strengthFromBits(bits: number): StrengthLevel {
  if (bits < 40) return 'weak';
  if (bits < 60) return 'fair';
  if (bits < 80) return 'good';
  return 'strong';
}

/** Estimate password strength locally without logging or retaining the value. */
export function passwordStrength(password: string): { level: StrengthLevel; bits: number } {
  if (!password) return { level: 'weak', bits: 0 };
  const chars = Array.from(password);
  let pool = 0;
  if (/[a-z]/.test(password)) pool += 26;
  if (/[A-Z]/.test(password)) pool += 26;
  if (/[0-9]/.test(password)) pool += 10;
  if (/[^A-Za-z0-9]/.test(password)) pool += 32;
  if (pool === 0) return { level: 'weak', bits: 0 };
  // Penalise trivial repetition (e.g. "aaaaaaaaaaaa") so repeated chars never read Strong.
  const uniqueRatio = new Set(chars).size / chars.length;
  const effectiveLength = chars.length * (0.35 + 0.65 * uniqueRatio);
  const bits = Math.round(effectiveLength * Math.log2(pool));
  const level = chars.length < 8 ? 'weak' : strengthFromBits(bits);
  return { level, bits };
}

export function strengthLabel(level: StrengthLevel, t: Translator): string {
  const keys = {
    weak: 'strengthWeak',
    fair: 'strengthFair',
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

export interface MenuItemSpec {
  id?: string;
  label: string;
  icon: PopupIconName;
  danger?: boolean;
  disabled?: boolean;
  onSelect(): void;
}

export interface PopoverMenuController {
  open(): void;
  close(restoreFocus?: boolean): void;
  isOpen(): boolean;
  setItems(items: MenuItemSpec[]): void;
  destroy(): void;
}

/** Accessible dropdown menu anchored to a 3-dot button; no focus traps. */
export function wirePopoverMenu(
  trigger: HTMLButtonElement,
  menu: HTMLElement,
  initialItems: MenuItemSpec[] = [],
): PopoverMenuController {
  let items = initialItems;
  let open = false;

  const menuButtons = () => [...menu.querySelectorAll<HTMLButtonElement>('[role="menuitem"]:not(:disabled)')];

  const close = (restoreFocus = false) => {
    if (!open) return;
    open = false;
    menu.hidden = true;
    trigger.setAttribute('aria-expanded', 'false');
    document.removeEventListener('click', onOutside, true);
    document.removeEventListener('keydown', onMenuKey, true);
    if (restoreFocus) trigger.focus();
  };

  const renderItems = () => {
    menu.replaceChildren(
      ...items.map(item => {
        const btn = el('button', `popover-item${item.danger ? ' popover-item-danger' : ''}`);
        btn.type = 'button';
        btn.setAttribute('role', 'menuitem');
        if (item.id) btn.id = item.id;
        if (item.disabled) btn.disabled = true;
        btn.append(icon(item.icon, 15), el('span', '', item.label));
        btn.addEventListener('click', event => {
          event.stopPropagation();
          close(false);
          item.onSelect();
        });
        return btn;
      }),
    );
  };

  const onOutside = (event: Event) => {
    const target = event.target as Node | null;
    if (!target || menu.contains(target) || trigger.contains(target)) return;
    close(false);
  };

  const onMenuKey = (event: KeyboardEvent) => {
    if (!open) return;
    if (event.key === 'Escape') {
      event.preventDefault();
      event.stopPropagation();
      close(true);
      return;
    }
    if (event.key === 'Tab') {
      close(false);
      return;
    }
    const buttons = menuButtons();
    if (!buttons.length) return;
    const currentIndex = buttons.indexOf(document.activeElement as HTMLButtonElement);
    if (event.key === 'ArrowDown') {
      event.preventDefault();
      buttons[(currentIndex + 1 + buttons.length) % buttons.length].focus();
    } else if (event.key === 'ArrowUp') {
      event.preventDefault();
      buttons[(currentIndex - 1 + buttons.length) % buttons.length].focus();
    } else if (event.key === 'Home') {
      event.preventDefault();
      buttons[0].focus();
    } else if (event.key === 'End') {
      event.preventDefault();
      buttons[buttons.length - 1].focus();
    }
  };

  const openMenu = () => {
    if (open) return;
    renderItems();
    open = true;
    menu.hidden = false;
    trigger.setAttribute('aria-expanded', 'true');
    document.addEventListener('click', onOutside, true);
    document.addEventListener('keydown', onMenuKey, true);
    menuButtons()[0]?.focus();
  };

  const onTriggerClick = (event: Event) => {
    event.stopPropagation();
    if (open) close(false);
    else openMenu();
  };

  trigger.addEventListener('click', onTriggerClick);
  renderItems();

  return {
    open: openMenu,
    close,
    isOpen: () => open,
    setItems(next) {
      items = next;
      if (open) renderItems();
    },
    destroy() {
      close(false);
      trigger.removeEventListener('click', onTriggerClick);
    },
  };
}
