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

//! Password and passphrase generator (MOBILE.md §5.6), with the
//! desktop generator's character groups and look-alike rules, and
//! passphrases from the EFF large wordlist the desktop ships
//! (`share/wordlists/eff_large.wordlist`, compiled in).
//!
//! Randomness comes from the operating system (`getrandom`), with
//! rejection sampling so every character and word is equally likely.

use zeroize::Zeroizing;

use crate::error::{Error, Result};
use crate::secret::SecretString;

const WORDLIST: &str = include_str!("../../../share/wordlists/eff_large.wordlist");

/// Shortest and longest password the generator makes.
pub const PASSWORD_LENGTH_RANGE: (usize, usize) = (4, 128);
/// Fewest and most passphrase words.
pub const PASSPHRASE_WORDS_RANGE: (usize, usize) = (3, 20);

/// Password options. The defaults match the phone's generator sheet:
/// 20 characters from all four classes, look-alikes excluded.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct PasswordOptions {
    /// Length in characters.
    pub length: usize,
    /// a-z.
    pub lower: bool,
    /// A-Z.
    pub upper: bool,
    /// 0-9.
    pub digits: bool,
    /// The desktop's symbol groups: `()[]{}` `.,:;` `"'` `-/\_|`
    /// `!*+<=>?` `#$%&@^`~`.
    pub symbols: bool,
    /// Leave out characters that are easy to confuse (`l`, `B G I O`,
    /// `0 1 6 8`, `|`), as the desktop does.
    pub exclude_look_alike: bool,
}

impl Default for PasswordOptions {
    fn default() -> Self {
        Self {
            length: 20,
            lower: true,
            upper: true,
            digits: true,
            symbols: true,
            exclude_look_alike: true,
        }
    }
}

/// Passphrase options. The defaults follow the desktop (7 words,
/// space-separated, lower case).
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct PassphraseOptions {
    /// Number of words.
    pub words: usize,
    /// Text between words.
    pub separator: String,
    /// Capitalise the first letter of each word.
    pub capitalize: bool,
}

impl Default for PassphraseOptions {
    fn default() -> Self {
        Self {
            words: 7,
            separator: " ".to_owned(),
            capitalize: false,
        }
    }
}

fn groups(options: &PasswordOptions) -> Vec<Vec<char>> {
    let skip = |c: char| {
        options.exclude_look_alike
            && matches!(c, 'l' | 'B' | 'G' | 'I' | 'O' | '0' | '1' | '6' | '8' | '|')
    };
    let mut out = Vec::new();
    if options.lower {
        out.push(('a'..='z').filter(|c| !skip(*c)).collect());
    }
    if options.upper {
        out.push(('A'..='Z').filter(|c| !skip(*c)).collect());
    }
    if options.digits {
        out.push(('0'..='9').filter(|c| !skip(*c)).collect());
    }
    if options.symbols {
        for group in ["()[]{}", ".,:;", "\"'", "-/\\_|", "!*+<=>?", "#$%&@^`~"] {
            out.push(group.chars().filter(|c| !skip(*c)).collect());
        }
    }
    out
}

/// A uniformly random index below `bound` (rejection sampling).
fn random_below(bound: usize) -> Result<usize> {
    debug_assert!(bound > 0);
    let bound = bound as u64;
    let zone = u64::MAX - (u64::MAX % bound);
    loop {
        let mut bytes = [0u8; 8];
        getrandom::fill(&mut bytes).map_err(|e| Error::RandomSource(e.to_string()))?;
        let value = u64::from_le_bytes(bytes);
        if value < zone {
            return Ok((value % bound) as usize);
        }
    }
}

/// Generate a password. At least one character from every selected
/// group, the rest from all of them, then shuffled (the desktop's
/// "pick from every group" rule).
pub fn generate_password(options: &PasswordOptions) -> Result<SecretString> {
    let groups = groups(options);
    if groups.is_empty() {
        return Err(Error::InvalidOptions(
            "choose at least one kind of character",
        ));
    }
    let length = options
        .length
        .clamp(PASSWORD_LENGTH_RANGE.0, PASSWORD_LENGTH_RANGE.1)
        .max(groups.len());
    let all: Vec<char> = groups.iter().flatten().copied().collect();
    let mut chars: Zeroizing<Vec<char>> = Zeroizing::new(Vec::with_capacity(length));
    for group in &groups {
        chars.push(group[random_below(group.len())?]);
    }
    while chars.len() < length {
        chars.push(all[random_below(all.len())?]);
    }
    for i in (1..chars.len()).rev() {
        let j = random_below(i + 1)?;
        chars.swap(i, j);
    }
    Ok(SecretString::new(chars.iter().collect::<String>()))
}

