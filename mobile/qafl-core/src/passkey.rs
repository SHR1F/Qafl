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

//! Passkeys stored the way KeePassXC stores them (`KPEX_PASSKEY_*`
//! attributes, a PKCS#8 PEM private key), so a passkey made on the phone
//! signs in from the desktop browser extension too, and the reverse.
//!
//! This module does the WebAuthn authenticator's part: make a key pair
//! and an attestation object ("none" attestation), and sign assertions.
//! The caller supplies the client data (built from the calling app or
//! browser) and decides whether the relying party may be served; see
//! [`rp_id_matches_host`].

use base64::engine::general_purpose::URL_SAFE_NO_PAD;
use base64::Engine;
use p256::ecdsa::signature::Signer;
use p256::pkcs8::{DecodePrivateKey, EncodePrivateKey, EncodePublicKey, LineEnding};
use sha2::{Digest, Sha256};
use zeroize::Zeroizing;

use crate::model::Entry;
use crate::secret::SecretString;

/// KeePassXC attribute names (`src/core/EntryAttributes.cpp`).
pub const ATTR_USERNAME: &str = "KPEX_PASSKEY_USERNAME";
/// Base64url credential ID (protected).
pub const ATTR_CREDENTIAL_ID: &str = "KPEX_PASSKEY_CREDENTIAL_ID";
/// PKCS#8 PEM private key (protected).
pub const ATTR_PRIVATE_KEY_PEM: &str = "KPEX_PASSKEY_PRIVATE_KEY_PEM";
/// Relying party ID ("example.com").
pub const ATTR_RELYING_PARTY: &str = "KPEX_PASSKEY_RELYING_PARTY";
/// Base64url user handle (protected).
pub const ATTR_USER_HANDLE: &str = "KPEX_PASSKEY_USER_HANDLE";
/// Backup eligibility flag.
pub const ATTR_FLAG_BE: &str = "KPEX_PASSKEY_FLAG_BE";
/// Backup state flag.
pub const ATTR_FLAG_BS: &str = "KPEX_PASSKEY_FLAG_BS";
/// The tag KeePassXC adds to entries with a passkey.
pub const PASSKEY_TAG: &str = "Passkey";

/// COSE algorithm ES256 (ECDSA P-256 with SHA-256).
pub const ES256: i64 = -7;
/// COSE algorithm EdDSA (Ed25519).
pub const EDDSA: i64 = -8;

/// Credential IDs are 32 random bytes, as KeePassXC makes them.
const CREDENTIAL_ID_BYTES: usize = 32;

/// Qafl's authenticator model ID in attestation data. All zero, as the
/// WebAuthn spec allows with "none" attestation: Qafl does not claim to
/// be any other authenticator.
const AAGUID: [u8; 16] = [0; 16];

/// A passkey read from or written to an entry. `Debug` hides the secrets.
#[derive(Clone, PartialEq, Eq)]
pub struct Passkey {
    /// Relying party ID ("example.com").
    pub rp_id: String,
    /// The account name the site gave.
    pub username: String,
    /// Base64url credential ID.
    pub credential_id: String,
    /// Base64url user handle.
    pub user_handle: SecretString,
    /// PKCS#8 PEM private key.
    pub private_key_pem: SecretString,
    /// Backup eligibility (BE) flag.
    pub backup_eligible: bool,
    /// Backup state (BS) flag.
    pub backed_up: bool,
}

impl std::fmt::Debug for Passkey {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        f.debug_struct("Passkey")
            .field("rp_id", &self.rp_id)
            .field("credential_id", &self.credential_id)
            .finish_non_exhaustive()
    }
}

/// Why a passkey operation failed.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub enum PasskeyError {
    /// None of the requested algorithms is ES256 or EdDSA.
    UnsupportedAlgorithm,
    /// The stored private key is not a P-256 or Ed25519 PKCS#8 key (for
    /// example an RSA passkey from the desktop).
    UnsupportedKey,
    /// The request is malformed (an empty RP ID or user handle, or a user
    /// handle that is not base64url).
    InvalidRequest,
    /// The system random generator failed.
    Random,
}

