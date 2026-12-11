import { tokenizePassword } from './generator';
import { translate } from './i18n';
import type { MessageKey } from './i18n';
import type { Settings } from './messages';

const svgNS = 'http://www.w3.org/2000/svg';
const iconPaths = {
  lock: 'M6 11V7a6 6 0 0 1 12 0v4M4 11h16v10H4z',
  unlock: 'M6 11V7a6 6 0 0 1 11-3M4 11h16v10H4z',
  sun: 'M12 2v2m0 16v2M2 12h2m16 0h2M4.9 4.9l1.4 1.4m11.4 11.4 1.4 1.4m0-14.2-1.4 1.4M6.3 17.7l-1.4 1.4M17 12a5 5 0 1 1-10 0 5 5 0 0 1 10 0Z',
  moon: 'M20.9 13.35a9 9 0 1 1-10.25-10.25 7 7 0 0 0 10.25 10.25Z',
  settings: 'M10 2h4l.7 3 2 .9 2.7-.9 2 3.5-2.1 2.2v2.6l2.1 2.2-2 3.5-2.7-.9-2 .9-.7 3h-4l-.7-3-2-.9-2.7.9-2-3.5 2.1-2.2v-2.6L2.6 8.5l2-3.5 2.7.9 2-.9L10 2Zm5 10a3 3 0 1 0-6 0 3 3 0 0 0 6 0Z',
  search: 'M21 21l-5-5m2-5a7 7 0 1 1-14 0 7 7 0 0 1 14 0Z',
  globe: 'M2 12h20m-7 0a3 10 0 1 1-6 0 3 10 0 0 1 6 0Zm7 0a10 10 0 1 1-20 0 10 10 0 0 1 20 0Z',
  copy: 'M8 8h12v13H8zM16 8V3H3v13h5',
  clock: 'M12 6v6l4 2m6-2a10 10 0 1 1-20 0 10 10 0 0 1 20 0Z',
  refresh: 'M20 7v5h-5m5 0a8 8 0 1 0-2 6',
  arrow: 'M4 12h15m-6-6 6 6-6 6',
  check: 'm4 12 5 5L20 6',
  key: 'M14 10a5 5 0 1 0-4 4l-7 7h5l2-2v-2h2l2-2Z',
  link: 'm10 13 4-4m-6 6-2 2a4 4 0 0 1-6-6l4-4a4 4 0 0 1 6 0m4 2 2-2a4 4 0 0 1 6 6l-4 4a4 4 0 0 1-6 0',
  eye: 'M2 12s4-7 10-7 10 7 10 7-4 7-10 7S2 12 2 12Zm13 0a3 3 0 1 1-6 0 3 3 0 0 1 6 0Z',
  eyeOff: 'M3 3l18 18M10 5.2a10.5 10.5 0 0 1 2-.2c6 0 10 7 10 7a17 17 0 0 1-3 3.7M6 7a17 17 0 0 0-4 5s4 7 10 7a9 9 0 0 0 4-.9',
  x: 'm6 6 12 12M18 6 6 18',
};

/**
 * The approved Qafl app icon (DESIGN.md section 13): the letter ق in white
 * on the brand teal tile, drawn from docs/design/qafl-logo/qafl-app.svg.
 * It keeps the brand colours in both themes, like the toolbar icon.
 */
export function crest(size = 16): SVGSVGElement {
  const svg = document.createElementNS(svgNS, 'svg');
  svg.setAttribute('viewBox', '0 0 256 256');
  svg.setAttribute('width', String(size));
  svg.setAttribute('height', String(size));
  svg.setAttribute('aria-hidden', 'true');
  const tile = document.createElementNS(svgNS, 'rect');
  tile.setAttribute('width', '256');
  tile.setAttribute('height', '256');
  tile.setAttribute('rx', '58');
  tile.setAttribute('fill', '#0B7F63');
  const letter = document.createElementNS(svgNS, 'g');
  letter.setAttribute('transform', 'translate(128 134) scale(0.86) translate(-128 -134)');
  letter.setAttribute('fill', 'none');
  letter.setAttribute('stroke', '#FFFFFF');
  const bowl = document.createElementNS(svgNS, 'circle');
  for (const [key, value] of [['cx', '166'], ['cy', '104'], ['r', '28'], ['stroke-width', '26']]) bowl.setAttribute(key, value);
  const tail = document.createElementNS(svgNS, 'path');
  tail.setAttribute('d', 'M194 104 V146 A66 66 0 0 1 62 146 V128');
  tail.setAttribute('stroke-width', '28');
  tail.setAttribute('stroke-linecap', 'round');
  letter.append(bowl, tail);
  for (const cx of ['140', '184']) {
    const dot = document.createElementNS(svgNS, 'circle');
    for (const [key, value] of [['cx', cx], ['cy', '44'], ['r', '16'], ['fill', '#FFFFFF'], ['stroke', 'none']]) dot.setAttribute(key, value);
    letter.append(dot);
  }
  svg.append(tile, letter);
  return svg;
}

export function icon(name: keyof typeof iconPaths | 'crest', size = 16): SVGSVGElement {
  if (name === 'crest') return crest(size);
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

export function node<K extends keyof HTMLElementTagNameMap>(
  tag: K, className = '', ...children: (Node | string)[]
): HTMLElementTagNameMap[K] {
  const element = document.createElement(tag);
  if (className) element.className = className;
  element.append(...children);
  return element;
}

export function button(label: string, name?: keyof typeof iconPaths, className = '', iconOnly = false) {
  const element = node('button', className);
  element.type = 'button';
  if (name) element.append(icon(name));
  if (iconOnly) {
    element.setAttribute('aria-label', label);
    element.title = label;
  } else element.append(label);
  return element;
}

export function avatar(title: string) {
  let hash = 0x811c9dc5;
  for (const byte of new TextEncoder().encode(title)) hash = Math.imul(hash ^ byte, 0x01000193);
  const letter = Array.from(title.trim())[0]?.toLocaleUpperCase() ?? 'Q';
  const tile = node('span', 'avatar tile-' + (hash >>> 0) % 8, letter);
  tile.setAttribute('aria-hidden', 'true');
  return tile;
}

export function passwordPreview(password: string) {
  const display = node('span', 'password-preview tech');
  for (const { value, kind } of tokenizePassword(password)) display.append(node('span', kind, value));
  return display;
}

export const darkScheme = () => matchMedia('(prefers-color-scheme: dark)');

export function appearance(element: HTMLElement, settings: Settings) {
  element.dataset.theme = settings.theme === 'system' ? (darkScheme().matches ? 'dark' : 'light') : settings.theme;
  element.lang = settings.language;
  element.dir = settings.language === 'ar' ? 'rtl' : 'ltr';
}

export function localizer(settings: Settings) {
  return (key: MessageKey, values?: Record<string, string | number>) => translate(settings.language, key, values);
}

export function statusDot(status: string) {
  const dot = node('span', 'status-dot');
  dot.dataset.status = status;
  return dot;
}

export async function copyText(value: string, settings?: Settings) {
  // Clipboard writes from an inactive or unfocused document are subject to Chromium's policy.
  await navigator.clipboard.writeText(value);
  if (settings) {
    const { scheduleClipboardClear, clipboardClearSeconds } = await import('./clipboard');
    const seconds = clipboardClearSeconds(settings);
    if (seconds > 0) await scheduleClipboardClear(value, seconds).catch(() => {});
  }
}

export { clipboardClearSeconds } from './clipboard';

export function otpSeconds(now = Date.now()) {
  return 30 - Math.floor(now / 1000) % 30;
}
