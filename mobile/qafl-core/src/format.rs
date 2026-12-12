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

//! The KDBX 4 container pipeline: header, header SHA-256 / HMAC,
//! HMAC block stream, outer cipher, optional gzip, inner header,
//! and the XML document.

use std::io::{Read, Write as _};
use std::time::{Duration, Instant};

use aes::cipher::{block_padding::Pkcs7, BlockModeDecrypt, BlockModeEncrypt, KeyIvInit};
use aes::Aes256;
use chacha20::cipher::StreamCipher;
use chacha20::ChaCha20;
use flate2::read::MultiGzDecoder;
use flate2::write::GzEncoder;
use flate2::Compression as GzipCompression;
use hmac::{Hmac, KeyInit, Mac};
use sha2::{Digest, Sha256, Sha512};
use zeroize::Zeroizing;

use crate::error::{corrupt, Error, Result};
use crate::inner::InnerStream;
use crate::kdf::KdfSettings;
use crate::key::CompositeKey;
use crate::model::{Cipher, Compression, Entry, Group, Vault};
use crate::variant::{parse_variant_map, serialize_variant_map, VariantMap};
use crate::xml_read;
use crate::xml_write;

const SIGNATURE_1: u32 = 0x9AA2_D903;
const SIGNATURE_2: u32 = 0xB54B_FB67;

const CIPHER_AES256: [u8; 16] = [
    0x31, 0xc1, 0xf2, 0xe6, 0xbf, 0x71, 0x43, 0x50, 0xbe, 0x58, 0x05, 0x21, 0x6a, 0xfc, 0x5a, 0xff,
];
const CIPHER_CHACHA20: [u8; 16] = [
    0xd6, 0x03, 0x8a, 0x2b, 0x8b, 0x6f, 0x4c, 0xb5, 0xa5, 0x24, 0x33, 0x9a, 0x31, 0xdb, 0xb5, 0x9a,
];

/// HMAC block data size used on write (1 MiB, as KeePassXC).
const HMAC_BLOCK_SIZE: usize = 1024 * 1024;
/// Cap on any single header field.
const MAX_HEADER_FIELD_LEN: u32 = 64 * 1024 * 1024;
/// Cap on decompressed plaintext (gzip bomb guard).
const MAX_DECOMPRESSED_LEN: u64 = 256 * 1024 * 1024;

/// Fill a buffer from the operating system random source.
pub(crate) fn fill_random(buffer: &mut [u8]) -> Result<()> {
    getrandom::fill(buffer).map_err(|e| Error::RandomSource(e.to_string()))
}

/// Decompress gzip data with a hard size cap.
pub(crate) fn decompress_gzip(data: &[u8]) -> Result<Vec<u8>> {
    let decoder = MultiGzDecoder::new(data);
    let mut limited = decoder.take(MAX_DECOMPRESSED_LEN + 1);
    let mut out = Vec::new();
    limited
        .read_to_end(&mut out)
        .map_err(|_| corrupt("gzip decompression failed"))?;
    if out.len() as u64 > MAX_DECOMPRESSED_LEN {
        return Err(corrupt("decompressed data too large"));
    }
    Ok(out)
}

fn compress_gzip(data: &[u8]) -> Result<Vec<u8>> {
    let mut encoder = GzEncoder::new(Vec::new(), GzipCompression::default());
    encoder
        .write_all(data)
        .and_then(|()| encoder.finish())
        .map_err(|_| corrupt("gzip compression failed"))
}

fn sha256_of(parts: &[&[u8]]) -> [u8; 32] {
    let mut hasher = Sha256::new();
    for part in parts {
        hasher.update(part);
    }
    let digest = hasher.finalize();
    let mut out = [0u8; 32];
    out.copy_from_slice(&digest);
    out
}

fn sha512_of(parts: &[&[u8]]) -> [u8; 64] {
    let mut hasher = Sha512::new();
    for part in parts {
        hasher.update(part);
    }
    let digest = hasher.finalize();
    let mut out = [0u8; 64];
    out.copy_from_slice(&digest);
    out
}

