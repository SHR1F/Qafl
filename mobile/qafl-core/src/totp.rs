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

//! One-time codes: RFC 6238 TOTP and Steam Guard codes, read from and
//! written to entries the way KeePassXC does.
//!
//! Read, in KeePassXC's order:
//! 1. `TOTP Settings` (`30;6`, `30;S` for Steam, or KeeOtp's
//!    `key=...&size=...&step=...`) with the secret in `TOTP Seed`;
//! 2. `otp` holding an `otpauth://totp/...` URI;
//! 3. KeePass 2's `TimeOtp-Secret-Base32` and its siblings.
//!
//! Written: always the `otp` URI form, as KeePassXC writes new codes.
//!
//! The secret and the generated codes are held in zeroizing buffers.

use hmac::{Hmac, KeyInit, Mac};
use zeroize::Zeroizing;

use crate::model::Entry;
use crate::secret::SecretString;

/// KeePassXC's `otp` attribute.
pub const ATTRIBUTE_OTP: &str = "otp";
/// KeePassXC's legacy seed attribute.
pub const ATTRIBUTE_SEED: &str = "TOTP Seed";
/// KeePassXC's legacy settings attribute.
pub const ATTRIBUTE_SETTINGS: &str = "TOTP Settings";
const KP2_SECRET: &str = "TimeOtp-Secret-Base32";
const KP2_ALGORITHM: &str = "TimeOtp-Algorithm";
const KP2_LENGTH: &str = "TimeOtp-Length";
const KP2_PERIOD: &str = "TimeOtp-Period";

macro_rules! hmac_with {
    ($digest:ty, $key:expr, $message:expr) => {{
        let mut mac =
            <Hmac<$digest> as KeyInit>::new_from_slice($key).expect("HMAC takes any key length");
        mac.update($message);
        mac.finalize().into_bytes().to_vec()
    }};
}

const STEAM_ALPHABET: &[u8] = b"23456789BCDFGHJKMNPQRTVWXY";

/// HMAC hash of the code.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub enum Algorithm {
    /// HMAC-SHA-1 (the default).
    #[default]
    Sha1,
    /// HMAC-SHA-256.
    Sha256,
    /// HMAC-SHA-512.
    Sha512,
}

impl Algorithm {
    fn from_name(name: &str) -> Self {
        match name.to_ascii_uppercase().as_str() {
            "SHA512" | "HMAC-SHA-512" | "SHA-512" => Self::Sha512,
            "SHA256" | "HMAC-SHA-256" | "SHA-256" => Self::Sha256,
            _ => Self::Sha1,
        }
    }

    fn name(self) -> &'static str {
        match self {
            Self::Sha1 => "SHA1",
            Self::Sha256 => "SHA256",
            Self::Sha512 => "SHA512",
        }
    }
}

/// How the code is spelled.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub enum Encoder {
    /// Decimal digits (RFC 6238).
    #[default]
    Digits,
    /// Steam Guard: 5 characters from Steam's alphabet.
    Steam,
}

/// One entry's one-time code settings. `Debug` never shows the secret.
#[derive(Clone, PartialEq, Eq)]
pub struct TotpSettings {
    /// The shared secret, Base32 as stored (sanitised on use).
    pub secret: SecretString,
    /// Number of characters (1 to 10).
    pub digits: u32,
    /// Seconds per code (1 to 86400).
    pub period: u32,
    /// HMAC hash.
    pub algorithm: Algorithm,
    /// Digits or Steam.
    pub encoder: Encoder,
}

impl std::fmt::Debug for TotpSettings {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        f.debug_struct("TotpSettings")
            .field("digits", &self.digits)
            .field("period", &self.period)
            .field("algorithm", &self.algorithm)
            .field("encoder", &self.encoder)
            .finish_non_exhaustive()
    }
}

/// A generated code and its timing. The code is scrubbed on drop.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct TotpCode {
    /// The code characters.
    pub code: SecretString,
    /// Seconds until the next code.
    pub remaining: u32,
    /// Seconds per code.
    pub period: u32,
}

impl TotpSettings {
    /// RFC 6238 defaults (6 digits, 30 s, SHA-1) for a Base32 secret.
    pub fn new(secret: &str) -> Self {
        Self {
            secret: SecretString::new(secret.trim()),
            digits: 6,
            period: 30,
            algorithm: Algorithm::Sha1,
            encoder: Encoder::Digits,
        }
    }

