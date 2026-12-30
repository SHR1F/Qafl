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

/**
 * The same keys on the other keyboard: "git" typed with the Arabic layout still on comes out "لهف".
 * Search tries it when nothing matches what was typed.
 */
const LATIN = [..."qwertyuiop[]asdfghjkl;'zxcvbnm,./`"];
const ARABIC = 'ض ص ث ق ف غ ع ه خ ح ج د ش س ي ب ل ا ت ن م ك ط ئ ء ؤ ر لا ى ة و ز ظ ذ'.split(' ');

const TO_ARABIC = new Map(LATIN.map((key, index) => [key, ARABIC[index]!]));
const TO_LATIN = new Map(ARABIC.map((letter, index) => [letter, LATIN[index]!]));

/** `query` as the other layout would have typed it, or undefined when it is the same or mixes both. */
export function otherLayout(query: string): string | undefined {
  const text = query.trim().toLowerCase();
  if (Array.from(text).length < 2) return undefined;
  const arabic = /[\u0621-\u064a]/.test(text);
  if (arabic && /[a-z]/.test(text)) return undefined;
  const table = arabic ? TO_LATIN : TO_ARABIC;
  // One key types both letters of لا.
  const keys = arabic ? text.match(/لا|./gsu) ?? [] : Array.from(text);
  const flipped = keys.map(key => table.get(key) ?? key).join('');
  return flipped === text ? undefined : flipped;
}