type HmacSha256 = Hmac<Sha256>;

fn hmac_sha256(key: &[u8], parts: &[&[u8]]) -> Result<[u8; 32]> {
    let mut mac = HmacSha256::new_from_slice(key).map_err(|_| corrupt("HMAC key rejected"))?;
    for part in parts {
        mac.update(part);
    }
    let digest = mac.finalize().into_bytes();
    let mut out = [0u8; 32];
    out.copy_from_slice(&digest);
    Ok(out)
}

/// Per-block HMAC key: SHA-512(block index LE || base key).
fn block_hmac_key(index: u64, base_key: &[u8; 64]) -> [u8; 64] {
    sha512_of(&[&index.to_le_bytes(), base_key])
}

/// Base HMAC key: SHA-512(master seed || transformed key || 0x01).
fn hmac_base_key(master_seed: &[u8], transformed: &[u8; 32]) -> [u8; 64] {
    sha512_of(&[master_seed, transformed.as_slice(), &[1u8]])
}

fn constant_time_eq(a: &[u8], b: &[u8]) -> bool {
    if a.len() != b.len() {
        return false;
    }
    let mut diff: u8 = 0;
    for (x, y) in a.iter().zip(b.iter()) {
        diff |= x ^ y;
    }
    diff == 0
}

fn take<'a>(data: &'a [u8], pos: &mut usize, len: usize) -> Result<&'a [u8]> {
    let end = pos
        .checked_add(len)
        .ok_or_else(|| corrupt("length overflow"))?;
    let slice = data
        .get(*pos..end)
        .ok_or_else(|| corrupt("unexpected end of data"))?;
    *pos = end;
    Ok(slice)
}

fn take_u32_le(data: &[u8], pos: &mut usize) -> Result<u32> {
    let bytes = take(data, pos, 4)?;
    let mut b = [0u8; 4];
    b.copy_from_slice(bytes);
    Ok(u32::from_le_bytes(b))
}

/// Verify and unwrap the HMAC block stream.
fn hmac_unwrap(data: &[u8], base_key: &[u8; 64]) -> Result<Vec<u8>> {
    let mut pos = 0usize;
    let mut index: u64 = 0;
    let mut out = Vec::new();
    loop {
        let mac_bytes = take(data, &mut pos, 32)?;
        let len_bytes = take(data, &mut pos, 4)?;
        let mut lb = [0u8; 4];
        lb.copy_from_slice(len_bytes);
        let block_len = i32::from_le_bytes(lb);
        if block_len < 0 {
            return Err(corrupt("negative HMAC block size"));
        }
        let block = take(data, &mut pos, block_len as usize)?;
        let expected = hmac_sha256(
            &block_hmac_key(index, base_key),
            &[&index.to_le_bytes(), len_bytes, block],
        )?;
        if !constant_time_eq(mac_bytes, &expected) {
            return Err(corrupt("HMAC block mismatch"));
        }
        if block_len == 0 {
            return Ok(out);
        }
        out.extend_from_slice(block);
        index += 1;
    }
}

/// Wrap ciphertext in the HMAC block stream (1 MiB blocks plus a
/// terminating empty block).
fn hmac_wrap(data: &[u8], base_key: &[u8; 64]) -> Result<Vec<u8>> {
    let mut out = Vec::with_capacity(data.len() + 64);
    let mut index: u64 = 0;
    let write_block = |out: &mut Vec<u8>, index: u64, block: &[u8]| -> Result<()> {
        let len_bytes = (block.len() as i32).to_le_bytes();
        let mac = hmac_sha256(
            &block_hmac_key(index, base_key),
            &[&index.to_le_bytes(), &len_bytes, block],
        )?;
        out.extend_from_slice(&mac);
        out.extend_from_slice(&len_bytes);
        out.extend_from_slice(block);
        Ok(())
    };
    for chunk in data.chunks(HMAC_BLOCK_SIZE) {
        write_block(&mut out, index, chunk)?;
        index += 1;
    }
    // Terminating empty block.
    write_block(&mut out, index, &[])?;
    Ok(out)
}

