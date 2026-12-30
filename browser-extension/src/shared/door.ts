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

import { OPENING, motionOff, openingFrame } from './motion';
import { node, type MarkState } from './ui';

/**
 * The door (DESIGN.md sections 14 and 23): the locked logo at the size of the window. Its bolt is
 * a band across the whole door; opening folds the door back into the logo in the header, so the
 * eye is left on the button that locks it again.
 */

const svgNS = 'http://www.w3.org/2000/svg';
const RING = { cx: 165, cy: 119, r: 27 };
const BOWL = 'M192 119V146A64 64 0 0 1 64 146V127';
const PINS = [{ cx: 141, name: 'pin-left' }, { cx: 189, name: 'pin-right' }] as const;
const PIN_Y = 51;
/** Units from the letter's box to past the edge of any popup. */
const REACH = 1200;

type Attributes = Record<string, string | number>;

function shape(tag: string, attributes: Attributes, className = ''): SVGElement {
  const element = document.createElementNS(svgNS, tag);
  if (className) element.setAttribute('class', className);
  for (const [key, value] of Object.entries(attributes)) element.setAttribute(key, String(value));
  return element;
}

/** The band from y 25 to y 77 whose near end is rounded, from `left` to `right`. */
const band = (left: number, right: number) => `M${left + 26} 25A26 26 0 0 0 ${left + 26} 77H${right}V25Z`;

function letter(): SVGElement[] {
  const line = { fill: 'none', 'stroke-width': 28 };
  return [
    shape('circle', { ...RING, ...line }, 'door-letter'),
    shape('path', { d: BOWL, ...line, 'stroke-linecap': 'round' }, 'door-letter'),
  ];
}

/** The lock on the door. Its parts carry the logo's names, so the same moments move it. */
export function doorLock(state: MarkState = 'locked'): SVGSVGElement {
  const svg = shape('svg', { viewBox: '0 0 256 256', 'aria-hidden': 'true' }, 'door-lock') as SVGSVGElement;
  const bolt = shape('g', {}, 'mark-bolt');
  bolt.append(shape('path', { d: band(-REACH, REACH) }, 'door-band'),
    ...PINS.map(pin => shape('circle', { cx: pin.cx, cy: PIN_Y, r: 19 }, 'door-socket')));
  svg.append(bolt, ...letter(),
    ...PINS.map(pin => shape('circle', { cx: pin.cx, cy: PIN_Y, r: 17 }, `mark-pin door-pin ${pin.name}`)));
  svg.style.setProperty('--bolt-travel', `${REACH * 2 + 60}px`);
  svg.dataset.state = state;
  return svg;
}

/** The quiet lattice behind the door's lock. */
export function doorLattice(): SVGSVGElement {
  const svg = shape('svg', { 'aria-hidden': 'true', width: '100%', height: '100%' }, 'door-lattice') as SVGSVGElement;
  const id = 'qafl-lattice-' + Math.random().toString(36).slice(2, 8);
  const pattern = shape('pattern', { id, width: 32, height: 32, patternUnits: 'userSpaceOnUse' });
  pattern.append(shape('path', { d: 'M0 16H32M16 0V32', fill: 'none', stroke: 'currentColor', 'stroke-width': 1.33 }),
    shape('circle', { cx: 16, cy: 16, r: 3.4, fill: 'currentColor' }),
    ...([[0, 16, 4, 2], [32, 16, 4, 2], [16, 0, 2, 4], [16, 32, 2, 4]] as const)
      .map(([cx, cy, rx, ry]) => shape('ellipse', { cx, cy, rx, ry, fill: 'currentColor' })));
  const defs = shape('defs', {});
  defs.append(pattern);
  svg.append(defs, shape('rect', { width: '100%', height: '100%', fill: `url(#${id})` }));
  return svg;
}

const mix = (from: number, to: number, part: number) => from + (to - from) * part;

function mixColor(from: string, to: string, part: number): string {
  const channel = (color: string, at: number) => parseInt(color.slice(at, at + 2), 16);
  return '#' + [1, 3, 5].map(at =>
    Math.round(mix(channel(from, at), channel(to, at), part)).toString(16).padStart(2, '0')).join('');
}

/** What the door leaves behind for the fold: where its lock was, and its words. */
export interface DoorPicture {
  lock: DOMRect;
  words: HTMLElement;
}

/** Call while the door is still on show; pass the answer to `foldDoor` once the vault is drawn. */
export function pictureOf(door: HTMLElement): DoorPicture | undefined {
  const lock = door.querySelector('.door-lock')?.getBoundingClientRect();
  if (!lock?.width || motionOff()) return undefined;
  const words = door.cloneNode(true) as HTMLElement;
  // The popup changes size as the vault is drawn; the words fade where they stood.
  const box = door.getBoundingClientRect();
  words.style.cssText = `position: absolute; inset: auto; left: ${box.left}px; top: ${box.top}px; width: ${box.width}px; height: ${box.height}px;`;
  for (const item of [words, ...words.querySelectorAll<HTMLElement>('[id]')]) item.removeAttribute('id');
  for (const item of words.querySelectorAll<HTMLElement>('.door-lock, .door-lattice')) item.style.visibility = 'hidden';
  return { lock, words };
}

