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

import { numericish } from './classify';

export function isOtpBox(input: HTMLInputElement): boolean {
  const singleChar = input.maxLength === 1 || input.getAttribute('maxlength') === '1';
  if (!singleChar || !['text', 'tel', 'number', ''].includes(input.type)) return false;
  if (numericish(input) || (input.getAttribute('autocomplete')?.includes('one-time-code') ?? false)) return true;
  const hint = [input.name, input.id, input.getAttribute('aria-label') ?? ''].join(' ');
  return /\b(otp|code|digit|pin)\b/i.test(hint);
}

/**
 * Runs of 4-8 adjacent single-character numeric inputs, in document order.
 * Unusable inputs are skipped without breaking a run; any other usable
 * input breaks it. Runs longer than 8 are not treated as an OTP group.
 */
export function findOtpGroups(
  inputs: HTMLInputElement[],
  usableInput: (input: HTMLInputElement) => boolean,
): HTMLInputElement[][] {
  const groups: HTMLInputElement[][] = [];
  let run: HTMLInputElement[] = [];
  const flush = () => {
    if (run.length >= 4 && run.length <= 8) groups.push(run);
    run = [];
  };
  for (const input of inputs) {
    if (!usableInput(input)) continue;
    if (isOtpBox(input)) run.push(input);
    else flush();
  }
  flush();
  return groups;
}
