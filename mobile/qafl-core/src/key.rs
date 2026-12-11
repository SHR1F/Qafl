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

//! Composite keys: password plus optional key file, hashed in the
//! order the parts were added, exactly as KeePassXC does.

use base64::engine::general_purpose::STANDARD as BASE64_STANDARD;
use base64::Engine;
use quick_xml::events::Event;
use quick_xml::Reader;
use sha2::{Digest, Sha256};
use zeroize::Zeroizing;

use crate::error::{Error, Result};

/// One component of a composite key. Both variants hold 32 bytes:
/// for a password, the SHA-256 of its UTF-8 encoding (as KeePassXC's
/// PasswordKey stores); for a key file, the extracted key bytes.
#[derive(Clone, PartialEq, Eq)]
enum KeyPart {
    PasswordHash(Zeroizing<[u8; 32]>),
    FileKeyBytes(Zeroizing<[u8; 32]>),
}

/// An ordered set of key parts. The raw composite key is the
/// SHA-256 of the concatenated part bytes.
#[derive(Clone, PartialEq, Eq)]
pub struct CompositeKey {
    parts: Vec<KeyPart>,
    /// A raw composite key restored with [`CompositeKey::from_raw`]
    /// (for example after a biometric unlock); replaces the parts.
    raw: Option<Zeroizing<[u8; 32]>>,
}

impl std::fmt::Debug for CompositeKey {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        write!(f, "CompositeKey(parts: {})", self.parts.len())
    }
}

impl CompositeKey {
    /// An empty composite key (its raw key is SHA-256 of nothing,
    /// matching KeePassXC databases opened with no credentials).
    pub fn new() -> Self {
        Self {
            parts: Vec::new(),
            raw: None,
        }
    }

    /// A composite key from its raw form, as [`CompositeKey::raw_bytes`]
    /// returned it. The phone keeps this (wrapped by an Android
    /// Keystore key that needs a biometric) so a biometric unlock still
    /// runs the vault's key derivation (MOBILE.md §7).
    pub fn from_raw(raw: &[u8; 32]) -> Self {
        let mut stored = Zeroizing::new([0u8; 32]);
        stored.copy_from_slice(raw);
        Self {
            parts: Vec::new(),
            raw: Some(stored),
        }
    }

    /// The raw composite key (SHA-256 over the parts, before key
    /// derivation). Treat it as secret: it opens the vault together
    /// with the file.
    pub fn raw_bytes(&self) -> Zeroizing<[u8; 32]> {
        self.raw_key()
    }

    /// A composite key from a single password part. An empty
    /// password still counts as a part.
    pub fn password(password: &str) -> Self {
        let mut key = Self::new();
        key.add_password(password);
        key
    }

    /// Whether no parts have been added.
    pub fn is_empty(&self) -> bool {
        self.parts.is_empty() && self.raw.is_none()
    }

    /// Add a password part.
    pub fn add_password(&mut self, password: &str) {
        let hash = Sha256::digest(password.as_bytes());
        let mut stored = Zeroizing::new([0u8; 32]);
        stored.copy_from_slice(&hash);
        self.parts.push(KeyPart::PasswordHash(stored));
    }

    /// Add a key-file part, interpreting `bytes` in any of the
    /// supported key file formats (XML v1, XML v2, 32 raw bytes,
    /// 64 hex characters, or SHA-256 of arbitrary contents).
    pub fn add_keyfile(&mut self, bytes: &[u8]) -> Result<()> {
        let key_bytes = parse_keyfile(bytes)?;
        self.parts.push(KeyPart::FileKeyBytes(key_bytes));
        Ok(())
    }

    /// The raw composite key: SHA-256 over the part bytes in order.
    pub(crate) fn raw_key(&self) -> Zeroizing<[u8; 32]> {
        if let Some(raw) = &self.raw {
            return raw.clone();
        }
        let mut hasher = Sha256::new();
        for part in &self.parts {
            match part {
                KeyPart::PasswordHash(hash) => hasher.update(hash.as_slice()),
                KeyPart::FileKeyBytes(bytes) => hasher.update(bytes.as_slice()),
            }
        }
        let digest = hasher.finalize();
        let mut out = Zeroizing::new([0u8; 32]);
        out.copy_from_slice(&digest);
        out
    }
}

impl Default for CompositeKey {
    fn default() -> Self {
        Self::new()
    }
}

