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

//! Key derivation: Argon2d, Argon2id, and AES-KDF, with parameters
//! read from (and written back unchanged to) the VariantDictionary
//! in the KDBX header.

use aes::cipher::{Array, BlockCipherEncrypt, KeyInit};
use aes::Aes256;
use argon2::{Algorithm, Argon2, Params, Version};
use sha2::{Digest, Sha256};
use zeroize::Zeroizing;

use crate::error::{corrupt, Error, Result};
use crate::variant::{variant_get, VariantMap, VariantValue};

/// Argon2 parameters. `memory_kib` is in kibibytes (the header
/// stores bytes; KeePassXC divides by 1024 on read).
#[derive(Clone, PartialEq, Eq)]
pub struct Argon2Settings {
    /// Salt; generated randomly when `None` at vault creation.
    pub salt: Option<Vec<u8>>,
    /// Argon2 version word: 0x10 or 0x13.
    pub version: u32,
    /// Iterations (`t_cost`).
    pub iterations: u64,
    /// Memory in kibibytes (`m_cost`).
    pub memory_kib: u64,
    /// Parallelism (`p_cost` lanes).
    pub parallelism: u32,
}

impl std::fmt::Debug for Argon2Settings {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        let salt_desc = match &self.salt {
            Some(salt) => format!("<{} bytes>", salt.len()),
            None => "<unset>".to_owned(),
        };
        f.debug_struct("Argon2Settings")
            .field("salt", &salt_desc)
            .field("version", &self.version)
            .field("iterations", &self.iterations)
            .field("memory_kib", &self.memory_kib)
            .field("parallelism", &self.parallelism)
            .finish()
    }
}

/// AES-KDF parameters.
#[derive(Clone, PartialEq, Eq)]
pub struct AesKdfSettings {
    /// 32-byte seed (the AES-256 key); generated when `None`.
    pub seed: Option<[u8; 32]>,
    /// Number of AES rounds.
    pub rounds: u64,
}

impl std::fmt::Debug for AesKdfSettings {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        f.debug_struct("AesKdfSettings")
            .field("seed", &self.seed.as_ref().map(|_| "<32 bytes>"))
            .field("rounds", &self.rounds)
            .finish()
    }
}

/// KDF selection with its parameters.
#[derive(Clone, PartialEq, Eq)]
pub enum KdfSettings {
    /// Argon2d.
    Argon2d(Argon2Settings),
    /// Argon2id.
    Argon2id(Argon2Settings),
    /// AES-KDF (the KDBX 4 variant).
    AesKdf(AesKdfSettings),
}

impl std::fmt::Debug for KdfSettings {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        match self {
            KdfSettings::Argon2d(s) => f.debug_tuple("Argon2d").field(s).finish(),
            KdfSettings::Argon2id(s) => f.debug_tuple("Argon2id").field(s).finish(),
            KdfSettings::AesKdf(s) => f.debug_tuple("AesKdf").field(s).finish(),
        }
    }
}

// Sanity caps so a crafted header cannot make us allocate or run
// unbounded work. The header SHA-256 is verified before the KDF
// runs (see format.rs), so these only bind on deliberately
// crafted-but-integral files.
const MAX_ARGON_MEMORY_KIB: u64 = 1_048_576; // 1 GiB
const MAX_ARGON_ITERATIONS: u64 = 100_000;
const MAX_ARGON_PARALLELISM: u32 = 1024;
const MAX_AES_ROUNDS: u64 = 1_000_000_000;