struct Header {
    version: u32,
    cipher: Cipher,
    compression: Compression,
    master_seed: Vec<u8>,
    iv: Vec<u8>,
    kdf: KdfSettings,
    kdf_params: VariantMap,
    public_custom_data: VariantMap,
    unknown_fields: Vec<(u8, Vec<u8>)>,
    header_end: usize,
}

fn parse_header(bytes: &[u8]) -> Result<Header> {
    let mut pos = 0usize;
    let sig1_bytes = take(bytes, &mut pos, 4)?;
    let sig2_bytes = take(bytes, &mut pos, 4)?;
    let version_bytes = take(bytes, &mut pos, 4)?;
    let to_u32 = |b: &[u8]| {
        let mut arr = [0u8; 4];
        arr.copy_from_slice(b);
        u32::from_le_bytes(arr)
    };
    if to_u32(sig1_bytes) != SIGNATURE_1 || to_u32(sig2_bytes) != SIGNATURE_2 {
        return Err(corrupt("bad KDBX signature"));
    }
    let version = to_u32(version_bytes);
    if version >> 16 != 4 {
        return Err(Error::UnsupportedVersion { version });
    }

    let mut cipher: Option<Cipher> = None;
    let mut compression: Option<Compression> = None;
    let mut master_seed: Option<Vec<u8>> = None;
    let mut iv: Option<Vec<u8>> = None;
    let mut kdf_bytes: Option<Vec<u8>> = None;
    let mut public_bytes: Option<Vec<u8>> = None;
    let mut unknown_fields: Vec<(u8, Vec<u8>)> = Vec::new();

    loop {
        let field_id = *take(bytes, &mut pos, 1)?
            .first()
            .ok_or_else(|| corrupt("truncated header"))?;
        let field_len = take_u32_le(bytes, &mut pos)?;
        if field_len > MAX_HEADER_FIELD_LEN {
            return Err(corrupt("header field too large"));
        }
        let field_data = take(bytes, &mut pos, field_len as usize)?;
        match field_id {
            0 => break,
            2 => {
                if field_data.len() != 16 {
                    return Err(corrupt("invalid cipher UUID length"));
                }
                let mut uuid = [0u8; 16];
                uuid.copy_from_slice(field_data);
                cipher = Some(if uuid == CIPHER_AES256 {
                    Cipher::Aes256Cbc
                } else if uuid == CIPHER_CHACHA20 {
                    Cipher::ChaCha20
                } else {
                    return Err(Error::UnsupportedCipher);
                });
            }
            3 => {
                if field_data.len() != 4 {
                    return Err(corrupt("invalid compression flags length"));
                }
                let mut b = [0u8; 4];
                b.copy_from_slice(field_data);
                compression = Some(match u32::from_le_bytes(b) {
                    0 => Compression::None,
                    1 => Compression::GZip,
                    _ => return Err(corrupt("unsupported compression algorithm")),
                });
            }
            4 => {
                if field_data.len() != 32 {
                    return Err(corrupt("invalid master seed size"));
                }
                master_seed = Some(field_data.to_vec());
            }
            7 => iv = Some(field_data.to_vec()),
            11 => kdf_bytes = Some(field_data.to_vec()),
            12 => public_bytes = Some(field_data.to_vec()),
            // Legacy KDBX3-only fields must not appear in KDBX4.
            5 | 6 | 8 | 9 | 10 => {
                return Err(corrupt("legacy header field in KDBX4 file"));
            }
            other => unknown_fields.push((other, field_data.to_vec())),
        }
    }
    let header_end = pos;

    // Verify the header SHA-256 before any key derivation, so
    // mutations in header bytes (including KDF parameters) are
    // rejected without running the KDF.
    let checksums = bytes
        .get(header_end..header_end + 64)
        .ok_or_else(|| corrupt("truncated header checksums"))?;
    let expected_sha = sha256_of(&[&bytes[..header_end]]);
    if checksums[..32] != expected_sha {
        return Err(corrupt("header SHA-256 mismatch"));
    }

    let cipher = cipher.ok_or_else(|| corrupt("missing cipher"))?;
    let master_seed = master_seed.ok_or_else(|| corrupt("missing master seed"))?;
    let iv = iv.ok_or_else(|| corrupt("missing encryption IV"))?;
    if iv.len() != cipher.iv_len() {
        return Err(corrupt("invalid encryption IV size"));
    }
    let kdf_raw = kdf_bytes.ok_or_else(|| corrupt("missing KDF parameters"))?;
    let kdf_params = parse_variant_map(&kdf_raw)?;
    let kdf = KdfSettings::from_variant_map(&kdf_params)?;
    let public_custom_data = match &public_bytes {
        Some(raw) => parse_variant_map(raw)?,
        None => Vec::new(),
    };
    Ok(Header {
        version,
        cipher,
        // KeePassXC's Database defaults to gzip when the field is
        // absent; all real writers emit the field.
        compression: compression.unwrap_or(Compression::GZip),
        master_seed,
        iv,
        kdf,
        kdf_params,
        public_custom_data,
        unknown_fields,
        header_end,
    })
}

