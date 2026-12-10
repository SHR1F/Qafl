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

//! The protected (inner) stream: a continuous XOR keystream.
//! ChaCha20 is written; ChaCha20 and Salsa20 are read, matching
//! KeePassXC's `KeePass2RandomStream` initialization.

use chacha20::cipher::{KeyIvInit, StreamCipher};
use chacha20::ChaCha20;
use salsa20::Salsa20;

use sha2::{Digest, Sha256, Sha512};

/// KeePassXC's fixed Salsa20 IV for the protected stream.
const SALSA20_IV: [u8; 8] = [0xe8, 0x30, 0x09, 0x4b, 0x97, 0x20, 0x5d, 0x2a];

/// A continuous protected-stream cipher instance. One instance must
/// serve a whole document read or write, in document order.
pub(crate) enum InnerStream {
    ChaCha(Box<ChaCha20>),
    Salsa(Box<Salsa20>),
}

impl InnerStream {
    /// ChaCha20 protected stream: SHA-512 of the inner key supplies
    /// the first 32 bytes as key and the next 12 as nonce.
    pub(crate) fn new_chacha(inner_key: &[u8]) -> Self {
        let hash = Sha512::digest(inner_key);
        let mut key = [0u8; 32];
        let mut nonce = [0u8; 12];
        key.copy_from_slice(&hash[..32]);
        nonce.copy_from_slice(&hash[32..44]);
        InnerStream::ChaCha(Box::new(ChaCha20::new((&key).into(), (&nonce).into())))
    }

    /// Salsa20 protected stream (read only): SHA-256 of the inner
    /// key, fixed IV.
    pub(crate) fn new_salsa(inner_key: &[u8]) -> Self {
        let hash = Sha256::digest(inner_key);
        let mut key = [0u8; 32];
        key.copy_from_slice(&hash);
        InnerStream::Salsa(Box::new(Salsa20::new((&key).into(), (&SALSA20_IV).into())))
    }

    /// XOR `data` with the next keystream bytes (encrypt and decrypt
    /// are the same operation). Empty inputs do not advance the stream.
    pub(crate) fn process(&mut self, data: &mut [u8]) {
        if data.is_empty() {
            return;
        }
        let result = match self {
            InnerStream::ChaCha(cipher) => cipher.try_apply_keystream(data),
            InnerStream::Salsa(cipher) => cipher.try_apply_keystream(data),
        };
        if result.is_err() {
            // The keystream position cannot overflow within one
            // document; if it somehow did, emitting the input
            // unchanged would leak plaintext, so scrub it instead.
            data.fill(0);
        }
    }
}