pub(crate) const KDF_ARGON2D: [u8; 16] = [
    0xef, 0x63, 0x6d, 0xdf, 0x8c, 0x29, 0x44, 0x4b, 0x91, 0xf7, 0xa9, 0xa4, 0x03, 0xe3, 0x0a, 0x0c,
];
pub(crate) const KDF_ARGON2ID: [u8; 16] = [
    0x9e, 0x29, 0x8b, 0x19, 0x56, 0xdb, 0x47, 0x73, 0xb2, 0x3d, 0xfc, 0x3e, 0xc6, 0xf0, 0xa1, 0xe6,
];
pub(crate) const KDF_AES_KDBX4: [u8; 16] = [
    0x7c, 0x02, 0xbb, 0x82, 0x79, 0xa7, 0x4a, 0xc0, 0x92, 0x7d, 0x11, 0x4a, 0x00, 0x64, 0x82, 0x38,
];
/// KeePassXC's AES-KDF writer always uses the legacy KDBX3 UUID in
/// the KDBX4 header; readers upgrade it to the KDBX4 variant.
pub(crate) const KDF_AES_KDBX3: [u8; 16] = [
    0xc9, 0xd9, 0xf3, 0x9a, 0x62, 0x8a, 0x44, 0x60, 0xbf, 0x74, 0x0d, 0x08, 0xc1, 0x8a, 0x4f, 0xea,
];

impl KdfSettings {
    /// Memory the key derivation needs, in bytes (0 for AES-KDF).
    pub fn memory_bytes(&self) -> u64 {
        match self {
            KdfSettings::Argon2d(s) | KdfSettings::Argon2id(s) => s.memory_kib.saturating_mul(1024),
            KdfSettings::AesKdf(_) => 0,
        }
    }

    /// Generate a random salt/seed when the settings do not carry one.
    pub(crate) fn fill_random(&mut self) -> Result<()> {
        match self {
            KdfSettings::Argon2d(s) | KdfSettings::Argon2id(s) => {
                if s.salt.is_none() {
                    let mut salt = vec![0u8; 32];
                    crate::format::fill_random(&mut salt)?;
                    s.salt = Some(salt);
                }
            }
            KdfSettings::AesKdf(s) => {
                if s.seed.is_none() {
                    let mut seed = [0u8; 32];
                    crate::format::fill_random(&mut seed)?;
                    s.seed = Some(seed);
                }
            }
        }
        Ok(())
    }

    /// Serialize to a VariantDictionary (for newly created vaults;
    /// opened vaults re-use their original map verbatim).
    pub(crate) fn to_variant_map(&self) -> Result<VariantMap> {
        match self {
            KdfSettings::Argon2d(s) | KdfSettings::Argon2id(s) => {
                let salt = s
                    .salt
                    .clone()
                    .ok_or_else(|| corrupt("missing Argon2 salt"))?;
                let uuid = if matches!(self, KdfSettings::Argon2d(_)) {
                    KDF_ARGON2D
                } else {
                    KDF_ARGON2ID
                };
                let memory_bytes = s
                    .memory_kib
                    .checked_mul(1024)
                    .ok_or_else(|| corrupt("Argon2 memory overflow"))?;
                Ok(vec![
                    ("$UUID".to_owned(), VariantValue::ByteArray(uuid.to_vec())),
                    ("V".to_owned(), VariantValue::UInt32(s.version)),
                    ("P".to_owned(), VariantValue::UInt32(s.parallelism)),
                    ("M".to_owned(), VariantValue::UInt64(memory_bytes)),
                    ("I".to_owned(), VariantValue::UInt64(s.iterations)),
                    ("S".to_owned(), VariantValue::ByteArray(salt)),
                ])
            }
            KdfSettings::AesKdf(s) => {
                let seed = s.seed.ok_or_else(|| corrupt("missing AES-KDF seed"))?;
                Ok(vec![
                    // Match KeePassXC's writer, which emits the legacy
                    // KDBX3 UUID even in KDBX4 files.
                    (
                        "$UUID".to_owned(),
                        VariantValue::ByteArray(KDF_AES_KDBX3.to_vec()),
                    ),
                    ("R".to_owned(), VariantValue::UInt64(s.rounds)),
                    ("S".to_owned(), VariantValue::ByteArray(seed.to_vec())),
                ])
            }
        }
    }