fn outer_encrypt(
    cipher: Cipher,
    final_key: &[u8; 32],
    iv: &[u8],
    plaintext: &[u8],
) -> Result<Vec<u8>> {
    match cipher {
        Cipher::Aes256Cbc => {
            let mut iv16 = [0u8; 16];
            iv16.copy_from_slice(iv);
            Ok(
                cbc::Encryptor::<Aes256>::new(final_key.into(), (&iv16).into())
                    .encrypt_padded_vec::<Pkcs7>(plaintext),
            )
        }
        Cipher::ChaCha20 => {
            let mut nonce = [0u8; 12];
            nonce.copy_from_slice(iv);
            let mut out = plaintext.to_vec();
            ChaCha20::new(final_key.into(), (&nonce).into())
                .try_apply_keystream(&mut out)
                .map_err(|_| corrupt("outer encryption failed"))?;
            Ok(out)
        }
    }
}

fn outer_decrypt(
    cipher: Cipher,
    final_key: &[u8; 32],
    iv: &[u8],
    ciphertext: &[u8],
) -> Result<Vec<u8>> {
    match cipher {
        Cipher::Aes256Cbc => {
            let mut iv16 = [0u8; 16];
            iv16.copy_from_slice(iv);
            cbc::Decryptor::<Aes256>::new(final_key.into(), (&iv16).into())
                .decrypt_padded_vec::<Pkcs7>(ciphertext)
                .map_err(|_| corrupt("outer decryption failed"))
        }
        Cipher::ChaCha20 => {
            let mut nonce = [0u8; 12];
            nonce.copy_from_slice(iv);
            let mut out = ciphertext.to_vec();
            ChaCha20::new(final_key.into(), (&nonce).into())
                .try_apply_keystream(&mut out)
                .map_err(|_| corrupt("outer decryption failed"))?;
            Ok(out)
        }
    }
}

struct InnerHeader {
    stream: InnerStream,
    binary_pool: Vec<Vec<u8>>,
    xml_start: usize,
}

