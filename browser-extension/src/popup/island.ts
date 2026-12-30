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

import { endMotion, motionOff, savedMoment, TIMES } from '../shared/motion';
import { liveMark, node, setMarkState } from '../shared/ui';

/**
 * The logo in the header, and what it has to say (DESIGN.md section 23): it locks when pressed,
 * and one short message at a time slides out of it. A message never takes the focus.
 */
export interface Saying {
  /** A copied secret: the message stays and counts down until the clipboard is cleared. */
  seconds?: number;
  kind?: 'info' | 'error' | 'saved';
}

export interface Island {
  mark: SVGSVGElement;
  say(text: string, options?: Saying): void;
  quiet(): void;
}

const SHOWN_MS = 2400;
const ERROR_MS = 6000;

export function wireIsland(root: HTMLElement, spokenCount: (seconds: number) => string): Island {
  const button = root.querySelector<HTMLButtonElement>('#popup-mark')!;
  const name = root.querySelector<HTMLElement>('#vault-name')!;
  const text = root.querySelector<HTMLElement>('#popup-toast')!;
  const count = root.querySelector<HTMLElement>('#island-count')!;
  const mark = liveMark(28);
  button.replaceChildren(mark);
  let timer: ReturnType<typeof setTimeout> | undefined;
  let ticking: ReturnType<typeof setInterval> | undefined;

  const stopTimers = () => {
    clearTimeout(timer);
    clearInterval(ticking);
    timer = undefined;
    ticking = undefined;
  };
  const rest = () => {
    stopTimers();
    delete root.dataset.says;
    delete root.dataset.leaving;
    text.hidden = true;
    count.hidden = true;
    name.hidden = false;
  };
  const quiet = () => {
    if (root.dataset.says === undefined) return;
    stopTimers();
    if (motionOff()) {
      rest();
      return;
    }
    root.dataset.leaving = 'true';
    timer = setTimeout(rest, TIMES.boltOut);
  };

  return {
    mark,
    quiet,
    say(message, { seconds = 0, kind = 'info' } = {}) {
      stopTimers();
      delete root.dataset.leaving;
      setMarkState(mark, 'open');
      endMotion(mark);
      // Said again, it slides out again.
      if (root.dataset.says !== undefined) {
        delete root.dataset.says;
        void root.offsetWidth;
      }
      root.dataset.says = kind;
      name.hidden = true;
      // Read out once, with its time; the number beside it only counts.
      text.replaceChildren(message, ...(seconds > 0 ? [node('span', 'visually-hidden', spokenCount(seconds))] : []));
      text.hidden = false;
      count.hidden = seconds <= 0;
      if (kind === 'saved') savedMoment(mark);
      if (seconds <= 0) {
        timer = setTimeout(quiet, kind === 'error' ? ERROR_MS : SHOWN_MS);
        return;
      }
      let left = seconds;
      const paint = () => {
        count.textContent = String(left);
        root.style.setProperty('--left', String(left / seconds));
      };
      paint();
      ticking = setInterval(() => {
        left -= 1;
        if (left <= 0) quiet();
        else paint();
      }, 1000);
    },
  };
}