    /// Parse KDF settings from a header VariantDictionary.
    pub(crate) fn from_variant_map(map: &VariantMap) -> Result<Self> {
        let uuid_bytes = variant_get(map, "$UUID")
            .and_then(VariantValue::as_byte_array)
            .ok_or(Error::UnsupportedKdf)?;
        if uuid_bytes.len() != 16 {
            return Err(Error::UnsupportedKdf);
        }
        let mut uuid = [0u8; 16];
        uuid.copy_from_slice(uuid_bytes);
        if uuid == KDF_ARGON2D || uuid == KDF_ARGON2ID {
            let salt = variant_get(map, "S")
                .and_then(VariantValue::as_byte_array)
                .ok_or_else(|| corrupt("missing Argon2 salt"))?
                .to_vec();
            let version = req_u64(map, "V")?;
            if version != 0x10 && version != 0x13 {
                return Err(Error::UnsupportedKdf);
            }
            let parallelism = req_u64(map, "P")?;
            let parallelism = u32::try_from(parallelism)
                .map_err(|_| corrupt("Argon2 parallelism out of range"))?;
            if parallelism == 0 || parallelism > MAX_ARGON_PARALLELISM {
                return Err(corrupt("Argon2 parallelism out of supported range"));
            }
            let memory_bytes = req_u64(map, "M")?;
            let memory_kib = memory_bytes / 1024;
            if !(8..=MAX_ARGON_MEMORY_KIB).contains(&memory_kib) {
                return Err(corrupt("Argon2 memory out of supported range"));
            }
            let iterations = req_u64(map, "I")?;
            if iterations == 0 || iterations > MAX_ARGON_ITERATIONS {
                return Err(corrupt("Argon2 iterations out of supported range"));
            }
            // Note: KeePassXC ignores the optional secret ("K") and
            // associated-data ("A") parameters; we do the same. (The
            // raw VariantDictionary is still preserved verbatim.)
            let settings = Argon2Settings {
                salt: Some(salt),
                version: version as u32,
                iterations,
                memory_kib,
                parallelism,
            };
            if uuid == KDF_ARGON2D {
                Ok(KdfSettings::Argon2d(settings))
            } else {
                Ok(KdfSettings::Argon2id(settings))
            }
        } else if uuid == KDF_AES_KDBX4 || uuid == KDF_AES_KDBX3 {
            let rounds = req_u64(map, "R")?;
            if rounds > MAX_AES_ROUNDS {
                return Err(corrupt("AES-KDF rounds out of supported range"));
            }
            let seed_bytes = variant_get(map, "S")
                .and_then(VariantValue::as_byte_array)
                .ok_or_else(|| corrupt("missing AES-KDF seed"))?;
            if seed_bytes.len() != 32 {
                return Err(corrupt("AES-KDF seed must be 32 bytes"));
            }
            let mut seed = [0u8; 32];
            seed.copy_from_slice(seed_bytes);
            Ok(KdfSettings::AesKdf(AesKdfSettings {
                seed: Some(seed),
                rounds,
            }))
        } else {
            Err(Error::UnsupportedKdf)
        }
    }