fn parse_inner_header(plain: &[u8]) -> Result<InnerHeader> {
    let mut pos = 0usize;
    let mut algo: Option<u32> = None;
    let mut stream_key: Option<Vec<u8>> = None;
    let mut binary_pool: Vec<Vec<u8>> = Vec::new();
    loop {
        let field_id = *take(plain, &mut pos, 1)?
            .first()
            .ok_or_else(|| corrupt("truncated inner header"))?;
        let field_len = take_u32_le(plain, &mut pos)? as usize;
        let field_data = take(plain, &mut pos, field_len)?;
        match field_id {
            0 => break,
            1 => {
                if field_data.len() != 4 {
                    return Err(corrupt("invalid inner stream ID size"));
                }
                let mut b = [0u8; 4];
                b.copy_from_slice(field_data);
                algo = Some(u32::from_le_bytes(b));
            }
            2 => stream_key = Some(field_data.to_vec()),
            3 => {
                if field_data.is_empty() {
                    return Err(corrupt("invalid inner header binary size"));
                }
                binary_pool.push(field_data[1..].to_vec());
            }
            _ => {
                // Unknown inner header fields are ignored, as
                // KeePassXC's reader does.
            }
        }
    }
    let algo = algo.ok_or_else(|| corrupt("missing inner stream ID"))?;
    let key = stream_key.ok_or_else(|| corrupt("missing inner stream key"))?;
    let stream = match algo {
        2 => InnerStream::new_salsa(&key),
        3 => InnerStream::new_chacha(&key),
        _ => return Err(corrupt("unsupported inner stream cipher")),
    };
    Ok(InnerHeader {
        stream,
        binary_pool,
        xml_start: pos,
    })
}

fn write_header_field(out: &mut Vec<u8>, id: u8, data: &[u8]) -> Result<()> {
    let len = u32::try_from(data.len()).map_err(|_| corrupt("header field too large"))?;
    out.push(id);
    out.extend_from_slice(&len.to_le_bytes());
    out.extend_from_slice(data);
    Ok(())
}

fn write_inner_field(out: &mut Vec<u8>, id: u8, data: &[u8]) -> Result<()> {
    write_header_field(out, id, data)
}

/// Minimum KDBX version the vault's features require, raised to at
/// least the version it was opened with (never downgraded).
fn required_version(vault: &Vault) -> u32 {
    let mut required: u32 = 0x0004_0000;
    let mut needs_41 = false;
    fn walk_entry(entry: &Entry, needs_41: &mut bool) {
        if entry.exclude_from_reports || entry.previous_parent_group.is_some() {
            *needs_41 = true;
        }
        for item in &entry.history {
            walk_entry(item, needs_41);
        }
    }
    fn walk_group(group: &Group, needs_41: &mut bool) {
        if !group.tags.is_empty() || group.previous_parent_group.is_some() {
            *needs_41 = true;
        }
        for entry in &group.entries {
            walk_entry(entry, needs_41);
        }
        for child in &group.children {
            walk_group(child, needs_41);
        }
    }
    walk_group(&vault.root_group, &mut needs_41);
    for icon in &vault.metadata.custom_icons {
        if !icon.name.is_empty() || icon.last_modified.is_some() {
            needs_41 = true;
        }
    }
    if needs_41 {
        required = required.max(0x0004_0001);
    }
    if vault.format_version >> 16 == 4 {
        required = required.max(vault.format_version);
    }
    required
}

/// How long each phase of opening a vault took. Times only: nothing here
/// says anything about the vault's contents.
#[derive(Clone, Copy, Debug, Default, PartialEq, Eq)]
pub struct OpenTimings {
    /// Reading the outer header.
    pub header: Duration,
    /// Key derivation (Argon2 or AES-KDF).
    pub kdf: Duration,
    /// Header HMAC, block HMACs, outer cipher and gzip.
    pub decrypt: Duration,
    /// Inner header and XML into the model.
    pub parse: Duration,
}

impl Vault {
    /// Open a KDBX 4.0/4.1 vault from `bytes`.
    ///
    /// The header SHA-256 is verified first, then the header HMAC
    /// (a mismatch means the composite key is wrong:
    /// [`Error::InvalidKey`]). KDBX 3.x and older return
    /// [`Error::UnsupportedVersion`].
    pub fn open(bytes: &[u8], key: &CompositeKey) -> Result<Self> {
        Self::open_with_memory_limit(bytes, key, u64::MAX)
    }