/// The wordlist (the desktop's copy of the EFF large list, 7,772 words).
pub fn wordlist() -> impl Iterator<Item = &'static str> {
    WORDLIST
        .lines()
        .map(str::trim)
        .filter(|line| !line.is_empty())
}

/// Generate a passphrase.
pub fn generate_passphrase(options: &PassphraseOptions) -> Result<SecretString> {
    let words: Vec<&str> = wordlist().collect();
    let count = options
        .words
        .clamp(PASSPHRASE_WORDS_RANGE.0, PASSPHRASE_WORDS_RANGE.1);
    let mut out = Zeroizing::new(String::new());
    for i in 0..count {
        if i > 0 {
            out.push_str(&options.separator);
        }
        let word = words[random_below(words.len())?];
        if options.capitalize {
            let mut chars = word.chars();
            if let Some(first) = chars.next() {
                out.extend(first.to_uppercase());
                out.push_str(chars.as_str());
            }
        } else {
            out.push_str(word);
        }
    }
    Ok(SecretString::new(out.as_str()))
}

/// Entropy in bits of a password made with `options`.
pub fn password_entropy(options: &PasswordOptions) -> f64 {
    let size: usize = groups(options).iter().map(Vec::len).sum();
    if size == 0 {
        return 0.0;
    }
    options.length as f64 * (size as f64).log2()
}

/// Entropy in bits of a passphrase made with `options`.
pub fn passphrase_entropy(options: &PassphraseOptions) -> f64 {
    options.words as f64 * (wordlist().count() as f64).log2()
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn password_uses_every_group_and_only_allowed_characters() {
        let options = PasswordOptions::default();
        for _ in 0..200 {
            let password = generate_password(&options).unwrap();
            assert_eq!(password.chars().count(), 20);
            assert!(password.chars().any(|c| c.is_ascii_lowercase()));
            assert!(password.chars().any(|c| c.is_ascii_uppercase()));
            assert!(password.chars().any(|c| c.is_ascii_digit()));
            assert!(password.chars().any(|c| !c.is_ascii_alphanumeric()));
            assert!(!password.chars().any(|c| "lBGIO0168|".contains(c)));
        }
    }

    #[test]
    fn length_is_clamped_and_classes_respected() {
        let options = PasswordOptions {
            length: 2,
            upper: false,
            symbols: false,
            exclude_look_alike: false,
            ..PasswordOptions::default()
        };
        let password = generate_password(&options).unwrap();
        assert_eq!(password.len(), 4);
        assert!(password
            .chars()
            .all(|c| c.is_ascii_lowercase() || c.is_ascii_digit()));
        let none = PasswordOptions {
            lower: false,
            upper: false,
            digits: false,
            symbols: false,
            ..PasswordOptions::default()
        };
        assert!(generate_password(&none).is_err());
    }

    #[test]
    fn passphrases_come_from_the_wordlist() {
        assert_eq!(wordlist().count(), 7772);
        let words: std::collections::HashSet<&str> = wordlist().collect();
        let phrase = generate_passphrase(&PassphraseOptions {
            words: 5,
            separator: "-".to_owned(),
            capitalize: false,
        })
        .unwrap();
        let parts: Vec<&str> = phrase.split('-').collect();
        assert_eq!(parts.len(), 5);
        assert!(parts.iter().all(|w| words.contains(w)));
        let capital = generate_passphrase(&PassphraseOptions {
            capitalize: true,
            ..PassphraseOptions::default()
        })
        .unwrap();
        assert!(capital
            .split(' ')
            .all(|w| w.chars().next().unwrap().is_uppercase()));
    }

    #[test]
    fn entropy() {
        let bits = password_entropy(&PasswordOptions::default());
        assert!(bits > 110.0 && bits < 130.0, "{bits}");
        let bits = passphrase_entropy(&PassphraseOptions::default());
        assert!((bits - 7.0 * 7772f64.log2()).abs() < 0.01);
    }

    #[test]
    fn characters_are_roughly_uniform() {
        let options = PasswordOptions {
            length: 128,
            upper: false,
            digits: false,
            symbols: false,
            exclude_look_alike: false,
            ..PasswordOptions::default()
        };
        let mut counts = [0usize; 26];
        for _ in 0..100 {
            for c in generate_password(&options).unwrap().chars() {
                counts[(c as u8 - b'a') as usize] += 1;
            }
        }
        // 12,800 draws over 26 letters: about 492 each.
        assert!(
            counts.iter().all(|&n| (380..620).contains(&n)),
            "{counts:?}"
        );
    }
}