/// Interpret key file bytes. The order and fall-through behaviour
/// mirror KeePassXC's `FileKey::load`: XML is tried first, then the
/// legacy 32-byte and 64-hex formats, finally SHA-256 of the file.
/// A structurally recognized XML key with a bad version, bad
/// encoding, or bad checksum is a hard error (no fall-through).
pub(crate) fn parse_keyfile(bytes: &[u8]) -> Result<Zeroizing<[u8; 32]>> {
    if bytes.is_empty() {
        return Err(Error::InvalidKeyFile("empty key file".to_owned()));
    }
    if let Some(key) = try_xml_keyfile(bytes)? {
        return Ok(key);
    }
    if bytes.len() == 32 {
        let mut out = Zeroizing::new([0u8; 32]);
        out.copy_from_slice(bytes);
        return Ok(out);
    }
    if bytes.len() == 64 && bytes.iter().all(|b| b.is_ascii_hexdigit()) {
        // Length and alphabet checked above; decode cannot fail on
        // a technicality, but stay panic-free regardless.
        if let Ok(decoded) = hex::decode(bytes) {
            if decoded.len() == 32 {
                let mut out = Zeroizing::new([0u8; 32]);
                out.copy_from_slice(&decoded);
                return Ok(out);
            }
        }
    }
    let digest = Sha256::digest(bytes);
    let mut out = Zeroizing::new([0u8; 32]);
    out.copy_from_slice(&digest);
    Ok(out)
}

#[derive(Clone, Copy, PartialEq, Eq)]
enum XmlKind {
    None,
    V1,
    V2,
}

/// Try to read an XML key file. `Ok(None)` means "not an XML key
/// file" (fall through to the legacy formats), as in KeePassXC.
fn try_xml_keyfile(bytes: &[u8]) -> Result<Option<Zeroizing<[u8; 32]>>> {
    let Ok(text) = std::str::from_utf8(bytes) else {
        return Ok(None);
    };
    if !text.trim_start().starts_with('<') {
        return Ok(None);
    }
    let mut reader = Reader::from_str(text);
    let mut seen_root = false;
    let mut stack: Vec<String> = Vec::new();
    let mut kind = XmlKind::None;
    // Bound the scan so a pathological file cannot spin forever;
    // the reader always advances or hits Eof, this is belt-and-braces.
    for _ in 0..1_000_000 {
        let event = match reader.read_event() {
            Ok(event) => event,
            Err(_) => return Ok(None),
        };
        match event {
            Event::Start(e) => {
                let name = local_name(e.name().as_ref());
                if !seen_root {
                    if name != "KeyFile" {
                        return Ok(None);
                    }
                    seen_root = true;
                    stack.push(name);
                    continue;
                }
                let depth = stack.len();
                stack.push(name.clone());
                if name == "Version" && depth == 2 && stack_path(&stack, "Meta") {
                    match read_leaf_text(&mut reader) {
                        Ok(version_text) => {
                            let version = version_text.trim();
                            if version.starts_with("1.0") {
                                kind = XmlKind::V1;
                            } else if version == "2.0" {
                                kind = XmlKind::V2;
                            } else {
                                return Err(Error::InvalidKeyFile(
                                    "unsupported key file version".to_owned(),
                                ));
                            }
                        }
                        Err(()) => return Ok(None),
                    }
                    stack.pop();
                } else if name == "Data" && depth == 2 && stack_path(&stack, "Key") {
                    let hash_attr = attribute_value(&e, "Hash");
                    let data_text = match read_leaf_text(&mut reader) {
                        Ok(data) => data,
                        Err(()) => return Ok(None),
                    };
                    stack.pop();
                    if kind == XmlKind::None {
                        return Err(Error::InvalidKeyFile("unexpected key file data".to_owned()));
                    }
                    let stripped: String =
                        data_text.chars().filter(|c| !c.is_whitespace()).collect();
                    if stripped.is_empty() {
                        continue;
                    }
                    let key = decode_xml_key(kind, &stripped, hash_attr.as_deref())?;
                    return Ok(Some(key));
                }
            }
            Event::Empty(e) => {
                let name = local_name(e.name().as_ref());
                if !seen_root {
                    if name != "KeyFile" {
                        return Ok(None);
                    }
                    return Ok(None);
                }
                if name == "Version" && stack.len() == 2 && stack_path(&stack, "Meta") {
                    return Err(Error::InvalidKeyFile(
                        "unsupported key file version".to_owned(),
                    ));
                }
                if name == "Data"
                    && stack.len() == 2
                    && stack_path(&stack, "Key")
                    && kind == XmlKind::None
                {
                    return Err(Error::InvalidKeyFile("unexpected key file data".to_owned()));
                }
            }
            Event::End(_) => {
                stack.pop();
                if seen_root && stack.is_empty() {
                    break;
                }
            }
            Event::Eof => break,
            _ => {}
        }
    }
    Ok(None)
}

fn stack_path(stack: &[String], middle: &str) -> bool {
    stack.len() == 3 && stack[0] == "KeyFile" && stack[1] == middle
}

