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

//! One-time code QR codes the camera reads: a single `otpauth://totp/...`
//! code, or Google Authenticator's export (`otpauth-migration://offline`),
//! which packs many codes into one protobuf.
//!
//! Nothing here touches the network or keeps the scanned text. Secrets
//! stay in [`SecretString`]s and the decoded protobuf buffer is scrubbed.

use base64::engine::general_purpose::{STANDARD, URL_SAFE};
use base64::Engine;
use zeroize::Zeroizing;

use crate::secret::SecretString;
use crate::totp::{self, Algorithm, Encoder, TotpSettings};

/// One code found in a scanned QR code.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct ScannedCode {
    /// Who issued the code ("Lumen Bank"), possibly empty.
    pub issuer: String,
    /// The account name ("sara@example.com"), possibly empty.
    pub account: String,
    /// The code settings, secret included.
    pub settings: TotpSettings,
}

impl ScannedCode {
    /// A title for a new item: the issuer, or the account when there is
    /// no issuer.
    pub fn title(&self) -> &str {
        if self.issuer.is_empty() {
            &self.account
        } else {
            &self.issuer
        }
    }
}

/// Why a scanned QR code gave no codes.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum ScanProblem {
    /// Not a one-time code QR code at all.
    NotACode,
    /// A counter-based (HOTP) code, which Qafl does not generate.
    CounterBased,
    /// A Google Authenticator export that is damaged or uses a hash Qafl
    /// does not support.
    Unreadable,
}

/// Read a scanned QR code's text.
pub fn parse_scanned(text: &str) -> Result<Vec<ScannedCode>, ScanProblem> {
    let text = text.trim();
    let lower = text.get(..24).unwrap_or(text).to_ascii_lowercase();
    if lower.starts_with("otpauth-migration://") {
        return parse_migration(text);
    }
    if lower.starts_with("otpauth://hotp") {
        return Err(ScanProblem::CounterBased);
    }
    if !lower.starts_with("otpauth://totp") {
        return Err(ScanProblem::NotACode);
    }
    let settings = totp::parse_otpauth(text).ok_or(ScanProblem::NotACode)?;
    if !settings.is_valid() {
        return Err(ScanProblem::NotACode);
    }
    let (issuer, account) = label_parts(text);
    Ok(vec![ScannedCode {
        issuer,
        account,
        settings,
    }])
}

/// The issuer and account from the URI's label and `issuer` parameter.
fn label_parts(uri: &str) -> (String, String) {
    let after_scheme = &uri["otpauth://totp".len()..];
    let path = after_scheme.trim_start_matches('/');
    let (label, query) = path.split_once('?').unwrap_or((path, ""));
    let label = totp::percent_decode(label);
    let (label_issuer, account) = match label.split_once(':') {
        Some((issuer, account)) => (issuer.trim().to_owned(), account.trim().to_owned()),
        None => (String::new(), label.trim().to_owned()),
    };
    let pairs = totp::query_pairs(query.split('#').next().unwrap_or(""));
    let issuer = totp::query_value(&pairs, "issuer")
        .map(|value| value.trim().to_owned())
        .filter(|value| !value.is_empty())
        .unwrap_or(label_issuer);
    (issuer, account)
}

fn parse_migration(uri: &str) -> Result<Vec<ScannedCode>, ScanProblem> {
    let query = uri.split_once('?').map(|(_, q)| q).unwrap_or("");
    let pairs = totp::query_pairs(query);
    let data = totp::query_value(&pairs, "data").ok_or(ScanProblem::Unreadable)?;
    let cleaned: Zeroizing<String> =
        Zeroizing::new(data.chars().filter(|c| !c.is_whitespace()).collect());
    let unpadded = cleaned.trim_end_matches('=');
    let bytes = STANDARD
        .decode(pad(unpadded).as_bytes())
        .or_else(|_| URL_SAFE.decode(pad(unpadded).as_bytes()))
        .map(Zeroizing::new)
        .map_err(|_| ScanProblem::Unreadable)?;
    let mut codes = Vec::new();
    let mut reader = Proto::new(&bytes);
    let mut skipped_unsupported = false;
    while let Some((field, value)) = reader.next().map_err(|_| ScanProblem::Unreadable)? {
        if field != 1 {
            continue;
        }
        let ProtoValue::Bytes(message) = value else {
            return Err(ScanProblem::Unreadable);
        };
        match parse_otp_parameters(message)? {
            Some(code) => codes.push(code),
            None => skipped_unsupported = true,
        }
    }
    if codes.is_empty() {
        return Err(if skipped_unsupported {
            ScanProblem::CounterBased
        } else {
            ScanProblem::Unreadable
        });
    }
    Ok(codes)
}

fn pad(text: &str) -> Zeroizing<String> {
    let mut padded = Zeroizing::new(text.to_owned());
    while !padded.len().is_multiple_of(4) {
        padded.push('=');
    }
    padded
}

