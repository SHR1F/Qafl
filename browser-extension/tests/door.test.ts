// @vitest-environment jsdom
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

import { afterEach, beforeEach, describe, expect, it, vi } from 'vitest';
import { doorLattice, doorLock, foldDoor, pictureOf } from '../src/shared/door';
import { OPENING, RISE, bezier, lockMoment, openingFrame } from '../src/shared/motion';
import { liveMark } from '../src/shared/ui';

describe('the opening, as numbers (DESIGN.md 14.2)', () => {
  it('pins up from 0 to 160, bolt out from 60 to 280, the door folds from 200 to 520', () => {
    expect(openingFrame(0)).toEqual({ right: 0, left: 0, bolt: 0, fold: 0 });
    expect(openingFrame(120).right).toBe(RISE.open);
    expect(openingFrame(120).left).toBeLessThan(RISE.open);
    expect(openingFrame(160).left).toBe(RISE.open);
    expect(openingFrame(60).bolt).toBe(0);
    expect(openingFrame(280).bolt).toBe(1);
    expect(openingFrame(200).fold).toBe(0);
    expect(openingFrame(OPENING)).toEqual({ right: 0, left: 0, bolt: 1, fold: 1 });
  });

  it('a pin comes down, bounces by a seventh of its height, and rests', () => {
    const heights = Array.from({ length: 81 }, (_, index) => openingFrame(400 + index).right);
    expect(Math.max(...heights)).toBeCloseTo(RISE.open * 0.14, 1);
    expect(heights[0]).toBeCloseTo(0, 5);
    expect(heights[80]).toBe(0);
  });

  it('its curves are the ones style sheets use', () => {
    const linear = bezier(1 / 3, 1 / 3, 2 / 3, 2 / 3);
    for (const x of [0, 0.25, 0.5, 0.9, 1]) expect(linear(x)).toBeCloseTo(x, 4);
  });
});

describe('the door', () => {
  let frames: FrameRequestCallback[] = [];
  let still = false;

  beforeEach(() => {
    frames = [];
    still = false;
    document.body.innerHTML = '';
    vi.stubGlobal('matchMedia', (query: string) => ({ matches: still && query.includes('reduced-motion') }));
    vi.stubGlobal('requestAnimationFrame', (callback: FrameRequestCallback) => frames.push(callback));
    vi.stubGlobal('cancelAnimationFrame', () => {});
    vi.spyOn(Element.prototype, 'getBoundingClientRect').mockImplementation(() => new DOMRect(100, 60, 128, 128));
  });
  afterEach(() => {
    vi.restoreAllMocks();
    vi.unstubAllGlobals();
  });

  const scene = () => {
    const door = document.createElement('div');
    door.className = 'door';
    door.innerHTML = '<h1 id="title">Your vault is locked</h1>';
    door.prepend(doorLattice(), doorLock());
    const logo = liveMark(28);
    document.body.append(door, logo);
    return { door, logo };
  };
  const layer = () => document.querySelector<HTMLElement>('.door-layer');

  it('folds into the logo, then leaves nothing behind', () => {
    const { door, logo } = scene();
    foldDoor(pictureOf(door), logo);
    expect(layer()?.getAttribute('aria-hidden')).toBe('true');
    expect(logo.style.opacity).toBe('0');
    // The words stay where they stood, whatever size the popup takes now.
    const words = layer()!.querySelector<HTMLElement>('.door')!;
    expect([words.style.left, words.style.top, words.style.width]).toEqual(['100px', '60px', '128px']);
    // The words are a picture: no second element with the same id, and nothing to press.
    expect(document.querySelectorAll('#title')).toHaveLength(1);
    frames.shift()!(1000);
    frames.shift()!(1000 + OPENING);
    expect(layer()).toBeNull();
    expect(logo.style.opacity).toBe('');
  });

  it('the first key ends it on the spot and still does its own job', () => {
    const { door, logo } = scene();
    const typed = vi.fn();
    document.addEventListener('keydown', typed);
    foldDoor(pictureOf(door), logo);
    const event = new KeyboardEvent('keydown', { key: 'a', bubbles: true, cancelable: true });
    document.body.dispatchEvent(event);
    expect(layer()).toBeNull();
    expect(typed).toHaveBeenCalledTimes(1);
    expect(event.defaultPrevented).toBe(false);
    document.removeEventListener('keydown', typed);
  });

  it('with reduced motion the vault is simply there', () => {
    still = true;
    const { door, logo } = scene();
    expect(pictureOf(door)).toBeUndefined();
    foldDoor(pictureOf(door), logo);
    expect(layer()).toBeNull();
    expect(logo.style.opacity).toBe('');
  });

  it('locking slides the bolt in and drops both pins, in 400 ms', () => {
    const played: { target: Element; duration: number }[] = [];
    Object.defineProperty(Element.prototype, 'animate', {
      configurable: true,
      value(this: Element, _frames: Keyframe[], options: KeyframeAnimationOptions) {
        played.push({ target: this, duration: Number(options.duration) });
        return { cancel() {} };
      },
    });
    lockMoment(doorLock());
    delete (Element.prototype as { animate?: unknown }).animate;
    expect(played.map(item => item.target.classList[0])).toEqual(['mark-bolt', 'mark-pin', 'mark-pin']);
    expect(Math.max(...played.map(item => item.duration))).toBe(400);
  });
});