    /// Transform a 32-byte composite raw key into the 32-byte
    /// transformed key, as KeePassXC's KDFs do.
    pub(crate) fn transform(&self, raw_key: &[u8; 32]) -> Result<Zeroizing<[u8; 32]>> {
        match self {
            KdfSettings::Argon2d(s) | KdfSettings::Argon2id(s) => {
                let algorithm = if matches!(self, KdfSettings::Argon2d(_)) {
                    Algorithm::Argon2d
                } else {
                    Algorithm::Argon2id
                };
                let version = Version::try_from(s.version).map_err(|_| Error::UnsupportedKdf)?;
                let params = Params::new(
                    u32::try_from(s.memory_kib)
                        .map_err(|_| corrupt("Argon2 memory out of range"))?,
                    u32::try_from(s.iterations)
                        .map_err(|_| corrupt("Argon2 iterations out of range"))?,
                    s.parallelism,
                    Some(32),
                )
                .map_err(|_| corrupt("invalid Argon2 parameters"))?;
                let salt = s
                    .salt
                    .as_ref()
                    .ok_or_else(|| corrupt("missing Argon2 salt"))?;
                let mut out = Zeroizing::new([0u8; 32]);
                Argon2::new(algorithm, version, params)
                    .hash_password_into(raw_key.as_slice(), salt, out.as_mut_slice())
                    .map_err(|_| corrupt("Argon2 key derivation failed"))?;
                Ok(out)
            }
            KdfSettings::AesKdf(s) => {
                let seed = s.seed.ok_or_else(|| corrupt("missing AES-KDF seed"))?;
                let cipher = Aes256::new(&Array::from(seed));
                let mut blocks = [Array::from([0u8; 16]), Array::from([0u8; 16])];
                blocks[0].copy_from_slice(&raw_key[0..16]);
                blocks[1].copy_from_slice(&raw_key[16..32]);
                for _ in 0..s.rounds {
                    cipher.encrypt_blocks(&mut blocks);
                }
                let mut transformed = Zeroizing::new([0u8; 32]);
                transformed[0..16].copy_from_slice(&blocks[0]);
                transformed[16..32].copy_from_slice(&blocks[1]);
                let hashed = Sha256::digest(transformed.as_slice());
                let mut out = Zeroizing::new([0u8; 32]);
                out.copy_from_slice(&hashed);
                Ok(out)
            }
        }
    }
}

fn req_u64(map: &VariantMap, name: &str) -> Result<u64> {
    variant_get(map, name)
        .and_then(VariantValue::as_u64)
        .ok_or_else(|| corrupt("missing or non-numeric KDF parameter"))
}

#[cfg(test)]
mod tests {
    use super::*;

    /// Argon2 results for 1, 2, 4 and 8 lanes, from the reference C
    /// implementation (argon2-cffi 23, `hash_secret_raw`): key bytes 0..32,
    /// salt bytes 0x40..0x60, 2 passes, 4 MiB, version 0x13. Lanes now run in
    /// parallel; the bytes must not change.
    #[test]
    fn argon2_lanes_match_the_reference() {
        let key: [u8; 32] = core::array::from_fn(|i| i as u8);
        let salt: [u8; 32] = core::array::from_fn(|i| 0x40 + i as u8);
        let cases: [(bool, u32, &str); 8] = [
            (
                false,
                1,
                "2c51d2c5c7249479a1ed0f9fba93b604719d35d8ecebe26e6648045e61db947a",
            ),
            (
                false,
                2,
                "53f4f234196fabb9edb7720a999151604d181ac872765d8406c4b316e54a177a",
            ),
            (
                false,
                4,
                "2101588bf207f3d79f045d204b681bf90cb97068903f2601053e0535ca5ea7ca",
            ),
            (
                false,
                8,
                "a8fadc2fee7cfc7f46e4ade5a2ebf3e7f64c6eb7c2be96985198e32fcbef0a67",
            ),
            (
                true,
                1,
                "2b537a07fddb02d2f6eb807594f1fab5029972fe5b6bac15622b26c7cadc11e8",
            ),
            (
                true,
                2,
                "8043c25a4aa2c045ceafd85d2cc45d8da9d1b19190dfe7b997ae8eadcbb44fce",
            ),
            (
                true,
                4,
                "59ab566682a771a3e56a75e447cfc8ef853cd236b665a954fe5a3ec3e2b36f80",
            ),
            (
                true,
                8,
                "2f85d65d7f975f8cbd769542ed07837763f251c5aa3161b7ae1d5014589c87a0",
            ),
        ];
        for (id, lanes, expected) in cases {
            let settings = Argon2Settings {
                salt: Some(salt.to_vec()),
                version: 0x13,
                iterations: 2,
                memory_kib: 4096,
                parallelism: lanes,
            };
            let kdf = if id {
                KdfSettings::Argon2id(settings)
            } else {
                KdfSettings::Argon2d(settings)
            };
            let out = kdf.transform(&key).expect("derive");
            assert_eq!(
                hex::encode(out.as_slice()),
                expected,
                "Argon2{} with {lanes} lanes",
                if id { "id" } else { "d" }
            );
        }
    }
}