    /// The key derivation settings from the header, read without a key
    /// and without deriving anything, so the app can explain a heavy
    /// KDF before it tries (MOBILE.md §7).
    pub fn peek_kdf(bytes: &[u8]) -> Result<KdfSettings> {
        Ok(parse_header(bytes)?.kdf)
    }

    /// [`Vault::open`], but refuse with [`Error::KdfMemoryTooHigh`]
    /// before deriving when the vault's Argon2 memory cost is above
    /// `max_kdf_memory_bytes`.
    pub fn open_with_memory_limit(
        bytes: &[u8],
        key: &CompositeKey,
        max_kdf_memory_bytes: u64,
    ) -> Result<Self> {
        Self::open_timed(bytes, key, max_kdf_memory_bytes).map(|(vault, _)| vault)
    }

    /// [`Vault::open_with_memory_limit`], also returning how long each phase
    /// took (times only; nothing about the vault's contents).
    pub fn open_timed(
        bytes: &[u8],
        key: &CompositeKey,
        max_kdf_memory_bytes: u64,
    ) -> Result<(Self, OpenTimings)> {
        let started = Instant::now();
        let header = parse_header(bytes)?;
        let required = header.kdf.memory_bytes();
        if required > max_kdf_memory_bytes {
            return Err(Error::KdfMemoryTooHigh {
                required_bytes: required,
                allowed_bytes: max_kdf_memory_bytes,
            });
        }
        let kdf_started = Instant::now();
        let transformed = header.kdf.transform(&key.raw_key())?;
        let kdf_done = Instant::now();
        let base_key = hmac_base_key(&header.master_seed, &transformed);
        let checksums = bytes
            .get(header.header_end..header.header_end + 64)
            .ok_or_else(|| corrupt("truncated header checksums"))?;
        let stored_hmac = &checksums[32..64];
        let header_hmac_key = block_hmac_key(u64::MAX, &base_key);
        let expected_hmac = hmac_sha256(&header_hmac_key, &[&bytes[..header.header_end]])?;
        if !constant_time_eq(stored_hmac, &expected_hmac) {
            return Err(Error::InvalidKey);
        }
        let block_data = &bytes[header.header_end + 64..];
        let ciphertext = hmac_unwrap(block_data, &base_key)?;
        let final_key = sha256_of(&[&header.master_seed, transformed.as_slice()]);
        let plaintext = outer_decrypt(header.cipher, &final_key, &header.iv, &ciphertext)?;
        let decompressed = match header.compression {
            Compression::None => plaintext,
            Compression::GZip => decompress_gzip(&plaintext)?,
        };
        let decrypt_done = Instant::now();
        let inner = parse_inner_header(&decompressed)?;
        let xml_bytes = &decompressed[inner.xml_start..];
        let xml = std::str::from_utf8(xml_bytes).map_err(|_| corrupt("XML is not valid UTF-8"))?;
        let parsed = xml_read::parse_document(xml, inner.stream, inner.binary_pool)?;
        let parse_done = Instant::now();
        let timings = OpenTimings {
            header: kdf_started - started,
            kdf: kdf_done - kdf_started,
            decrypt: decrypt_done - kdf_done,
            parse: parse_done - decrypt_done,
        };
        let vault = Vault {
            metadata: parsed.metadata,
            root_group: parsed.root_group,
            deleted_objects: parsed.deleted_objects,
            cipher: header.cipher,
            compression: header.compression,
            public_custom_data: header.public_custom_data,
            unknown_file_elements: parsed.unknown_file_elements,
            unknown_file_attributes: parsed.unknown_file_attributes,
            unknown_root_elements: parsed.unknown_root_elements,
            unknown_root_attributes: parsed.unknown_root_attributes,
            format_version: header.version,
            kdf: header.kdf,
            kdf_params: header.kdf_params,
            unknown_header_fields: header.unknown_fields,
        };
        Ok((vault, timings))
    }