let finish: (() => void) | undefined;

/** The door is needed again: a fold that still runs is over. */
export function endFold(): void {
  finish?.();
}

/**
 * The door folds into `logo` (DESIGN.md 14.2). The vault is already drawn under it and takes keys
 * and clicks; the first one ends the motion on the spot and still does its own job.
 */
export function foldDoor(picture: DoorPicture | undefined, logo: SVGElement): void {
  finish?.();
  if (!picture || motionOff() || typeof requestAnimationFrame !== 'function') return;
  const colors = getComputedStyle(document.documentElement);
  const color = (name: string, fallback: string) => {
    const value = colors.getPropertyValue(name).trim();
    return /^#[0-9a-f]{6}$/i.test(value) ? value : fallback;
  };
  const door = color('--door', '#0A4A40');
  const raised = color('--door-raised', '#12604F');
  const open = color('--mark-open', '#0B7F63');
  const pinColor = color('--pin', '#7CF0D0');

  const layer = node('div', 'door-layer');
  layer.setAttribute('aria-hidden', 'true');
  layer.inert = true;
  const svg = shape('svg', { width: '100%', height: '100%' });
  const clip = shape('rect', {});
  const clipPath = shape('clipPath', { id: 'qafl-door-clip' });
  clipPath.append(clip);
  const defs = shape('defs', {});
  defs.append(clipPath);
  const ground = shape('rect', {});
  const boltPath = shape('path', { fill: raised });
  const sockets = PINS.map(pin => shape('circle', { cx: pin.cx, cy: PIN_Y, r: 19 }));
  const bolt = shape('g', {});
  bolt.append(boltPath, ...sockets);
  const pins = PINS.map(pin => shape('circle', { cx: pin.cx, r: 17, fill: pinColor }));
  const lines = letter();
  for (const line of lines) line.setAttribute('stroke', '#fff');
  const lock = shape('g', {});
  lock.append(bolt, ...lines, ...pins);
  const inside = shape('g', { 'clip-path': 'url(#qafl-door-clip)' });
  inside.append(ground, lock);
  svg.append(defs, inside);
  layer.append(svg, picture.words);
  document.body.append(layer);
  logo.style.opacity = '0';

  const draw = (at: number) => {
    const frame = openingFrame(at);
    const end = logo.getBoundingClientRect();
    const width = window.innerWidth;
    const height = window.innerHeight;
    const box = {
      x: mix(0, end.left, frame.fold), y: mix(0, end.top, frame.fold),
      width: mix(width, end.width, frame.fold), height: mix(height, end.height, frame.fold),
    };
    const at0 = {
      x: mix(picture.lock.left, end.left, frame.fold), y: mix(picture.lock.top, end.top, frame.fold),
      side: mix(picture.lock.width, end.width, frame.fold),
    };
    const scale = at0.side / 256;
    const radius = Math.min(box.width, box.height) * 58 / 256 * Math.min(1, frame.fold * 4);
    const ground0 = mixColor(door, open, frame.fold);
    for (const rect of [clip, ground]) {
      for (const [key, value] of Object.entries(box)) rect.setAttribute(key, String(Math.max(0, value)));
    }
    clip.setAttribute('rx', String(radius));
    ground.setAttribute('fill', ground0);
    lock.setAttribute('transform', `translate(${at0.x} ${at0.y}) scale(${scale})`);
    const left = (box.x - at0.x) / scale - 60;
    const right = (box.x + box.width - at0.x) / scale + 60;
    boltPath.setAttribute('d', band(left, right));
    bolt.setAttribute('transform', `translate(${(width + 120) / scale * frame.bolt} 0)`);
    bolt.setAttribute('visibility', frame.bolt >= 1 ? 'hidden' : 'visible');
    for (const socket of sockets) socket.setAttribute('fill', ground0);
    pins[0]!.setAttribute('cy', String(PIN_Y - frame.left));
    pins[1]!.setAttribute('cy', String(PIN_Y - frame.right));
    picture.words.style.opacity = String(Math.max(0, 1 - at / 100));
  };

  let handle = 0;
  const events = ['keydown', 'pointerdown', 'wheel'] as const;
  const stop = () => {
    if (finish !== stop) return;
    finish = undefined;
    cancelAnimationFrame(handle);
    for (const name of events) window.removeEventListener(name, stop, { capture: true });
    logo.style.opacity = '';
    layer.remove();
  };
  finish = stop;
  for (const name of events) window.addEventListener(name, stop, { capture: true, passive: true });
  let started: number | undefined;
  const tick = (now: number) => {
    started ??= now;
    const at = now - started;
    if (at >= OPENING) {
      stop();
      return;
    }
    draw(at);
    handle = requestAnimationFrame(tick);
  };
  draw(0);
  handle = requestAnimationFrame(tick);
}