    fn bounded(mut self) -> Self {
        self.digits = self.digits.clamp(1, 10);
        self.period = self.period.clamp(1, 86_400);
        self
    }

    /// Whether the secret decodes to at least one byte.
    pub fn is_valid(&self) -> bool {
        base32_decode(&self.secret).is_some_and(|key| !key.is_empty())
    }

    /// The code for `unix_time` (seconds), or `None` when the secret is
    /// not valid Base32.
    pub fn code_at(&self, unix_time: u64) -> Option<TotpCode> {
        let key = base32_decode(&self.secret)?;
        if key.is_empty() {
            return None;
        }
        let period = u64::from(self.period.max(1));
        let counter = (unix_time / period).to_be_bytes();
        let digest: Zeroizing<Vec<u8>> = Zeroizing::new(match self.algorithm {
            Algorithm::Sha1 => hmac_with!(sha1::Sha1, &key, &counter),
            Algorithm::Sha256 => hmac_with!(sha2::Sha256, &key, &counter),
            Algorithm::Sha512 => hmac_with!(sha2::Sha512, &key, &counter),
        });
        let offset = (digest[digest.len() - 1] & 0x0f) as usize;
        let binary = (u64::from(digest[offset] & 0x7f) << 24)
            | (u64::from(digest[offset + 1]) << 16)
            | (u64::from(digest[offset + 2]) << 8)
            | u64::from(digest[offset + 3]);
        let mut out = Zeroizing::new(String::new());
        match self.encoder {
            Encoder::Digits => {
                let digits = self.digits.clamp(1, 10);
                let value = binary % 10u64.pow(digits);
                out.push_str(&format!("{value:0width$}", width = digits as usize));
            }
            Encoder::Steam => {
                let base = STEAM_ALPHABET.len() as u64;
                let mut value = binary % base.pow(5);
                for _ in 0..5 {
                    out.push(STEAM_ALPHABET[(value % base) as usize] as char);
                    value /= base;
                }
            }
        }
        let remaining = (period - unix_time % period) as u32;
        Some(TotpCode {
            code: SecretString::new(out.as_str()),
            remaining,
            period: self.period,
        })
    }

    /// The `otpauth://` URI KeePassXC writes for these settings.
    pub fn to_uri(&self, title: &str, username: &str) -> SecretString {
        let issuer = if title.is_empty() {
            "KeePassXC".to_owned()
        } else {
            percent_encode(title)
        };
        let account = if username.is_empty() {
            "none".to_owned()
        } else {
            percent_encode(username)
        };
        let secret = Zeroizing::new(sanitize_base32(&self.secret));
        let mut uri = format!(
            "otpauth://totp/{issuer}:{account}?secret={}&period={}&digits={}&issuer={issuer}",
            percent_encode(&secret),
            self.period,
            match self.encoder {
                Encoder::Steam => 5,
                Encoder::Digits => self.digits,
            }
        );
        if self.encoder == Encoder::Steam {
            uri.push_str("&encoder=steam");
        }
        if self.algorithm != Algorithm::Sha1 {
            uri.push_str("&algorithm=");
            uri.push_str(self.algorithm.name());
        }
        SecretString::new(uri)
    }
}

/// KeePassXC's `Base32::sanitizeInput`: `0`→`O`, `1`→`L`, `8`→`B`,
/// anything outside the alphabet dropped, upper case.
fn sanitize_base32(input: &str) -> String {
    input
        .chars()
        .filter_map(|c| match c {
            '0' => Some('O'),
            '1' => Some('L'),
            '8' => Some('B'),
            'a'..='z' => Some(c.to_ascii_uppercase()),
            'A'..='Z' | '2'..='7' => Some(c),
            _ => None,
        })
        .collect()
}

pub(crate) fn base32_decode(input: &str) -> Option<Zeroizing<Vec<u8>>> {
    let clean = Zeroizing::new(sanitize_base32(input));
    let mut out = Zeroizing::new(Vec::with_capacity(clean.len() * 5 / 8));
    let mut buffer: u64 = 0;
    let mut bits = 0;
    for c in clean.bytes() {
        let value = match c {
            b'A'..=b'Z' => c - b'A',
            b'2'..=b'7' => c - b'2' + 26,
            _ => return None,
        };
        buffer = (buffer << 5) | u64::from(value);
        bits += 5;
        if bits >= 8 {
            bits -= 8;
            out.push((buffer >> bits) as u8);
            buffer &= (1 << bits) - 1;
        }
    }
    Some(out)
}

