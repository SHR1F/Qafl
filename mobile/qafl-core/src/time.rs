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

//! KDBX timestamps: seconds since 0001-01-01T00:00:00Z, which is the
//! encoding KeePassXC uses for KDBX 4 dates (base64 of a little-endian
//! `i64`), plus ISO-8601 parsing for the fallback read path.

use std::fmt;
use std::time::{SystemTime, UNIX_EPOCH};

/// Number of seconds between 0001-01-01 and 1970-01-01.
const SECONDS_YEAR1_TO_UNIX: i64 = 719_162 * 86_400;

/// A KDBX timestamp.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq, PartialOrd, Ord, Hash)]
pub struct KdbxTime(pub i64);

impl KdbxTime {
    /// 0001-01-01T00:00:00Z.
    pub const ZERO: Self = Self(0);

    /// Wrap a seconds-since-year-1 value.
    pub const fn new(seconds_since_year_1: i64) -> Self {
        Self(seconds_since_year_1)
    }

    /// Seconds since 0001-01-01T00:00:00Z.
    pub const fn seconds(self) -> i64 {
        self.0
    }

    /// Seconds since 1970-01-01T00:00:00Z.
    pub const fn to_unix(self) -> i64 {
        self.0 - SECONDS_YEAR1_TO_UNIX
    }

    /// A time from seconds since 1970-01-01T00:00:00Z.
    pub const fn from_unix(seconds: i64) -> Self {
        Self(seconds.saturating_add(SECONDS_YEAR1_TO_UNIX))
    }

    /// The current UTC time.
    pub fn now() -> Self {
        match SystemTime::now().duration_since(UNIX_EPOCH) {
            Ok(d) => Self((d.as_secs() as i64).saturating_add(SECONDS_YEAR1_TO_UNIX)),
            Err(_) => Self::ZERO,
        }
    }

    /// Parse an ISO-8601 date-time such as `2010-08-08T17:24:53Z`.
    /// A missing timezone is treated as UTC. Returns `None` for
    /// anything malformed or out of range.
    pub fn from_iso8601(text: &str) -> Option<Self> {
        let bytes = text.as_bytes();
        // Minimum: YYYY-MM-DDTHH:MM:SS
        if bytes.len() < 19 {
            return None;
        }
        let digits = |range: std::ops::Range<usize>| -> Option<i64> {
            let mut value: i64 = 0;
            for &b in &bytes[range] {
                if !b.is_ascii_digit() {
                    // Allow a longer (5+ digit) year handled by caller checks below.
                    return None;
                }
                value = value.checked_mul(10)?.checked_add((b - b'0') as i64)?;
            }
            Some(value)
        };
        if bytes.get(4) != Some(&b'-') || bytes.get(7) != Some(&b'-') {
            return None;
        }
        let sep = bytes.get(10)?;
        if *sep != b'T' && *sep != b't' && *sep != b' ' {
            return None;
        }
        if bytes.get(13) != Some(&b':') || bytes.get(16) != Some(&b':') {
            return None;
        }
        let year = digits(0..4)?;
        let month = digits(5..7)? as u32;
        let day = digits(8..10)? as u32;
        let hour = digits(11..13)?;
        let minute = digits(14..16)?;
        let second = digits(17..19)?;
        if !(1..=12).contains(&month) || day < 1 || day > days_in_month(year, month) {
            return None;
        }
        if hour > 23 || minute > 59 || second > 60 {
            return None;
        }
        // Work on raw bytes from here: slicing the &str at fixed
        // offsets could panic on a non-char-boundary for inputs
        // containing multi-byte characters.
        let rest = &bytes[19..];
        // Fractional seconds are truncated (KDBX stores whole seconds).
        let rest = if rest.first() == Some(&b'.') {
            let frac_len = rest[1..].iter().take_while(|b| b.is_ascii_digit()).count();
            if frac_len == 0 {
                return None;
            }
            &rest[1 + frac_len..]
        } else {
            rest
        };
        let mut offset_secs: i64 = 0;
        if !rest.is_empty() && rest != b"Z" && rest != b"z" {
            let sign = match rest.first() {
                Some(b'+') => 1i64,
                Some(b'-') => -1i64,
                _ => return None,
            };
            let tz = &rest[1..];
            let parse2 = |b: &[u8]| -> Option<i64> {
                if b.len() == 2 && b.iter().all(|c| c.is_ascii_digit()) {
                    Some((b[0] - b'0') as i64 * 10 + (b[1] - b'0') as i64)
                } else {
                    None
                }
            };
            let (th, tm) = if tz.len() == 5 && tz.get(2) == Some(&b':') {
                (parse2(&tz[0..2])?, parse2(&tz[3..5])?)
            } else if tz.len() == 4 {
                (parse2(&tz[0..2])?, parse2(&tz[2..4])?)
            } else {
                return None;
            };
            if th > 23 || tm > 59 {
                return None;
            }
            offset_secs = sign * (th * 3600 + tm * 60);
        }
        let days = days_from_civil(year, month, day);
        let secs = (days + 719_162)
            .checked_mul(86_400)?
            .checked_add(hour * 3600 + minute * 60 + second)?
            .checked_sub(offset_secs)?;
        if secs < 0 {
            return None;
        }
        Some(Self(secs))
    }