    /// Save the vault with `key`, generating a fresh master seed,
    /// encryption IV, inner stream key, and per-block HMAC keys.
    /// KDF parameters are written back as they were read (or as
    /// configured at creation).
    pub fn save(&self, key: &CompositeKey) -> Result<Vec<u8>> {
        let version = required_version(self);
        let transformed = self.kdf.transform(&key.raw_key())?;

        let mut master_seed = Zeroizing::new([0u8; 32]);
        fill_random(master_seed.as_mut_slice())?;
        let mut iv = vec![0u8; self.cipher.iv_len()];
        fill_random(&mut iv)?;
        let mut inner_key = Zeroizing::new(vec![0u8; 64]);
        fill_random(inner_key.as_mut_slice())?;

        let stream = InnerStream::new_chacha(inner_key.as_slice());
        let written = xml_write::write_document(self, stream, version);

        // Inner header + XML, then compression, then encryption.
        let mut plain: Vec<u8> = Vec::new();
        write_inner_field(&mut plain, 1, &3u32.to_le_bytes())?;
        write_inner_field(&mut plain, 2, inner_key.as_slice())?;
        for binary in &written.binary_pool {
            let mut field = Vec::with_capacity(binary.len() + 1);
            field.push(1u8);
            field.extend_from_slice(binary);
            write_inner_field(&mut plain, 3, &field)?;
        }
        write_inner_field(&mut plain, 0, &[])?;
        plain.extend_from_slice(written.xml.as_bytes());

        let compressed = match self.compression {
            Compression::None => plain,
            Compression::GZip => compress_gzip(&plain)?,
        };
        let final_key = sha256_of(&[master_seed.as_slice(), transformed.as_slice()]);
        let ciphertext = outer_encrypt(self.cipher, &final_key, &iv, &compressed)?;

        // Header.
        let mut header: Vec<u8> = Vec::new();
        header.extend_from_slice(&SIGNATURE_1.to_le_bytes());
        header.extend_from_slice(&SIGNATURE_2.to_le_bytes());
        header.extend_from_slice(&version.to_le_bytes());
        let cipher_uuid: &[u8; 16] = match self.cipher {
            Cipher::Aes256Cbc => &CIPHER_AES256,
            Cipher::ChaCha20 => &CIPHER_CHACHA20,
        };
        write_header_field(&mut header, 2, cipher_uuid)?;
        let compression_value: i32 = match self.compression {
            Compression::None => 0,
            Compression::GZip => 1,
        };
        write_header_field(&mut header, 3, &compression_value.to_le_bytes())?;
        write_header_field(&mut header, 4, master_seed.as_slice())?;
        write_header_field(&mut header, 7, &iv)?;
        let kdf_serialized = serialize_variant_map(&self.kdf_params)?;
        write_header_field(&mut header, 11, &kdf_serialized)?;
        if !self.public_custom_data.is_empty() {
            let public_serialized = serialize_variant_map(&self.public_custom_data)?;
            write_header_field(&mut header, 12, &public_serialized)?;
        }
        for (id, data) in &self.unknown_header_fields {
            write_header_field(&mut header, *id, data)?;
        }
        write_header_field(&mut header, 0, b"\r\n\r\n")?;

        let base_key = hmac_base_key(master_seed.as_slice(), &transformed);
        let header_hmac_key = block_hmac_key(u64::MAX, &base_key);
        let header_hmac = hmac_sha256(&header_hmac_key, &[&header])?;
        let header_sha = sha256_of(&[&header]);
        let blocks = hmac_wrap(&ciphertext, &base_key)?;

        let mut out = Vec::with_capacity(header.len() + 64 + blocks.len());
        out.extend_from_slice(&header);
        out.extend_from_slice(&header_sha);
        out.extend_from_slice(&header_hmac);
        out.extend_from_slice(&blocks);
        Ok(out)
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::kdf::{Argon2Settings, KdfSettings};
    use crate::model::Entry;

    /// No KeePassXC-written fixture uses the Salsa20 inner stream
    /// (its KDBX4 writer always selects ChaCha20), so assemble a
    /// Salsa20-inner vault by hand — same container pipeline, inner
    /// header advertising Salsa20 — and check that `open` decrypts
    /// protected values through it, in stream order.
    #[test]
    fn salsa20_inner_stream_reads_back() {
        let key = CompositeKey::password("salsa-test");
        let mut vault = Vault::create(
            Cipher::Aes256Cbc,
            Compression::None,
            KdfSettings::Argon2id(Argon2Settings {
                salt: Some(vec![0x5a; 32]),
                version: 0x13,
                iterations: 1,
                memory_kib: 1024,
                parallelism: 1,
            }),
        )
        .unwrap();
        let mut entry = Entry::new();
        entry.set_title("Salsa Entry");
        entry.set_password("salsa-secret");
        entry.set_field_protected("CustomSecret", "custom-value", true);
        let root = vault.root_group().uuid;
        vault.add_entry(&root, entry).unwrap();

        // Assemble the file with a Salsa20 inner stream.
        let transformed = vault.kdf.transform(&key.raw_key()).unwrap();
        let master_seed = [7u8; 32];
        let iv = [3u8; 16];
        let inner_key = vec![9u8; 48];
        let written =
            xml_write::write_document(&vault, InnerStream::new_salsa(&inner_key), 0x0004_0000);
        let mut plain: Vec<u8> = Vec::new();
        write_inner_field(&mut plain, 1, &2u32.to_le_bytes()).unwrap();
        write_inner_field(&mut plain, 2, &inner_key).unwrap();
        for binary in &written.binary_pool {
            let mut field = vec![1u8];
            field.extend_from_slice(binary);
            write_inner_field(&mut plain, 3, &field).unwrap();
        }
        write_inner_field(&mut plain, 0, &[]).unwrap();
        plain.extend_from_slice(written.xml.as_bytes());

        let final_key = sha256_of(&[&master_seed, transformed.as_slice()]);
        let ciphertext = outer_encrypt(Cipher::Aes256Cbc, &final_key, &iv, &plain).unwrap();

        let mut header: Vec<u8> = Vec::new();
        header.extend_from_slice(&SIGNATURE_1.to_le_bytes());
        header.extend_from_slice(&SIGNATURE_2.to_le_bytes());
        header.extend_from_slice(&0x0004_0000u32.to_le_bytes());
        write_header_field(&mut header, 2, &CIPHER_AES256).unwrap();
        write_header_field(&mut header, 3, &0i32.to_le_bytes()).unwrap();
        write_header_field(&mut header, 4, &master_seed).unwrap();
        write_header_field(&mut header, 7, &iv).unwrap();
        let kdf_serialized = serialize_variant_map(&vault.kdf_params).unwrap();
        write_header_field(&mut header, 11, &kdf_serialized).unwrap();
        write_header_field(&mut header, 0, b"\r\n\r\n").unwrap();

        let base_key = hmac_base_key(&master_seed, &transformed);
        let header_hmac_key = block_hmac_key(u64::MAX, &base_key);
        let header_hmac = hmac_sha256(&header_hmac_key, &[&header]).unwrap();
        let header_sha = sha256_of(&[&header]);
        let blocks = hmac_wrap(&ciphertext, &base_key).unwrap();
        let mut file = header;
        file.extend_from_slice(&header_sha);
        file.extend_from_slice(&header_hmac);
        file.extend_from_slice(&blocks);

        let opened = Vault::open(&file, &key).unwrap();
        let entry = &opened.root_group().entries[0];
        assert_eq!(entry.title(), "Salsa Entry");
        assert_eq!(entry.password(), "salsa-secret");
        assert_eq!(entry.field_value("CustomSecret"), Some("custom-value"));
    }
}