/// `QUrl::toPercentEncoding`: everything but `A-Z a-z 0-9 - . _ ~`.
fn percent_encode(text: &str) -> String {
    let mut out = String::with_capacity(text.len());
    for byte in text.bytes() {
        if byte.is_ascii_alphanumeric() || matches!(byte, b'-' | b'.' | b'_' | b'~') {
            out.push(byte as char);
        } else {
            out.push_str(&format!("%{byte:02X}"));
        }
    }
    out
}

pub(crate) fn percent_decode(text: &str) -> String {
    let bytes = text.as_bytes();
    let mut out = Vec::with_capacity(bytes.len());
    let mut i = 0;
    while i < bytes.len() {
        if bytes[i] == b'%' && i + 2 < bytes.len() {
            let hex = |b: u8| (b as char).to_digit(16);
            if let (Some(high), Some(low)) = (hex(bytes[i + 1]), hex(bytes[i + 2])) {
                out.push((high * 16 + low) as u8);
                i += 3;
                continue;
            }
        }
        out.push(bytes[i]);
        i += 1;
    }
    String::from_utf8_lossy(&out).into_owned()
}

pub(crate) fn query_pairs(query: &str) -> Vec<(String, Zeroizing<String>)> {
    query
        .split('&')
        .filter(|pair| !pair.is_empty())
        .map(|pair| {
            let (key, value) = pair.split_once('=').unwrap_or((pair, ""));
            (
                percent_decode(key).to_ascii_lowercase(),
                Zeroizing::new(percent_decode(value)),
            )
        })
        .collect()
}

pub(crate) fn query_value<'a>(
    pairs: &'a [(String, Zeroizing<String>)],
    key: &str,
) -> Option<&'a str> {
    pairs
        .iter()
        .find(|(k, _)| k == key)
        .map(|(_, v)| v.as_str())
}

/// Parse an `otpauth://totp/...` URI (a KeePassXC `otp` field or a
/// scanned QR code). HOTP and anything without a secret return `None`.
pub fn parse_otpauth(uri: &str) -> Option<TotpSettings> {
    let uri = uri.trim();
    let rest = uri
        .get(..10)
        .filter(|head| head.eq_ignore_ascii_case("otpauth://"))
        .map(|_| &uri[10..])?;
    let (kind, rest) = rest.split_once('/').unwrap_or((rest, ""));
    if !kind.eq_ignore_ascii_case("totp") {
        return None;
    }
    let query = rest.split_once('?').map(|(_, q)| q).unwrap_or("");
    let pairs = query_pairs(query.split('#').next().unwrap_or(""));
    let secret = query_value(&pairs, "secret").filter(|s| !s.is_empty())?;
    let mut settings = TotpSettings::new(secret);
    if let Some(digits) = query_value(&pairs, "digits").and_then(|d| d.parse().ok()) {
        settings.digits = digits;
    }
    if let Some(period) = query_value(&pairs, "period").and_then(|p| p.parse().ok()) {
        settings.period = period;
    }
    if let Some(algorithm) = query_value(&pairs, "algorithm") {
        settings.algorithm = Algorithm::from_name(algorithm);
    }
    if query_value(&pairs, "encoder").is_some_and(|e| e.eq_ignore_ascii_case("steam")) {
        settings.encoder = Encoder::Steam;
        settings.digits = 5;
    }
    Some(settings.bounded())
}

/// KeePassXC's legacy `TOTP Settings` value with its `TOTP Seed`.
fn parse_legacy(raw_settings: &str, seed: &str) -> Option<TotpSettings> {
    if raw_settings.contains("key=") {
        // KeeOtp: key=...&size=...&step=...&otpHashMode=...
        let pairs = query_pairs(raw_settings);
        let key = query_value(&pairs, "key").filter(|k| !k.is_empty())?;
        let mut settings = TotpSettings::new(key);
        if let Some(size) = query_value(&pairs, "size").and_then(|s| s.parse().ok()) {
            settings.digits = size;
        }
        if let Some(step) = query_value(&pairs, "step").and_then(|s| s.parse().ok()) {
            settings.period = step;
        }
        if let Some(mode) = query_value(&pairs, "otphashmode") {
            settings.algorithm = Algorithm::from_name(mode);
        }
        return Some(settings.bounded());
    }
    if seed.trim().is_empty() {
        return None;
    }
    let mut settings = TotpSettings::new(seed);
    let parts: Vec<&str> = raw_settings.split(';').collect();
    if parts.len() >= 2 {
        if parts[1] == "S" {
            settings.encoder = Encoder::Steam;
            settings.digits = 5;
        } else {
            settings.period = parts[0].trim().parse().unwrap_or(0);
            settings.digits = parts[1].trim().parse().unwrap_or(0);
        }
    }
    Some(settings.bounded())
}