    /// Format as `YYYY-MM-DDTHH:MM:SSZ` (UTC).
    pub fn to_iso8601(self) -> String {
        let days = self.0.div_euclid(86_400) - 719_162;
        let rem = self.0.rem_euclid(86_400);
        let (year, month, day) = civil_from_days(days);
        let (hour, minute, second) = (rem / 3600, (rem % 3600) / 60, rem % 60);
        format!("{year:04}-{month:02}-{day:02}T{hour:02}:{minute:02}:{second:02}Z")
    }
}

impl fmt::Display for KdbxTime {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.write_str(&self.to_iso8601())
    }
}

fn is_leap_year(year: i64) -> bool {
    (year % 4 == 0 && year % 100 != 0) || year % 400 == 0
}

fn days_in_month(year: i64, month: u32) -> u32 {
    match month {
        1 | 3 | 5 | 7 | 8 | 10 | 12 => 31,
        4 | 6 | 9 | 11 => 30,
        2 => {
            if is_leap_year(year) {
                29
            } else {
                28
            }
        }
        _ => 0,
    }
}

/// Days since 1970-01-01 for a civil date (Howard Hinnant's algorithm).
fn days_from_civil(year: i64, month: u32, day: u32) -> i64 {
    let y = if month <= 2 { year - 1 } else { year };
    let era = if y >= 0 { y } else { y - 399 } / 400;
    let yoe = y - era * 400;
    let mp = ((month + 9) % 12) as i64;
    let doy = (153 * mp + 2) / 5 + day as i64 - 1;
    let doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    era * 146_097 + doe - 719_468
}

/// Inverse of [`days_from_civil`].
fn civil_from_days(days_since_unix: i64) -> (i64, u32, u32) {
    let z = days_since_unix + 719_468;
    let era = if z >= 0 { z } else { z - 146_096 } / 146_097;
    let doe = z - era * 146_097;
    let yoe = (doe - doe / 1460 + doe / 36_524 - doe / 146_096) / 365;
    let y = yoe + era * 400;
    let doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    let mp = (5 * doy + 2) / 153;
    let day = (doy - (153 * mp + 2) / 5 + 1) as u32;
    let month = if mp < 10 { mp + 3 } else { mp - 9 } as u32;
    (if month <= 2 { y + 1 } else { y }, month, day)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn known_values() {
        assert_eq!(KdbxTime::ZERO.to_iso8601(), "0001-01-01T00:00:00Z");
        let t = KdbxTime::from_iso8601("2010-08-08T17:24:53Z").unwrap();
        assert_eq!(t.to_iso8601(), "2010-08-08T17:24:53Z");
        let leap = KdbxTime::from_iso8601("2024-02-29T23:59:59+02:00").unwrap();
        assert_eq!(leap.to_iso8601(), "2024-02-29T21:59:59Z");
        assert!(KdbxTime::from_iso8601("2023-02-29T00:00:00Z").is_none());
        assert!(KdbxTime::from_iso8601("garbage").is_none());
        assert!(KdbxTime::from_iso8601("2010-13-01T00:00:00Z").is_none());
        // Multi-byte characters must not panic the byte-oriented parser.
        assert!(KdbxTime::from_iso8601("2010-08-08T17:24:53💰").is_none());
        assert!(KdbxTime::from_iso8601("💰010-08-08T17:24:53Z").is_none());
        assert!(KdbxTime::from_iso8601("2010-08-08T17:24:53+💰💰").is_none());
    }
}
