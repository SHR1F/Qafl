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

const svgNS = 'http://www.w3.org/2000/svg';

/** The logo tile's teal (DESIGN.md §13). Also the focus ring of UI drawn inside web pages. */
export const BRAND_TEAL = '#0B7F63';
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
  back: 'M19 11H5m6-6-6 6 6 6',
  check: 'm4 13 5 5L20 6',
  key: 'M20 8.5a4.5 4.5 0 1 1-9 0 4.5 4.5 0 0 1 9 0ZM12.3 11.7 3.5 20.5m2.5-2.5 2.5 2.5m0-5 2 2',
  user: 'M20 21a8 8 0 0 0-16 0M16 7a4 4 0 1 1-8 0 4 4 0 0 1 8 0Z',
  link: 'm10 13 4-4m-6 6-2 2a4 4 0 0 1-6-6l4-4a4 4 0 0 1 6 0m4 2 2-2a4 4 0 0 1 6 6l-4 4a4 4 0 0 1-6 0',
  external: 'M14 4h6v6M20 4 10 14M9 5H5a1 1 0 0 0-1 1v13a1 1 0 0 0 1 1h13a1 1 0 0 0 1-1v-4',
  eye: 'M2 12s4-7 10-7 10 7 10 7-4 7-10 7S2 12 2 12Zm13 0a3 3 0 1 1-6 0 3 3 0 0 1 6 0Z',
  eyeOff: 'M3 3l18 18M10 5.2a10.5 10.5 0 0 1 2-.2c6 0 10 7 10 7a17 17 0 0 1-3 3.7M6 7a17 17 0 0 0-4 5s4 7 10 7a9 9 0 0 0 4-.9',
  x: 'm6 6 12 12M18 6 6 18',
  plus: 'M12 5v14M5 12h14',
  more: 'M4 12a1.5 1.5 0 1 0 3 0 1.5 1.5 0 1 0-3 0M10.5 12a1.5 1.5 0 1 0 3 0 1.5 1.5 0 1 0-3 0M17 12a1.5 1.5 0 1 0 3 0 1.5 1.5 0 1 0-3 0',
} as const;

export type IconName = keyof typeof iconPaths;

/** The mark's state: `open` has two free pins, `locked` has the bolt closed over them. */
export type MarkState = 'open' | 'locked';

const MINT = '#7CF0D0';
const BOLT = '#5FE0BD';
const LOCKED_TILE = '#0A4A40';

// Number for number, docs/design/qafl-logo/qafl-app[-locked].svg above 24 px and the -small files up
// to 24 px (DESIGN.md section 13). tests/logo.test.ts fails if they diverge.
const MASTER_MARK = {
  rx: 58, stroke: 28, ring: [165, 119, 27], bowl: 'M192 119V146A64 64 0 0 1 64 146V127',
  dots: [[141, 51], [189, 51]], dot: 17, bolt: [106, 32, 118, 38], hole: 8.5,
};
const SMALL_MARK = {
  rx: 52, stroke: 32, ring: [168, 120, 24], bowl: 'M192 120V144A64 64 0 0 1 64 144V124',
  dots: [[144, 48], [192, 48]], dot: 17, bolt: [112, 32, 112, 32], hole: 0,
};

/**
 * The Qafl logo, element for element from the artwork: the letter ق in white on the
 * brand green, its two dots drawn as mint lock pins. It keeps the brand colours in
 * both themes, like the toolbar icon.
 */
export function crest(size = 16, state: MarkState = 'open'): SVGSVGElement {
  const mark = size <= 24 ? SMALL_MARK : MASTER_MARK;
  const svg = document.createElementNS(svgNS, 'svg');
  svg.setAttribute('viewBox', '0 0 256 256');
  svg.setAttribute('width', String(size));
  svg.setAttribute('height', String(size));
  svg.setAttribute('aria-hidden', 'true');
  const shape = (tag: string, attributes: Record<string, string | number>) => {
    const element = document.createElementNS(svgNS, tag);
    for (const [key, value] of Object.entries(attributes)) element.setAttribute(key, String(value));
    return element;
  };
  const line = { fill: 'none', stroke: '#FFFFFF', 'stroke-width': mark.stroke };
  const [cx, cy, r] = mark.ring as [number, number, number];
  svg.append(
    shape('rect', { width: 256, height: 256, rx: mark.rx, fill: state === 'locked' ? LOCKED_TILE : BRAND_TEAL }),
    shape('circle', { cx, cy, r, ...line }),
    shape('path', { d: mark.bowl, ...line, 'stroke-linecap': 'round' }),
  );
  const discs = (radius: number, fill: string) => mark.dots.map(dot =>
    shape('circle', { cx: dot[0] ?? 0, cy: dot[1] ?? 0, r: radius, fill }));
  if (state === 'open') {
    svg.append(...discs(mark.dot, MINT));
    return svg;
  }
  const [x, y, width, height] = mark.bolt as [number, number, number, number];
  svg.append(shape('rect', { x, y, width, height, rx: height / 2, fill: BOLT }));
  if (mark.hole) svg.append(...discs(mark.hole, LOCKED_TILE));
  return svg;
}

export function icon(name: IconName | 'crest', size = 16): SVGSVGElement {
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

export function hashTint(title: string): number {
  let hash = 0x811c9dc5;
  for (const byte of new TextEncoder().encode(title)) hash = Math.imul(hash ^ byte, 0x01000193);
  return (hash >>> 0) % 8;
}

export function tileLetter(title: string): string {
  return Array.from(title.trim())[0]?.toLocaleUpperCase() ?? 'Q';
}

export function avatar(title: string): HTMLSpanElement {
  const tile = node('span', 'avatar tile-' + hashTint(title), tileLetter(title));
  tile.setAttribute('aria-hidden', 'true');
  return tile;
}
