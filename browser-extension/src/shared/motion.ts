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

import { setMarkState } from './ui';
import type { LiveMarkState } from './ui';

/**
 * The lock moves (DESIGN.md section 14): pins rise and fall, the bolt slides, the door folds
 * into the logo. The same names and numbers as Windows (QaflMotion) and the phone (Door.kt);
 * tests/motion.test.ts reads them back from the document.
 *
 * Nothing waits for a moment: every function returns at once, the last frame is already the
 * truth in the page, and a new moment replaces the one that is running.
 */
export const TIMES = {
  pinRise: 120,
  pinFall: 200,
  boltDoor: 220,
  boltIn: 420,
  boltOut: 180,
  door: 320,
  pinGap: 40,
  digitGap: 24,
} as const;

export const CURVES = {
  rise: 'cubic-bezier(.2,.9,.25,1)',
  fall: 'cubic-bezier(.5,0,.9,.5)',
  slide: 'cubic-bezier(.4,0,.1,1)',
} as const;

/** Heights in the logo's 256-unit box. */
export const RISE = { open: 48, waiting: 26, wrong: 22, saved: 14 } as const;
/** After a fall a pin comes back up by this part of its height, once. */
export const REBOUND = 0.14;

/** Reduced motion or a forced-colours (high contrast) mode: the last frame, at once. */
export function motionOff(): boolean {
  try {
    return matchMedia('(prefers-reduced-motion: reduce)').matches || matchMedia('(forced-colors: active)').matches;
  } catch {
    return true;
  }
}

type Animated = Element & { animate?: Element['animate'] };
const running = new WeakMap<Element, Animation[]>();

function play(owner: Element, target: Animated, frames: Keyframe[], options: KeyframeAnimationOptions): void {
  if (typeof target.animate !== 'function') return;
  const animation = target.animate(frames, options);
  const list = running.get(owner) ?? [];
  list.push(animation);
  running.set(owner, list);
}

/** Ends what is moving on `owner` on the spot; what the page shows is already the last frame. */
export function endMotion(owner: Element): void {
  for (const animation of running.get(owner) ?? []) {
    try {
      animation.cancel();
    } catch {
      // Already gone.
    }
  }
  running.delete(owner);
}

const up = (units: number) => `translateY(${-units}px)`;

/** A pin's fall: it drops on its own weight, comes back up a little, and rests. */
function fallFrames(from: number, start: number, total: number): Keyframe[] {
  const at = (ms: number) => Math.min(1, (start + ms) / total);
  return [
    { transform: up(from), offset: at(0), easing: CURVES.fall },
    { transform: up(0), offset: at(120), easing: 'ease-out' },
    { transform: up(from * REBOUND), offset: at(160), easing: 'ease-in' },
    { transform: up(0), offset: at(TIMES.pinFall) },
  ];
}

function pinsOf(mark: Element): Element[] {
  // The right pin is always first.
  return [mark.querySelector('.pin-right'), mark.querySelector('.pin-left')].filter((pin): pin is Element => !!pin);
}

/** Both pins rise by `height` units and fall, right then left. */
function hop(mark: SVGSVGElement, height: number): void {
  const total = TIMES.pinRise + TIMES.pinFall;
  pinsOf(mark).forEach((pin, index) => {
    play(mark, pin, [
      { transform: up(0), offset: 0, easing: CURVES.rise },
      ...fallFrames(height, TIMES.pinRise, total),
    ], { duration: total, delay: index * TIMES.pinGap });
  });
}

/** Saved: the two pins rise 14 units and fall, right then left (360 ms). */
export function savedMoment(mark: SVGSVGElement): void {
  endMotion(mark);
  if (!motionOff()) hop(mark, RISE.saved);
}

/** Refused, or a wrong answer: the pins try, find the lock shut and fall back (360 ms). */
export function refusedMoment(mark: SVGSVGElement): void {
  endMotion(mark);
  if (!motionOff()) hop(mark, RISE.wrong);
}

/**
 * While Qafl for desktop is being asked: the pins take turns, once a second, and move the same
 * whatever the answer will be. Call `endMotion` (or another moment) when the answer is here.
 */
export function waitingMoment(mark: SVGSVGElement): void {
  endMotion(mark);
  if (motionOff()) return;
  const beat = 1000;
  pinsOf(mark).forEach((pin, index) => {
    play(mark, pin, [
      { transform: up(0), offset: 0, easing: CURVES.rise },
      ...fallFrames(RISE.waiting, TIMES.pinRise, beat),
      { transform: up(0), offset: 1 },
    ], { duration: beat, delay: index * (beat / 2), iterations: Infinity });
  });
}

/** The bolt slides off or over the pins and stays there. */
export function boltMoment(mark: SVGSVGElement, state: LiveMarkState): void {
  endMotion(mark);
  setMarkState(mark, state);
}

/**
 * The opening in small, in a sheet's own logo: pins up, bolt out, pins home (520 ms).
 * For a passkey used or a vault opened from the menu in a page.
 */
export function openMoment(mark: SVGSVGElement): void {
  endMotion(mark);
  if (motionOff()) {
    setMarkState(mark, 'open');
    return;
  }
  const total = 520;
  pinsOf(mark).forEach((pin, index) => {
    const start = index * TIMES.pinGap;
    play(mark, pin, [
      { transform: up(0), offset: 0 },
      { transform: up(0), offset: start / total, easing: CURVES.rise },
      { transform: up(RISE.open), offset: (start + TIMES.pinRise) / total },
      ...fallFrames(RISE.open, total - TIMES.pinFall - (1 - index) * TIMES.pinGap, total),
      { transform: up(0), offset: 1 },
    ], { duration: total });
  });
  const bolt = mark.querySelector('.mark-bolt');
  const travel = mark.style.getPropertyValue('--bolt-travel') || '160px';
  if (bolt) {
    play(mark, bolt, [
      { transform: 'translateX(0)', offset: 0 },
      { transform: 'translateX(0)', offset: 60 / total, easing: CURVES.slide },
      { transform: `translateX(${travel})`, offset: (60 + TIMES.boltDoor) / total },
      { transform: `translateX(${travel})`, offset: 1 },
    ], { duration: total });
  }
  setMarkState(mark, 'open');
}

/**
 * A new code, only for the one code a person has open: its digits fall into place from the
 * right, 24 ms apart. The text is already the new code; only its digits move.
 */
export function digitsMoment(code: HTMLElement): void {
  endMotion(code);
  const digits = [...code.querySelectorAll<HTMLElement>('.digit-cell')].reverse();
  if (!digits.length || motionOff()) return;
  digits.forEach((digit, index) => {
    play(code, digit, [
      { transform: 'translateY(-45%)', opacity: 0, offset: 0, easing: CURVES.fall },
      { transform: 'translateY(0)', opacity: 1, offset: 0.6, easing: 'ease-out' },
      { transform: 'translateY(-6%)', opacity: 1, offset: 0.8, easing: 'ease-in' },
      { transform: 'translateY(0)', opacity: 1, offset: 1 },
    ], { duration: TIMES.pinFall, delay: index * TIMES.digitGap, fill: 'backwards' });
  });
}

/** A code as cells that `digitsMoment` can move. Its text stays "123 456". */
export function codeCells(code: string): (HTMLElement | string)[] {
  return [...code].map(character => {
    if (character === ' ') return character;
    const cell = document.createElement('span');
    cell.className = 'digit-cell';
    cell.textContent = character;
    return cell;
  });
}