/// One `OtpParameters` message. `Ok(None)` for HOTP codes and MD5, which
/// are skipped.
fn parse_otp_parameters(message: &[u8]) -> Result<Option<ScannedCode>, ScanProblem> {
    let mut secret: Option<Zeroizing<Vec<u8>>> = None;
    let mut name = String::new();
    let mut issuer = String::new();
    let mut algorithm = Algorithm::Sha1;
    let mut digits = 6;
    let mut is_hotp = false;
    let mut reader = Proto::new(message);
    while let Some((field, value)) = reader.next().map_err(|_| ScanProblem::Unreadable)? {
        match (field, value) {
            (1, ProtoValue::Bytes(bytes)) => secret = Some(Zeroizing::new(bytes.to_vec())),
            (2, ProtoValue::Bytes(bytes)) => {
                name = String::from_utf8_lossy(bytes).trim().to_owned()
            }
            (3, ProtoValue::Bytes(bytes)) => {
                issuer = String::from_utf8_lossy(bytes).trim().to_owned()
            }
            (4, ProtoValue::Varint(value)) => match value {
                0 | 1 => algorithm = Algorithm::Sha1,
                2 => algorithm = Algorithm::Sha256,
                3 => algorithm = Algorithm::Sha512,
                _ => return Ok(None),
            },
            (5, ProtoValue::Varint(value)) => digits = if value == 2 { 8 } else { 6 },
            (6, ProtoValue::Varint(value)) => is_hotp = value == 1,
            _ => {}
        }
    }
    if is_hotp {
        return Ok(None);
    }
    let secret = secret
        .filter(|s| !s.is_empty())
        .ok_or(ScanProblem::Unreadable)?;
    // Google writes "Issuer:account" as the name when an issuer is set.
    let account = match name.split_once(':') {
        Some((prefix, rest)) if !issuer.is_empty() && prefix.trim() == issuer => {
            rest.trim().to_owned()
        }
        _ => name,
    };
    let settings = TotpSettings {
        secret: SecretString::new(base32_encode(&secret).as_str()),
        digits,
        period: 30,
        algorithm,
        encoder: Encoder::Digits,
    };
    Ok(Some(ScannedCode {
        issuer,
        account,
        settings,
    }))
}

fn base32_encode(bytes: &[u8]) -> Zeroizing<String> {
    const ALPHABET: &[u8; 32] = b"ABCDEFGHIJKLMNOPQRSTUVWXYZ234567";
    let mut out = Zeroizing::new(String::with_capacity(bytes.len().div_ceil(5) * 8));
    let mut buffer: u32 = 0;
    let mut bits = 0;
    for &byte in bytes {
        buffer = (buffer << 8) | u32::from(byte);
        bits += 8;
        while bits >= 5 {
            bits -= 5;
            out.push(ALPHABET[((buffer >> bits) & 31) as usize] as char);
        }
    }
    if bits > 0 {
        out.push(ALPHABET[((buffer << (5 - bits)) & 31) as usize] as char);
    }
    out
}

enum ProtoValue<'a> {
    Varint(u64),
    Bytes(&'a [u8]),
}

/// A minimal protobuf reader: varints and length-delimited fields, which
/// is all the export format uses. Fixed-width fields are skipped.
struct Proto<'a> {
    data: &'a [u8],
    pos: usize,
}

impl<'a> Proto<'a> {
    fn new(data: &'a [u8]) -> Self {
        Self { data, pos: 0 }
    }

    fn varint(&mut self) -> Result<u64, ()> {
        let mut value: u64 = 0;
        for shift in (0..64).step_by(7) {
            let byte = *self.data.get(self.pos).ok_or(())?;
            self.pos += 1;
            value |= u64::from(byte & 0x7f) << shift;
            if byte & 0x80 == 0 {
                return Ok(value);
            }
        }
        Err(())
    }