fn decode_xml_key(
    kind: XmlKind,
    stripped: &str,
    hash_attr: Option<&str>,
) -> Result<Zeroizing<[u8; 32]>> {
    let decoded: Zeroizing<Vec<u8>> = Zeroizing::new(match kind {
        XmlKind::V1 => {
            if !is_base64_pattern(stripped) {
                return Err(Error::InvalidKeyFile("unexpected key file data".to_owned()));
            }
            BASE64_STANDARD
                .decode(stripped)
                .map_err(|_| Error::InvalidKeyFile("unexpected key file data".to_owned()))?
        }
        XmlKind::V2 => {
            if !stripped.bytes().all(|b| b.is_ascii_hexdigit()) {
                return Err(Error::InvalidKeyFile("unexpected key file data".to_owned()));
            }
            let bytes = hex::decode(stripped)
                .map_err(|_| Error::InvalidKeyFile("unexpected key file data".to_owned()))?;
            let digest = Sha256::digest(&bytes);
            let expected = hash_attr
                .and_then(|attr| hex::decode(attr.trim()).ok())
                .unwrap_or_default();
            if expected.len() != 4 || expected.as_slice() != &digest[0..4] {
                return Err(Error::InvalidKeyFile(
                    "key file checksum mismatch".to_owned(),
                ));
            }
            bytes
        }
        XmlKind::None => {
            return Err(Error::InvalidKeyFile("unexpected key file data".to_owned()));
        }
    });
    let mut out = Zeroizing::new([0u8; 32]);
    let take = decoded.len().min(32);
    out[..take].copy_from_slice(&decoded[..take]);
    Ok(out)
}

/// Read text content until the matching end tag. `Err(())` signals a
/// soft parse failure (caller falls through to hashed handling),
/// mirroring KeePassXC's lenient key file XML detection.
fn read_leaf_text(reader: &mut Reader<&[u8]>) -> std::result::Result<String, ()> {
    let mut text = String::new();
    for _ in 0..1_000_000 {
        match reader.read_event() {
            Ok(Event::Text(e)) => {
                let raw = e.xml10_content();
                match quick_xml::escape::unescape(&raw) {
                    Ok(unescaped) => text.push_str(&unescaped),
                    Err(_) => text.push_str(&raw),
                }
            }
            Ok(Event::CData(e)) => text.push_str(&e.xml10_content()),
            Ok(Event::GeneralRef(e)) => match resolve_reference(&e) {
                Some(ch) => text.push(ch),
                None => return Err(()),
            },
            Ok(Event::End(_)) => return Ok(text),
            Ok(Event::Eof) => return Err(()),
            Ok(Event::Start(_)) => return Err(()),
            Ok(_) => {}
            Err(_) => return Err(()),
        }
    }
    Err(())
}

/// Resolve a general/entity or character reference to a character.
pub(crate) fn resolve_reference(reference: &quick_xml::events::BytesRef<'_>) -> Option<char> {
    if reference.is_char_ref() {
        return reference.resolve_char_ref().ok().flatten();
    }
    match &**reference {
        "amp" => Some('&'),
        "lt" => Some('<'),
        "gt" => Some('>'),
        "quot" => Some('"'),
        "apos" => Some('\''),
        _ => None,
    }
}

fn local_name(qname: &str) -> String {
    match qname.split_once(':') {
        Some((_, tail)) => tail.to_owned(),
        None => qname.to_owned(),
    }
}

fn attribute_value(start: &quick_xml::events::BytesStart<'_>, name: &str) -> Option<String> {
    for attr in start.attributes() {
        let Ok(attr) = attr else {
            continue;
        };
        if local_name(attr.key.as_ref()) == name {
            return match attr.normalized_value(quick_xml::XmlVersion::Implicit1_0) {
                Ok(value) => Some(value.into_owned()),
                Err(_) => Some(attr.value.into_owned()),
            };
        }
    }
    None
}

/// KeePassXC's `Tools::isBase64` pattern:
/// `^(?:[A-Za-z0-9+/]{4})*(?:[A-Za-z0-9+/]{3}=|[A-Za-z0-9+/]{2}==)?$`
/// (case-insensitive flag is a no-op since the alphabet has both cases).
pub(crate) fn is_base64_pattern(text: &str) -> bool {
    let bytes = text.as_bytes();
    if !bytes.len().is_multiple_of(4) {
        return false;
    }
    let padding = bytes.iter().rev().take_while(|b| **b == b'=').count();
    if padding > 2 {
        return false;
    }
    let body = &bytes[..bytes.len() - padding];
    if body
        .iter()
        .any(|b| !(b.is_ascii_alphanumeric() || *b == b'+' || *b == b'/'))
    {
        return false;
    }
    // With length a multiple of 4, padding 1 leaves 3 data chars in
    // the last group and padding 2 leaves 2, as the pattern requires.
    // Any '=' inside the body was rejected by the alphabet check.
    true
}

/// Decode base64 ignoring ASCII whitespace (KeePassXC's
/// `QByteArray::fromBase64` tolerates formatting whitespace).
pub(crate) fn decode_base64_lenient(
    text: &str,
) -> std::result::Result<Vec<u8>, base64::DecodeError> {
    let stripped: String = text.chars().filter(|c| !c.is_ascii_whitespace()).collect();
    BASE64_STANDARD.decode(stripped.as_str())
}