/// The entry's one-time code settings, read in KeePassXC's order.
pub fn from_entry(entry: &Entry) -> Option<TotpSettings> {
    if let Some(raw) = entry.field_value(ATTRIBUTE_SETTINGS) {
        return parse_legacy(raw, entry.field_value(ATTRIBUTE_SEED).unwrap_or(""));
    }
    if let Some(raw) = entry.field_value(ATTRIBUTE_OTP) {
        return parse_otpauth(raw).or_else(|| {
            // KeePassXC also reads KeeOtp's form from `otp`.
            raw.contains("key=")
                .then(|| parse_legacy(raw, ""))
                .flatten()
        });
    }
    if let Some(secret) = entry.field_value(KP2_SECRET).filter(|s| !s.is_empty()) {
        let mut settings = TotpSettings::new(secret);
        if let Some(algorithm) = entry.field_value(KP2_ALGORITHM).filter(|a| !a.is_empty()) {
            settings.algorithm = Algorithm::from_name(algorithm);
        }
        if let Some(length) = entry.field_value(KP2_LENGTH).and_then(|l| l.parse().ok()) {
            settings.digits = length;
        }
        if let Some(period) = entry.field_value(KP2_PERIOD).and_then(|p| p.parse().ok()) {
            settings.period = period;
        }
        return Some(settings.bounded());
    }
    None
}

/// Whether the entry has a one-time code that can be generated.
pub fn has_totp(entry: &Entry) -> bool {
    from_entry(entry).is_some_and(|s| s.is_valid())
}

/// Store `settings` on the entry in the `otp` form (protected), and
/// remove the legacy fields, as KeePassXC's `Entry::setTotp` does.
/// `None` removes the code.
pub fn write_to_entry(entry: &mut Entry, settings: Option<&TotpSettings>) {
    entry.fields.retain(|f| {
        f.key != ATTRIBUTE_OTP && f.key != ATTRIBUTE_SEED && f.key != ATTRIBUTE_SETTINGS
    });
    if let Some(settings) = settings {
        let uri = settings.to_uri(entry.title(), entry.username());
        entry.set_field_protected(ATTRIBUTE_OTP, uri.as_str(), true);
    }
}