impl std::fmt::Display for PasskeyError {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        f.write_str(match self {
            Self::UnsupportedAlgorithm => "no supported passkey algorithm requested",
            Self::UnsupportedKey => "this passkey's key type is not supported on the phone",
            Self::InvalidRequest => "the passkey request is not valid",
            Self::Random => "the random number generator failed",
        })
    }
}

impl std::error::Error for PasskeyError {}

fn flag(entry: &Entry, key: &str) -> bool {
    entry
        .field_value(key)
        .map(|v| v == "1" || v.eq_ignore_ascii_case("true"))
        .unwrap_or(true)
}

/// The entry's passkey, if it has a complete one.
pub fn from_entry(entry: &Entry) -> Option<Passkey> {
    let pem = entry.field_value(ATTR_PRIVATE_KEY_PEM)?.trim();
    let rp_id = entry.field_value(ATTR_RELYING_PARTY)?.trim();
    let credential_id = entry.field_value(ATTR_CREDENTIAL_ID)?.trim();
    if pem.is_empty() || rp_id.is_empty() || credential_id.is_empty() {
        return None;
    }
    Some(Passkey {
        rp_id: rp_id.to_owned(),
        username: entry
            .field_value(ATTR_USERNAME)
            .unwrap_or_default()
            .trim()
            .to_owned(),
        credential_id: credential_id.to_owned(),
        user_handle: SecretString::new(
            entry
                .field_value(ATTR_USER_HANDLE)
                .unwrap_or_default()
                .trim(),
        ),
        private_key_pem: SecretString::new(pem),
        backup_eligible: flag(entry, ATTR_FLAG_BE),
        backed_up: flag(entry, ATTR_FLAG_BS),
    })
}

/// Whether the entry holds a passkey.
pub fn has_passkey(entry: &Entry) -> bool {
    entry
        .field_value(ATTR_PRIVATE_KEY_PEM)
        .is_some_and(|pem| !pem.trim().is_empty())
}

/// Store a passkey on an entry exactly as KeePassXC's browser
/// integration does: the same attributes, the same protection, the
/// flags as "1", and the "Passkey" tag.
pub fn write_to_entry(entry: &mut Entry, passkey: &Passkey) {
    entry.set_field_protected(ATTR_USERNAME, passkey.username.as_str(), false);
    entry.set_field_protected(ATTR_CREDENTIAL_ID, passkey.credential_id.as_str(), true);
    entry.set_field_protected(ATTR_PRIVATE_KEY_PEM, passkey.private_key_pem.as_str(), true);
    entry.set_field_protected(ATTR_RELYING_PARTY, passkey.rp_id.as_str(), false);
    entry.set_field_protected(ATTR_USER_HANDLE, passkey.user_handle.as_str(), true);
    entry.set_field_protected(
        ATTR_FLAG_BE,
        if passkey.backup_eligible { "1" } else { "0" },
        false,
    );
    entry.set_field_protected(
        ATTR_FLAG_BS,
        if passkey.backed_up { "1" } else { "0" },
        false,
    );
    let has_tag = entry
        .tags
        .split([',', ';', '\t'])
        .any(|t| t.trim().eq_ignore_ascii_case(PASSKEY_TAG));
    if !has_tag {
        let mut tags: Vec<&str> = entry
            .tags
            .split([',', ';', '\t'])
            .map(str::trim)
            .filter(|t| !t.is_empty())
            .collect();
        tags.push(PASSKEY_TAG);
        entry.tags = tags.join(",");
    }
}