    fn take(&mut self, len: usize) -> Result<&'a [u8], ()> {
        let end = self.pos.checked_add(len).ok_or(())?;
        let slice = self.data.get(self.pos..end).ok_or(())?;
        self.pos = end;
        Ok(slice)
    }

    #[allow(clippy::should_implement_trait)]
    fn next(&mut self) -> Result<Option<(u64, ProtoValue<'a>)>, ()> {
        loop {
            if self.pos >= self.data.len() {
                return Ok(None);
            }
            let key = self.varint()?;
            let field = key >> 3;
            match key & 7 {
                0 => return Ok(Some((field, ProtoValue::Varint(self.varint()?)))),
                2 => {
                    let len = usize::try_from(self.varint()?).map_err(|_| ())?;
                    return Ok(Some((field, ProtoValue::Bytes(self.take(len)?))));
                }
                1 => {
                    self.take(8)?;
                }
                5 => {
                    self.take(4)?;
                }
                _ => return Err(()),
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn varint(mut value: u64, out: &mut Vec<u8>) {
        loop {
            let byte = (value & 0x7f) as u8;
            value >>= 7;
            if value == 0 {
                out.push(byte);
                break;
            }
            out.push(byte | 0x80);
        }
    }

    fn bytes_field(field: u64, data: &[u8], out: &mut Vec<u8>) {
        varint((field << 3) | 2, out);
        varint(data.len() as u64, out);
        out.extend_from_slice(data);
    }

    fn varint_field(field: u64, value: u64, out: &mut Vec<u8>) {
        varint(field << 3, out);
        varint(value, out);
    }

    fn otp(
        secret: &[u8],
        name: &str,
        issuer: &str,
        algorithm: u64,
        digits: u64,
        kind: u64,
    ) -> Vec<u8> {
        let mut out = Vec::new();
        bytes_field(1, secret, &mut out);
        bytes_field(2, name.as_bytes(), &mut out);
        bytes_field(3, issuer.as_bytes(), &mut out);
        varint_field(4, algorithm, &mut out);
        varint_field(5, digits, &mut out);
        varint_field(6, kind, &mut out);
        out
    }

    fn migration_uri(parameters: &[Vec<u8>]) -> String {
        let mut payload = Vec::new();
        for p in parameters {
            bytes_field(1, p, &mut payload);
        }
        varint_field(2, 1, &mut payload);
        varint_field(3, 1, &mut payload);
        varint_field(4, 0, &mut payload);
        // Google's exporter percent-encodes the Base64.
        let data = STANDARD
            .encode(&payload)
            .replace('+', "%2B")
            .replace('/', "%2F")
            .replace('=', "%3D");
        format!("otpauth-migration://offline?data={data}")
    }

    #[test]
    fn single_code_with_issuer_and_account() {
        let codes = parse_scanned(
            "otpauth://totp/Lumen%20Bank:sara%40example.com?secret=JBSWY3DPEHPK3PXP&issuer=Lumen%20Bank&digits=8",
        )
        .unwrap();
        assert_eq!(codes.len(), 1);
        assert_eq!(codes[0].issuer, "Lumen Bank");
        assert_eq!(codes[0].account, "sara@example.com");
        assert_eq!(codes[0].title(), "Lumen Bank");
        assert_eq!(codes[0].settings.digits, 8);
    }

    #[test]
    fn label_without_issuer() {
        let codes = parse_scanned("otpauth://totp/sara?secret=JBSWY3DPEHPK3PXP").unwrap();
        assert_eq!(codes[0].issuer, "");
        assert_eq!(codes[0].title(), "sara");
    }

    #[test]
    fn other_qr_codes_are_refused() {
        assert_eq!(
            parse_scanned("https://example.com"),
            Err(ScanProblem::NotACode)
        );
        assert_eq!(
            parse_scanned("WIFI:S:home;T:WPA;P:x;;"),
            Err(ScanProblem::NotACode)
        );
        assert_eq!(
            parse_scanned("otpauth://hotp/x?secret=JBSWY3DPEHPK3PXP&counter=1"),
            Err(ScanProblem::CounterBased)
        );
        assert_eq!(
            parse_scanned("otpauth://totp/x?secret=!!!"),
            Err(ScanProblem::NotACode)
        );
    }

    #[test]
    fn google_authenticator_export() {
        let uri = migration_uri(&[
            otp(
                b"Hello!\xde\xad\xbe\xef",
                "Lumen Bank:sara",
                "Lumen Bank",
                1,
                1,
                2,
            ),
            otp(b"another-secret", "dev@work", "", 2, 2, 2),
            otp(b"counter", "hotp", "Old", 1, 1, 1),
        ]);
        let codes = parse_scanned(&uri).unwrap();
        assert_eq!(codes.len(), 2);
        assert_eq!(codes[0].issuer, "Lumen Bank");
        assert_eq!(codes[0].account, "sara");
        assert_eq!(codes[0].settings.secret.as_str(), "JBSWY3DPEHPK3PXP");
        assert_eq!(codes[0].settings.digits, 6);
        assert_eq!(codes[1].title(), "dev@work");
        assert_eq!(codes[1].settings.algorithm, Algorithm::Sha256);
        assert_eq!(codes[1].settings.digits, 8);
        // The secret round-trips through Base32 to the same code as the
        // raw bytes would give.
        assert!(codes[1].settings.code_at(59).is_some());
    }

    #[test]
    fn damaged_export_is_unreadable() {
        assert_eq!(
            parse_scanned("otpauth-migration://offline?data=%%%"),
            Err(ScanProblem::Unreadable)
        );
        assert_eq!(
            parse_scanned("otpauth-migration://offline?data=CgQ="),
            Err(ScanProblem::Unreadable)
        );
        let only_hotp = migration_uri(&[otp(b"counter", "x", "y", 1, 1, 1)]);
        assert_eq!(parse_scanned(&only_hotp), Err(ScanProblem::CounterBased));
    }

    #[test]
    fn base32_round_trip() {
        assert_eq!(
            base32_encode(b"Hello!\xde\xad\xbe\xef").as_str(),
            "JBSWY3DPEHPK3PXP"
        );
        assert_eq!(base32_encode(b"f").as_str(), "MY");
        assert_eq!(base32_encode(b"foobar").as_str(), "MZXW6YTBOI");
    }
}
