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

import { describe, expect, it } from 'vitest';
import { otherLayout } from '../src/shared/keyboardLayout';

describe('the same keys on the other keyboard', () => {
  it('turns what was typed with the wrong layout on into what was meant, both ways', () => {
    expect(otherLayout('لهف')).toBe('git');
    expect(otherLayout('شمهؤث')).toBe('alice');
    expect(otherLayout(';lf[')).toBe('كمبج');
    expect(otherLayout('اثممخ')).toBe('hello');
  });

  it('knows the one key that types both letters of لا', () => {
    expect(otherLayout('لاشىن')).toBe('bank');
    expect(otherLayout('bank')).toBe('لاشىن');
  });

  it('leaves alone what it cannot help: one letter, a mix, nothing to change', () => {
    expect(otherLayout('a')).toBeUndefined();
    expect(otherLayout('  ')).toBeUndefined();
    expect(otherLayout('git ق')).toBeUndefined();
    expect(otherLayout('1234')).toBeUndefined();
  });

  it('keeps digits, spaces and capital letters meaning the same keys', () => {
    expect(otherLayout('GIT 2')).toBe('لهف 2');
  });
});
