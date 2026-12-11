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

//! Password strength with the desktop's quality bands
//! (`PasswordHealth`): a zxcvbn entropy estimate in bits, then
//! Bad (≤ 0), Poor (< 40), Weak (< 75), Good (< 100), Excellent.
//!
//! As on the desktop, only the first 256 characters are estimated, and
//! longer passwords add the average entropy per character for the rest.

/// The desktop's password quality bands.
#[derive(Clone, Copy, Debug, PartialEq, Eq, PartialOrd, Ord)]
pub enum Quality {
    /// Empty or trivially guessable.
    Bad,
    /// Under 40 bits.
    Poor,
    /// Under 75 bits.
    Weak,
    /// Under 100 bits.
    Good,
    /// 100 bits or more.
    Excellent,
}

impl Quality {
    /// Band for an entropy in bits.
    pub fn from_entropy(bits: f64) -> Self {
        if bits <= 0.0 {
            Self::Bad
        } else if bits < 40.0 {
            Self::Poor
        } else if bits < 75.0 {
            Self::Weak
        } else if bits < 100.0 {
            Self::Good
        } else {
            Self::Excellent
        }
    }

    /// Whether Safety counts the password as weak (Bad, Poor or Weak).
    pub fn is_weak(self) -> bool {
        self <= Self::Weak
    }
}

const ESTIMATE_LIMIT: usize = 256;

/// Estimated entropy of `password` in bits.
pub fn entropy(password: &str) -> f64 {
    if password.is_empty() {
        return 0.0;
    }
    let total = password.chars().count();
    let head: String = password.chars().take(ESTIMATE_LIMIT).collect();
    let head_bits = {
        let estimate = zxcvbn::zxcvbn(&head, &[]);
        (estimate.guesses_log10() * std::f64::consts::LOG2_10).max(0.0)
    };
    let mut bits = head_bits;
    if total > ESTIMATE_LIMIT {
        bits += head_bits / ESTIMATE_LIMIT as f64 * (total - ESTIMATE_LIMIT) as f64;
    }
    bits
}

/// The quality band of `password`.
pub fn quality(password: &str) -> Quality {
    Quality::from_entropy(entropy(password))
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn bands_like_the_desktop() {
        assert_eq!(quality(""), Quality::Bad);
        assert_eq!(quality("password"), Quality::Poor);
        assert_eq!(quality("123456"), Quality::Poor);
        assert!(quality("Tr0ub4dour&3").is_weak());
        assert!(quality("correct horse battery staple glowing lantern") >= Quality::Good);
        assert_eq!(
            quality("k9#Vq2!xLm7@Rt4$Wp8^Zs3&Hd6*Fb-Qy5%Nc2+Jg7"),
            Quality::Excellent
        );
        assert_eq!(Quality::from_entropy(39.9), Quality::Poor);
        assert_eq!(Quality::from_entropy(40.0), Quality::Weak);
        assert_eq!(Quality::from_entropy(75.0), Quality::Good);
        assert_eq!(Quality::from_entropy(100.0), Quality::Excellent);
    }

    #[test]
    fn long_passwords_scale() {
        let long = "aB3$".repeat(100);
        assert!(entropy(&long) > entropy(&long[..256]));
    }
}
