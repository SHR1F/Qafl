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

//! Error type for the vault core.
//!
//! Error messages never contain key material, passwords, or decrypted
//! values; they only describe structural problems (offsets are not even
//! included, only short static descriptions and public version numbers).

/// All errors returned by this crate.
#[derive(Debug, thiserror::Error, PartialEq, Eq)]
pub enum Error {
    /// The supplied composite key does not match the vault
    /// (header HMAC verification failed).
    #[error("invalid key")]
    InvalidKey,

    /// The vault bytes are malformed or failed an integrity check
    /// other than the key check. The payload is a static description.
    #[error("corrupt vault: {0}")]
    Corrupt(String),

    /// The file is not a KDBX 4.x vault (for example KDBX 3.1).
    #[error("unsupported KDBX version: 0x{version:08x}")]
    UnsupportedVersion {
        /// The raw version word from the file header.
        version: u32,
    },

    /// The outer cipher is not AES-256-CBC or ChaCha20.
    #[error("unsupported outer cipher")]
    UnsupportedCipher,

    /// The KDF parameters name an algorithm or variant we cannot run.
    #[error("unsupported KDF parameters")]
    UnsupportedKdf,

    /// A key file could not be interpreted in any supported format.
    #[error("invalid key file: {0}")]
    InvalidKeyFile(String),

    /// No entry with this UUID exists in the vault.
    #[error("entry not found: {0}")]
    EntryNotFound(uuid::Uuid),

    /// No group with this UUID exists in the vault.
    #[error("group not found: {0}")]
    GroupNotFound(uuid::Uuid),

    /// The vault's key derivation needs more memory than this device
    /// allows, so it was refused before deriving (MOBILE.md §7).
    #[error("key derivation needs {required_bytes} bytes of memory; {allowed_bytes} allowed")]
    KdfMemoryTooHigh {
        /// Memory the vault's Argon2 settings ask for.
        required_bytes: u64,
        /// Memory the caller allows.
        allowed_bytes: u64,
    },

    /// Options that cannot produce a result (for example a generator
    /// with no character classes).
    #[error("invalid options: {0}")]
    InvalidOptions(&'static str),

    /// The operating system random source failed.
    #[error("random source failure: {0}")]
    RandomSource(String),
}

/// Convenience constructor for [`Error::Corrupt`] from a static message.
pub(crate) fn corrupt(message: &str) -> Error {
    Error::Corrupt(message.to_owned())
}

/// Result type used throughout the crate.
pub type Result<T> = std::result::Result<T, Error>;
