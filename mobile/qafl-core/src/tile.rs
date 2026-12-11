/*
 *  Copyright (C) 2026 Qafl contributors
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 2 or (at your option)
 *  version 3 of the License.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

//! Letter tiles (MOBILE.md §3.3): the same hue for the same item on
//! desktop and phone, and one letter per tile, as in the mockups.

/// Number of tile hues (the desktop palette: lagoon, blue, indigo,
/// violet, pink, red, orange, green).
pub const HUE_COUNT: u32 = 8;

/// The desktop's `letterTileHue`: FNV-1a over the trimmed, case-folded
/// UTF-8 title, modulo the palette size.
pub fn hue(title: &str) -> u32 {
    let folded: String = title.trim().chars().flat_map(char::to_lowercase).collect();
    let mut hash: u32 = 2_166_136_261;
    for byte in folded.bytes() {
        hash = (hash ^ u32::from(byte)).wrapping_mul(16_777_619);
    }
    hash % HUE_COUNT
}

/// The tile's letter: the first letter of the title (upper case), or
/// its first digit when it has no letter. An Arabic title that starts
/// with the article ال shows the letter after it, as on the desktop.
pub fn letter(title: &str) -> String {
    let chars: Vec<char> = title.chars().collect();
    let first = chars
        .iter()
        .position(|c| c.is_alphabetic())
        .or_else(|| chars.iter().position(|c| c.is_numeric()));
    let Some(index) = first else {
        return String::new();
    };
    let c = chars[index];
    if c == 'ا' && chars.get(index + 1) == Some(&'ل') {
        let after = chars[index + 2..]
            .iter()
            .find(|c| !unicode_normalization::char::is_combining_mark(**c));
        if let Some(next) = after.filter(|n| ('\u{0620}'..='\u{064A}').contains(*n)) {
            return next.to_string();
        }
    }
    c.to_uppercase().collect()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn letters() {
        assert_eq!(letter("GitHub"), "G");
        assert_eq!(letter("  lumen bank"), "L");
        assert_eq!(letter("بنك لومن"), "ب");
        assert_eq!(letter("البنك الأهلي"), "ب");
        assert_eq!(letter("123 Router"), "R");
        assert_eq!(letter("2024"), "2");
        assert_eq!(letter("—"), "");
    }

    #[test]
    fn hues_are_stable_and_case_insensitive() {
        assert_eq!(hue("GitHub"), hue("github "));
        assert!(hue("Lumen Bank") < HUE_COUNT);
        // FNV-1a of "a" is 0xE40C292C; 0xE40C292C % 8 = 4.
        assert_eq!(hue("a"), 4);
    }
}