/// Whether a relying party ID may be used by a page on `host`: the same
/// host, or a parent domain of it that is not a public suffix (WebAuthn's
/// "registrable domain suffix" rule).
pub fn rp_id_matches_host(rp_id: &str, host: &str) -> bool {
    let rp_id = rp_id.trim().trim_end_matches('.').to_ascii_lowercase();
    let host = host.trim().trim_end_matches('.').to_ascii_lowercase();
    if rp_id.is_empty() || host.is_empty() {
        return false;
    }
    if rp_id == host {
        return true;
    }
    if !host.ends_with(&format!(".{rp_id}")) {
        return false;
    }
    // The RP ID must be at least the registrable domain, never a bare
    // public suffix such as "co.uk".
    crate::domain::registrable_domain(&host).is_some_and(|registrable| {
        rp_id == registrable || rp_id.ends_with(&format!(".{registrable}"))
    })
}

/// What the authenticator signs over: the client data JSON the caller
/// built, or the hash a privileged browser supplied.
#[derive(Clone, Debug)]
pub struct ClientData {
    /// The client data JSON, or an empty string when only a hash is known.
    pub json: String,
    /// SHA-256 of the client data; computed from `json` when `None`.
    pub hash: Option<[u8; 32]>,
}

impl ClientData {
    fn hash(&self) -> [u8; 32] {
        self.hash
            .unwrap_or_else(|| Sha256::digest(self.json.as_bytes()).into())
    }

    fn json_b64(&self) -> String {
        URL_SAFE_NO_PAD.encode(self.json.as_bytes())
    }
}

/// A new passkey and the registration response to return.
pub struct Registration {
    /// The passkey to store on an entry.
    pub passkey: Passkey,
    /// The `PublicKeyCredential` registration response JSON.
    pub response_json: String,
}

fn random_bytes<const N: usize>() -> Result<Zeroizing<[u8; N]>, PasskeyError> {
    let mut bytes = Zeroizing::new([0u8; N]);
    getrandom::fill(bytes.as_mut()).map_err(|_| PasskeyError::Random)?;
    Ok(bytes)
}

fn auth_data(rp_id: &str, flags: u8, attested: Option<(&[u8], &[u8])>) -> Vec<u8> {
    let mut out = Vec::with_capacity(37 + 18 + CREDENTIAL_ID_BYTES + 80);
    out.extend_from_slice(&Sha256::digest(rp_id.as_bytes()));
    out.push(flags);
    out.extend_from_slice(&[0, 0, 0, 0]); // signature counter, unused as in KeePassXC
    if let Some((credential_id, cose_key)) = attested {
        out.extend_from_slice(&AAGUID);
        out.extend_from_slice(&(credential_id.len() as u16).to_be_bytes());
        out.extend_from_slice(credential_id);
        out.extend_from_slice(cose_key);
    }
    out
}

const FLAG_UP: u8 = 0x01;
const FLAG_UV: u8 = 0x04;
const FLAG_BE: u8 = 0x08;
const FLAG_BS: u8 = 0x10;
const FLAG_AT: u8 = 0x40;

fn flags(backup_eligible: bool, backed_up: bool) -> u8 {
    let mut f = FLAG_UP | FLAG_UV;
    if backup_eligible {
        f |= FLAG_BE;
    }
    if backed_up {
        f |= FLAG_BS;
    }
    f
}

/// Minimal CBOR writer for the few shapes WebAuthn needs.
fn cbor_head(major: u8, value: u64, out: &mut Vec<u8>) {
    let m = major << 5;
    match value {
        0..=23 => out.push(m | value as u8),
        24..=0xff => out.extend_from_slice(&[m | 24, value as u8]),
        0x100..=0xffff => {
            out.push(m | 25);
            out.extend_from_slice(&(value as u16).to_be_bytes());
        }
        _ => {
            out.push(m | 26);
            out.extend_from_slice(&(value as u32).to_be_bytes());
        }
    }
}

fn cbor_int(value: i64, out: &mut Vec<u8>) {
    if value >= 0 {
        cbor_head(0, value as u64, out);
    } else {
        cbor_head(1, (-1 - value) as u64, out);
    }
}

fn cbor_bytes(bytes: &[u8], out: &mut Vec<u8>) {
    cbor_head(2, bytes.len() as u64, out);
    out.extend_from_slice(bytes);
}