/// Group a code for display: `482 913`, `4829 1305`; Steam codes as is.
pub fn format_code(code: &str) -> String {
    match code.len() {
        6 => format!("{} {}", &code[..3], &code[3..]),
        8 => format!("{} {}", &code[..4], &code[4..]),
        _ => code.to_owned(),
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    // RFC 6238 appendix B secrets, in Base32.
    const SHA1_SECRET: &str = "GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQ"; // "12345678901234567890"
    const SHA256_SECRET: &str = "GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQGEZA";
    const SHA512_SECRET: &str = "GEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQGEZDGNBVGY3TQOJQGEZDGNA";

    fn rfc(secret: &str, algorithm: Algorithm, time: u64) -> String {
        let mut settings = TotpSettings::new(secret);
        settings.digits = 8;
        settings.algorithm = algorithm;
        settings.code_at(time).unwrap().code.as_str().to_owned()
    }

    #[test]
    fn rfc_6238_vectors() {
        let cases = [
            (59, "94287082", "46119246", "90693936"),
            (1_111_111_109, "07081804", "68084774", "25091201"),
            (1_111_111_111, "14050471", "67062674", "99943326"),
            (1_234_567_890, "89005924", "91819424", "93441116"),
            (2_000_000_000, "69279037", "90698825", "38618901"),
            (20_000_000_000, "65353130", "77737706", "47863826"),
        ];
        for (time, sha1, sha256, sha512) in cases {
            assert_eq!(rfc(SHA1_SECRET, Algorithm::Sha1, time), sha1, "{time}");
            assert_eq!(
                rfc(SHA256_SECRET, Algorithm::Sha256, time),
                sha256,
                "{time}"
            );
            assert_eq!(
                rfc(SHA512_SECRET, Algorithm::Sha512, time),
                sha512,
                "{time}"
            );
        }
    }

    #[test]
    fn steam_codes_match_keepassxc() {
        // KeePassXC TestTotp::testSteamTotp.
        let settings = parse_legacy("30;S", "63BEDWCQZKTQWPESARIERL5DTTQFCJTK").unwrap();
        assert_eq!(settings.encoder, Encoder::Steam);
        assert_eq!(
            settings.code_at(1_511_200_518).unwrap().code.as_str(),
            "FR8RV"
        );
        assert_eq!(
            settings.code_at(1_511_200_714).unwrap().code.as_str(),
            "9P3VP"
        );
    }

    #[test]
    fn remaining_seconds() {
        let settings = TotpSettings::new(SHA1_SECRET);
        assert_eq!(settings.code_at(60).unwrap().remaining, 30);
        assert_eq!(settings.code_at(89).unwrap().remaining, 1);
    }

    #[test]
    fn reads_every_keepassxc_form() {
        let mut entry = Entry::new();
        entry.set_field("otp", "otpauth://totp/GitHub:sara?secret=JBSWY3DPEHPK3PXP&period=60&digits=8&algorithm=SHA256&issuer=GitHub");
        let s = from_entry(&entry).unwrap();
        assert_eq!(
            (s.period, s.digits, s.algorithm),
            (60, 8, Algorithm::Sha256)
        );

        let mut entry = Entry::new();
        entry.set_field("TOTP Seed", "JBSWY3DPEHPK3PXP");
        entry.set_field("TOTP Settings", "45;7");
        let s = from_entry(&entry).unwrap();
        assert_eq!((s.period, s.digits), (45, 7));

        let mut entry = Entry::new();
        entry.set_field(
            "TOTP Settings",
            "key=JBSWY3DPEHPK3PXP&size=8&step=30&otpHashMode=Sha512",
        );
        let s = from_entry(&entry).unwrap();
        assert_eq!((s.digits, s.algorithm), (8, Algorithm::Sha512));

        let mut entry = Entry::new();
        entry.set_field("TimeOtp-Secret-Base32", "JBSWY3DPEHPK3PXP");
        entry.set_field("TimeOtp-Length", "8");
        entry.set_field("TimeOtp-Algorithm", "HMAC-SHA-256");
        let s = from_entry(&entry).unwrap();
        assert_eq!((s.digits, s.algorithm), (8, Algorithm::Sha256));

        assert!(from_entry(&Entry::new()).is_none());
    }

    #[test]
    fn writes_the_otp_form_like_keepassxc() {
        let mut entry = Entry::new();
        entry.set_title("My Bank");
        entry.set_username("sara@example.com");
        entry.set_field("TOTP Seed", "JBSWY3DPEHPK3PXP");
        entry.set_field("TOTP Settings", "30;6");
        let settings = from_entry(&entry).unwrap();
        write_to_entry(&mut entry, Some(&settings));
        assert!(entry.field_value("TOTP Seed").is_none());
        assert!(entry.field_value("TOTP Settings").is_none());
        assert_eq!(
            entry.field_value("otp"),
            Some("otpauth://totp/My%20Bank:sara%40example.com?secret=JBSWY3DPEHPK3PXP&period=30&digits=6&issuer=My%20Bank")
        );
        assert!(
            entry
                .fields
                .iter()
                .find(|f| f.key == "otp")
                .unwrap()
                .protected
        );
        let back = from_entry(&entry).unwrap();
        assert_eq!(back, settings);

        let mut steam = settings.clone();
        steam.encoder = Encoder::Steam;
        assert!(steam
            .to_uri("S", "u")
            .as_str()
            .ends_with("digits=5&issuer=S&encoder=steam"));
    }

    #[test]
    fn sanitizes_secrets_like_keepassxc() {
        let a = TotpSettings::new("jbsw y3dp-ehpk 3pxp");
        let b = TotpSettings::new("JBSWY3DPEHPK3PXP");
        assert_eq!(a.code_at(1_000).unwrap(), b.code_at(1_000).unwrap());
        assert!(!TotpSettings::new("!!!").is_valid());
    }

    #[test]
    fn debug_hides_the_secret() {
        let text = format!("{:?}", TotpSettings::new("JBSWY3DPEHPK3PXP"));
        assert!(!text.contains("JBSW"));
    }

    #[test]
    fn formats_codes() {
        assert_eq!(format_code("482913"), "482 913");
        assert_eq!(format_code("48291305"), "4829 1305");
        assert_eq!(format_code("FR8RV"), "FR8RV");
    }
}
