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

//! Ed25519 signature verification for signed Qafl release manifests
//! (`SHA256SUMS.txt` + `SHA256SUMS.txt.sig`).

use ed25519_dalek::{Signature, VerifyingKey};

/// Verify a raw 64-byte Ed25519 signature over `message` against a raw 32-byte
/// Ed25519 public key using strict verification (rejecting non-canonical or
/// small-order signatures).
pub fn verify_ed25519(public_key: &[u8], message: &[u8], signature: &[u8]) -> bool {
    let Ok(key_bytes): Result<[u8; 32], _> = public_key.try_into() else {
        return false;
    };
    let Ok(verifying_key) = VerifyingKey::from_bytes(&key_bytes) else {
        return false;
    };
    let Ok(sig) = Signature::from_slice(signature) else {
        return false;
    };
    verifying_key.verify_strict(message, &sig).is_ok()
}

#[cfg(test)]
mod tests {
    use super::*;
    use base64::engine::general_purpose::STANDARD;
    use base64::Engine;
    use ed25519_dalek::pkcs8::DecodePublicKey;
    use ed25519_dalek::{Signer, SigningKey};

    #[test]
    fn valid_signature_verifies_and_tampering_fails() {
        let signing = SigningKey::from_bytes(&[0x42u8; 32]);
        let public = signing.verifying_key().to_bytes();
        let sums = b"e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855  Qafl-Android-1.7.2.apk\n";
        let sig = signing.sign(sums).to_bytes();

        assert!(verify_ed25519(&public, sums, &sig));

        // Tampered message
        let mut bad_msg = sums.to_vec();
        bad_msg[0] ^= 0x01;
        assert!(!verify_ed25519(&public, &bad_msg, &sig));

        // Tampered signature
        let mut bad_sig = sig;
        bad_sig[0] ^= 0x01;
        assert!(!verify_ed25519(&public, sums, &bad_sig));

        // Wrong key
        let other = SigningKey::from_bytes(&[0x24u8; 32])
            .verifying_key()
            .to_bytes();
        assert!(!verify_ed25519(&other, sums, &sig));

        // Wrong lengths
        assert!(!verify_ed25519(&public[..31], sums, &sig));
        assert!(!verify_ed25519(&public, sums, &sig[..63]));
    }

    #[test]
    fn release_key_pem_parses_to_expected_32_bytes() {
        let pem = std::fs::read_to_string(concat!(
            env!("CARGO_MANIFEST_DIR"),
            "/../../docs/security/qafl-release-key.pem"
        ))
        .expect("docs/security/qafl-release-key.pem must exist");
        let key = VerifyingKey::from_public_key_pem(&pem).expect("valid Ed25519 SPKI PEM");
        assert_eq!(
            STANDARD.encode(key.to_bytes()),
            "In1OnUAwtI+++WkD3pC4gS2fJcecG+aDIFHZjAy5NLs="
        );
    }
}