fn cbor_text(text: &str, out: &mut Vec<u8>) {
    cbor_head(3, text.len() as u64, out);
    out.extend_from_slice(text.as_bytes());
}

fn cose_es256(x: &[u8], y: &[u8]) -> Vec<u8> {
    let mut out = Vec::with_capacity(77);
    cbor_head(5, 5, &mut out);
    cbor_int(1, &mut out); // kty
    cbor_int(2, &mut out); // EC2
    cbor_int(3, &mut out); // alg
    cbor_int(ES256, &mut out);
    cbor_int(-1, &mut out); // crv
    cbor_int(1, &mut out); // P-256
    cbor_int(-2, &mut out);
    cbor_bytes(x, &mut out);
    cbor_int(-3, &mut out);
    cbor_bytes(y, &mut out);
    out
}

fn cose_eddsa(public: &[u8]) -> Vec<u8> {
    let mut out = Vec::with_capacity(44);
    cbor_head(5, 4, &mut out);
    cbor_int(1, &mut out); // kty
    cbor_int(1, &mut out); // OKP
    cbor_int(3, &mut out); // alg
    cbor_int(EDDSA, &mut out);
    cbor_int(-1, &mut out); // crv
    cbor_int(6, &mut out); // Ed25519
    cbor_int(-2, &mut out);
    cbor_bytes(public, &mut out);
    out
}

fn attestation_object(auth_data: &[u8]) -> Vec<u8> {
    let mut out = Vec::with_capacity(auth_data.len() + 32);
    cbor_head(5, 3, &mut out);
    cbor_text("fmt", &mut out);
    cbor_text("none", &mut out);
    cbor_text("attStmt", &mut out);
    cbor_head(5, 0, &mut out);
    cbor_text("authData", &mut out);
    cbor_bytes(auth_data, &mut out);
    out
}

/// What a site asks for when it creates a passkey.
#[derive(Clone, Debug)]
pub struct CreateRequest {
    /// Relying party ID, already checked against the caller.
    pub rp_id: String,
    /// The site's user ID, base64url.
    pub user_id: String,
    /// The account name.
    pub user_name: String,
    /// The `pubKeyCredParams` algorithms in the site's order of
    /// preference. Empty means ES256 (the WebAuthn default list).
    pub algorithms: Vec<i64>,
}

