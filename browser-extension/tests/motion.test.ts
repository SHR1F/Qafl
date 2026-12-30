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
import {
  CURVES, REBOUND, RISE, TIMES, codeCells, digitsMoment, endMotion, openMoment, refusedMoment, savedMoment, waitingMoment,
} from '../src/shared/motion';
import { liveMark } from '../src/shared/ui';

const design = Object.values(import.meta.glob<string>('../../DESIGN.md', { query: '?raw', import: 'default', eager: true }))[0] ?? '';
const tokens = Object.values(import.meta.glob<string>('../src/shared/tokens.css', { query: '?raw', import: 'default', eager: true }))[0] ?? '';
const section = design.slice(design.indexOf('## 14. Motion'), design.indexOf('## 15.'));
const row = (name: string): string => section.split('\n').find(line => line.startsWith(`| ${name}`)) ?? '';

interface Played { target: Element; frames: Keyframe[]; options: KeyframeAnimationOptions; cancel: ReturnType<typeof vi.fn> }
let played: Played[] = [];
let reduced = false;
let highContrast = false;

beforeEach(() => {
  played = [];
  reduced = false;
  highContrast = false;
  vi.stubGlobal('matchMedia', (query: string) => ({
    matches: (query.includes('reduced-motion') && reduced) || (query.includes('forced-colors') && highContrast),
  }));
  Object.defineProperty(Element.prototype, 'animate', {
    configurable: true,
    value(this: Element, frames: Keyframe[], options: KeyframeAnimationOptions) {
      const cancel = vi.fn();
      played.push({ target: this, frames, options, cancel });
      return { cancel };
    },
  });
});

afterEach(() => {
  delete (Element.prototype as { animate?: unknown }).animate;
  vi.unstubAllGlobals();
});

const end = (item: Played) => Number(item.options.delay ?? 0) + Number(item.options.duration);
const highest = (item: Played) => Math.max(...item.frames.map(frame =>
  -Number(/translateY\((-?[\d.]+)px\)/.exec(String(frame.transform))?.[1] ?? 0)));

describe('the lock moves with the numbers in DESIGN.md section 14', () => {
  it('uses the same times, curves and heights as the document', () => {
    expect(section).toContain('the lock moves');
    expect(row('Pin rises')).toContain(`${TIMES.pinRise} ms`);
    expect(row('Pin rises')).toContain(CURVES.rise);
    expect(row('Pin falls')).toContain(`${TIMES.pinFall} ms`);
    expect(row('Pin falls')).toContain(CURVES.fall);
    expect(row('Pin falls')).toContain(`${Math.round(REBOUND * 100)}%`);
    expect(row('Bolt, on the door')).toContain(`${TIMES.boltDoor} ms`);
    expect(row('Bolt, on the door')).toContain(CURVES.slide);
    expect(row('Bolt and messages')).toContain(`${TIMES.boltIn} ms in, ${TIMES.boltOut} ms out`);
    expect(row('Door folds')).toContain(`${TIMES.door} ms`);
    expect(row('Between the first')).toContain(`${TIMES.pinGap} ms`);
    expect(section).toContain(`a pin rises ${RISE.open} units`);
    expect(row('**Opening the vault**')).toContain(`rising ${RISE.waiting} units`);
    expect(row('**Wrong password**')).toContain(`rise ${RISE.wrong} units`);
    expect(row('**Saved**')).toContain(`rise ${RISE.saved} units`);
    expect(row('**A new code**')).toContain(`${TIMES.digitGap} ms apart`);
  });

  it('gives style sheets the same bolt times', () => {
    expect(tokens).toMatch(new RegExp(`--bolt-in: ${TIMES.boltIn}ms`));
    expect(tokens).toMatch(new RegExp(`--bolt-out: ${TIMES.boltOut}ms`));
  });

  it('saved: both pins rise 14 units and fall, the right one first, done in 360 ms', () => {
    const mark = liveMark(24);
    savedMoment(mark);
    expect(played.map(item => item.target.classList.contains('pin-right'))).toEqual([true, false]);
    expect(played.map(highest)).toEqual([14, 14]);
    expect(Math.max(...played.map(end))).toBe(360);
  });

  it('refused: the pins try and fall back, and nothing else moves', () => {
    const mark = liveMark(24, 'locked');
    refusedMoment(mark);
    expect(played.map(highest)).toEqual([22, 22]);
    expect(played.every(item => item.target.classList.contains('mark-pin'))).toBe(true);
    expect(mark.dataset.state).toBe('locked');
  });

  it('waiting: the pins take turns once a second until the answer is here', () => {
    const mark = liveMark(48, 'locked');
    waitingMoment(mark);
    expect(played.map(item => [item.options.duration, item.options.delay, item.options.iterations]))
      .toEqual([[1000, 0, Infinity], [1000, 500, Infinity]]);
    endMotion(mark);
    expect(played.every(item => item.cancel.mock.calls.length === 1)).toBe(true);
  });

  it('the opening in small takes 520 ms and the mark is already open when it starts', () => {
    const mark = liveMark(24, 'locked');
    openMoment(mark);
    expect(mark.dataset.state).toBe('open');
    expect(Math.max(...played.map(end))).toBe(520);
    expect(played.some(item => item.target.classList.contains('mark-bolt'))).toBe(true);
    for (const item of played) {
      const offsets = item.frames.map(frame => Number(frame.offset));
      expect(offsets).toEqual([...offsets].sort((a, b) => a - b));
      expect(Math.max(...offsets)).toBeLessThanOrEqual(1);
    }
  });

  it('a new moment replaces the one that is running', () => {
    const mark = liveMark(24);
    waitingMoment(mark);
    const first = [...played];
    savedMoment(mark);
    expect(first.every(item => item.cancel.mock.calls.length === 1)).toBe(true);
  });

  it('a new code keeps its text and drops its digits in from the right, 24 ms apart', () => {
    const code = document.createElement('span');
    code.append(...codeCells('123 456'));
    expect(code.textContent).toBe('123 456');
    digitsMoment(code);
    expect(played.map(item => item.target.textContent).join('')).toBe('654321');
    expect(played.map(item => item.options.delay)).toEqual([0, 24, 48, 72, 96, 120]);
    expect(Math.max(...played.map(end))).toBe(320);
  });

  it.each([['reduced motion', true, false], ['high contrast', false, true]])(
    '%s shows the last frame at once', (_name, still, contrast) => {
      reduced = still;
      highContrast = contrast;
      const mark = liveMark(24, 'locked');
      savedMoment(mark);
      refusedMoment(mark);
      waitingMoment(mark);
      openMoment(mark);
      expect(played).toEqual([]);
      expect(mark.dataset.state).toBe('open');
    });

  it('works where the browser cannot animate at all', () => {
    delete (Element.prototype as { animate?: unknown }).animate;
    const mark = liveMark(24, 'locked');
    openMoment(mark);
    expect(mark.dataset.state).toBe('open');
  });
});