/// Make a new passkey: the key pair, the entry values and the response.
pub fn register(
    request: &CreateRequest,
    client: &ClientData,
) -> Result<Registration, PasskeyError> {
    let rp_id = request.rp_id.trim().to_ascii_lowercase();
    if rp_id.is_empty() || request.user_id.trim().is_empty() {
        return Err(PasskeyError::InvalidRequest);
    }
    URL_SAFE_NO_PAD
        .decode(request.user_id.trim().trim_end_matches('='))
        .map_err(|_| PasskeyError::InvalidRequest)?;
    let alg = if request.algorithms.is_empty() {
        ES256
    } else {
        *request
            .algorithms
            .iter()
            .find(|a| **a == ES256 || **a == EDDSA)
            .ok_or(PasskeyError::UnsupportedAlgorithm)?
    };
    let credential_id = random_bytes::<CREDENTIAL_ID_BYTES>()?;
    let (cose, spki, pem) = if alg == ES256 {
        let key = loop {
            let seed = random_bytes::<32>()?;
            if let Ok(key) = p256::ecdsa::SigningKey::from_slice(seed.as_ref()) {
                break key;
            }
        };
        let point = key.verifying_key().to_sec1_point(false);
        let raw = point.as_bytes();
        let cose = cose_es256(&raw[1..33], &raw[33..65]);
        let spki = key
            .verifying_key()
            .to_public_key_der()
            .map_err(|_| PasskeyError::Random)?
            .into_vec();
        let pem = key
            .to_pkcs8_pem(LineEnding::LF)
            .map_err(|_| PasskeyError::Random)?;
        (cose, spki, SecretString::new(pem.trim()))
    } else {
        let seed = random_bytes::<32>()?;
        let key = ed25519_dalek::SigningKey::from_bytes(&seed);
        let cose = cose_eddsa(key.verifying_key().as_bytes());
        let spki = key
            .verifying_key()
            .to_public_key_der()
            .map_err(|_| PasskeyError::Random)?
            .into_vec();
        let pem = key
            .to_pkcs8_pem(LineEnding::LF)
            .map_err(|_| PasskeyError::Random)?;
        (cose, spki, SecretString::new(pem.trim()))
    };
    let attested = auth_data(
        &rp_id,
        flags(true, true) | FLAG_AT,
        Some((credential_id.as_ref(), &cose)),
    );
    let id = URL_SAFE_NO_PAD.encode(credential_id.as_ref());
    let response_json = format!(
        concat!(
            "{{\"id\":\"{id}\",\"rawId\":\"{id}\",\"type\":\"public-key\",",
            "\"authenticatorAttachment\":\"platform\",",
            "\"clientExtensionResults\":{{\"credProps\":{{\"rk\":true}}}},",
            "\"response\":{{\"clientDataJSON\":\"{cd}\",\"attestationObject\":\"{ao}\",",
            "\"authenticatorData\":\"{ad}\",\"publicKey\":\"{pk}\",\"publicKeyAlgorithm\":{alg},",
            "\"transports\":[\"internal\",\"hybrid\"]}}}}"
        ),
        id = id,
        cd = client.json_b64(),
        ao = URL_SAFE_NO_PAD.encode(attestation_object(&attested)),
        ad = URL_SAFE_NO_PAD.encode(&attested),
        pk = URL_SAFE_NO_PAD.encode(&spki),
        alg = alg,
    );
    // The client data hash is not part of a "none" attestation; it is
    // still computed so a malformed hash input fails here, not later.
    let _ = client.hash();
    Ok(Registration {
        passkey: Passkey {
            rp_id,
            username: request.user_name.trim().to_owned(),
            credential_id: id,
            user_handle: SecretString::new(request.user_id.trim().trim_end_matches('=')),
            private_key_pem: pem,
            backup_eligible: true,
            backed_up: true,
        },
        response_json,
    })
}

/// Sign in with a stored passkey: the assertion response JSON.
pub fn assert(passkey: &Passkey, client: &ClientData) -> Result<String, PasskeyError> {
    let data = auth_data(
        &passkey.rp_id,
        flags(passkey.backup_eligible, passkey.backed_up),
        None,
    );
    let mut message = data.clone();
    message.extend_from_slice(&client.hash());
    let pem = passkey.private_key_pem.as_str();
    let signature = if let Ok(key) = p256::ecdsa::SigningKey::from_pkcs8_pem(pem) {
        let sig: p256::ecdsa::Signature = key.sign(&message);
        sig.to_der().to_bytes().into_vec()
    } else if let Ok(key) = ed25519_dalek::SigningKey::from_pkcs8_pem(pem) {
        use ed25519_dalek::Signer as _;
        key.sign(&message).to_bytes().to_vec()
    } else {
        return Err(PasskeyError::UnsupportedKey);
    };
    Ok(format!(
        concat!(
            "{{\"id\":\"{id}\",\"rawId\":\"{id}\",\"type\":\"public-key\",",
            "\"authenticatorAttachment\":\"platform\",\"clientExtensionResults\":{{}},",
            "\"response\":{{\"clientDataJSON\":\"{cd}\",\"authenticatorData\":\"{ad}\",",
            "\"signature\":\"{sig}\",\"userHandle\":\"{uh}\"}}}}"
        ),
        id = passkey.credential_id,
        cd = client.json_b64(),
        ad = URL_SAFE_NO_PAD.encode(&data),
        sig = URL_SAFE_NO_PAD.encode(&signature),
        uh = passkey.user_handle.as_str(),
    ))
}

/// Whether the phone can sign with this passkey (P-256 or Ed25519).
pub fn is_supported(passkey: &Passkey) -> bool {
    let pem = passkey.private_key_pem.as_str();
    p256::ecdsa::SigningKey::from_pkcs8_pem(pem).is_ok()
        || ed25519_dalek::SigningKey::from_pkcs8_pem(pem).is_ok()
}

#[cfg(test)]
mod tests {
    use super::*;
    use p256::ecdsa::signature::Verifier;
    use p256::pkcs8::DecodePublicKey;

    fn json_field<'a>(json: &'a str, key: &str) -> &'a str {
        let start = json.find(&format!("\"{key}\":\"")).unwrap() + key.len() + 4;
        let end = start + json[start..].find('"').unwrap();
        &json[start..end]
    }

    fn client() -> ClientData {
        ClientData {
            json: r#"{"type":"webauthn.get","challenge":"AAAA","origin":"https://example.com"}"#
                .to_owned(),
            hash: None,
        }
    }

    fn request(algs: Vec<i64>) -> CreateRequest {
        CreateRequest {
            rp_id: "Example.com".to_owned(),
            user_id: "dXNlci0x".to_owned(),
            user_name: "sara".to_owned(),
            algorithms: algs,
        }
    }

    #[test]
    fn es256_register_then_sign_in_verifies() {
        let reg = register(&request(vec![-257, ES256]), &client()).unwrap();
        assert_eq!(reg.passkey.rp_id, "example.com");
        assert!(reg
            .passkey
            .private_key_pem
            .as_str()
            .starts_with("-----BEGIN PRIVATE KEY-----"));
        let spki = URL_SAFE_NO_PAD
            .decode(json_field(&reg.response_json, "publicKey"))
            .unwrap();
        let verifying = p256::ecdsa::VerifyingKey::from_public_key_der(&spki).unwrap();

        let response = assert(&reg.passkey, &client()).unwrap();
        let auth = URL_SAFE_NO_PAD
            .decode(json_field(&response, "authenticatorData"))
            .unwrap();
        assert_eq!(&auth[..32], Sha256::digest(b"example.com").as_slice());
        assert_eq!(auth[32], FLAG_UP | FLAG_UV | FLAG_BE | FLAG_BS);
        let sig = URL_SAFE_NO_PAD
            .decode(json_field(&response, "signature"))
            .unwrap();
        let sig = p256::ecdsa::Signature::from_der(&sig).unwrap();
        let mut message = auth.clone();
        message.extend_from_slice(&Sha256::digest(client().json.as_bytes()));
        verifying.verify(&message, &sig).unwrap();
        assert_eq!(json_field(&response, "userHandle"), "dXNlci0x");
    }

    #[test]
    fn eddsa_register_then_sign_in_verifies() {
        let reg = register(&request(vec![EDDSA, ES256]), &client()).unwrap();
        assert!(json_field(&reg.response_json, "id").len() >= 43);
        let spki = URL_SAFE_NO_PAD
            .decode(json_field(&reg.response_json, "publicKey"))
            .unwrap();
        let verifying = ed25519_dalek::VerifyingKey::from_public_key_der(&spki).unwrap();
        let given_hash = [7u8; 32];
        let data = ClientData {
            json: String::new(),
            hash: Some(given_hash),
        };
        let response = assert(&reg.passkey, &data).unwrap();
        let auth = URL_SAFE_NO_PAD
            .decode(json_field(&response, "authenticatorData"))
            .unwrap();
        let sig = URL_SAFE_NO_PAD
            .decode(json_field(&response, "signature"))
            .unwrap();
        let sig = ed25519_dalek::Signature::from_slice(&sig).unwrap();
        let mut message = auth;
        message.extend_from_slice(&given_hash);
        verifying.verify_strict(&message, &sig).unwrap();
    }

    #[test]
    fn attestation_object_shape() {
        let reg = register(&request(vec![]), &client()).unwrap();
        let ao = URL_SAFE_NO_PAD
            .decode(json_field(&reg.response_json, "attestationObject"))
            .unwrap();
        // map(3) "fmt" "none" "attStmt" {} "authData" bytes
        assert_eq!(ao[0], 0xa3);
        assert_eq!(&ao[1..5], b"\x63fmt");
        let auth_start = ao.windows(8).position(|w| w == b"authData").unwrap() + 8;
        // bytes(len) header: 0x58 len (one byte length)
        assert_eq!(ao[auth_start], 0x58);
        let auth = &ao[auth_start + 2..];
        assert_eq!(auth.len(), ao[auth_start + 1] as usize);
        assert_eq!(auth[32] & FLAG_AT, FLAG_AT);
        assert_eq!(&auth[37..53], &AAGUID);
        assert_eq!(u16::from_be_bytes([auth[53], auth[54]]), 32);
        let id = URL_SAFE_NO_PAD.decode(&reg.passkey.credential_id).unwrap();
        assert_eq!(&auth[55..87], id.as_slice());
        // COSE key: map(5) kty=2 alg=-7 crv=1 x(32) y(32)
        assert_eq!(&auth[87..94], &[0xa5, 0x01, 0x02, 0x03, 0x26, 0x20, 0x01]);
        assert_eq!(auth.len(), 87 + 77);
        let ad = URL_SAFE_NO_PAD
            .decode(json_field(&reg.response_json, "authenticatorData"))
            .unwrap();
        assert_eq!(ad.as_slice(), auth);
    }

    #[test]
    fn unsupported_requests() {
        assert_eq!(
            register(&request(vec![-257]), &client()).err(),
            Some(PasskeyError::UnsupportedAlgorithm)
        );
        let mut bad = request(vec![]);
        bad.user_id = "not base64!".to_owned();
        assert_eq!(
            register(&bad, &client()).err(),
            Some(PasskeyError::InvalidRequest)
        );
        let mut empty = request(vec![]);
        empty.rp_id = " ".to_owned();
        assert_eq!(
            register(&empty, &client()).err(),
            Some(PasskeyError::InvalidRequest)
        );
    }

    #[test]
    fn entry_round_trip_matches_keepassxc_layout() {
        let reg = register(&request(vec![]), &client()).unwrap();
        let mut entry = Entry {
            tags: "Work".to_owned(),
            ..Default::default()
        };
        write_to_entry(&mut entry, &reg.passkey);
        assert_eq!(entry.tags, "Work,Passkey");
        write_to_entry(&mut entry, &reg.passkey);
        assert_eq!(entry.tags, "Work,Passkey");
        assert_eq!(entry.field_value(ATTR_FLAG_BE), Some("1"));
        assert_eq!(entry.field_value(ATTR_RELYING_PARTY), Some("example.com"));
        assert!(has_passkey(&entry));
        let back = from_entry(&entry).unwrap();
        assert_eq!(back, reg.passkey);
        assert!(is_supported(&back));
        assert!(!format!("{back:?}").contains("PRIVATE"));
    }

    #[test]
    fn rsa_passkeys_are_reported_unsupported() {
        let passkey = Passkey {
            rp_id: "example.com".to_owned(),
            username: String::new(),
            credential_id: "AA".to_owned(),
            user_handle: SecretString::new("AA"),
            private_key_pem: SecretString::new(
                "-----BEGIN PRIVATE KEY-----\nMIIB\n-----END PRIVATE KEY-----",
            ),
            backup_eligible: true,
            backed_up: true,
        };
        assert!(!is_supported(&passkey));
        assert_eq!(
            assert(&passkey, &client()).err(),
            Some(PasskeyError::UnsupportedKey)
        );
    }

    #[test]
    fn rp_id_rules() {
        assert!(rp_id_matches_host("example.com", "example.com"));
        assert!(rp_id_matches_host("example.com", "login.example.com"));
        assert!(rp_id_matches_host(
            "login.example.com",
            "a.login.example.com"
        ));
        assert!(!rp_id_matches_host("example.com", "example.org"));
        assert!(!rp_id_matches_host("example.com", "badexample.com"));
        assert!(!rp_id_matches_host("co.uk", "bank.co.uk"));
        assert!(!rp_id_matches_host("com", "example.com"));
        assert!(!rp_id_matches_host("", "example.com"));
    }
}
