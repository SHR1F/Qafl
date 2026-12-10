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

//! KDBX VariantDictionary (used for KDF parameters and public custom
//! data). Parsing preserves entry order and exact value types so a
//! vault can be written back with its parameters unchanged.

use crate::error::{corrupt, Result};

/// Maximum accepted length of a VariantDictionary entry name.
const MAX_NAME_LEN: u32 = 1024 * 1024;
/// Maximum accepted length of a VariantDictionary entry value.
const MAX_VALUE_LEN: u32 = 64 * 1024 * 1024;

/// A VariantDictionary value. Tag bytes match KeePass2's
/// `VariantMapFieldType`.
#[derive(Clone, PartialEq, Eq)]
pub enum VariantValue {
    /// 0x08 Bool (one byte).
    Bool(bool),
    /// 0x0C Int32.
    Int32(i32),
    /// 0x04 UInt32.
    UInt32(u32),
    /// 0x0D Int64.
    Int64(i64),
    /// 0x05 UInt64.
    UInt64(u64),
    /// 0x18 String (UTF-8).
    String(String),
    /// 0x42 ByteArray.
    ByteArray(Vec<u8>),
}

impl VariantValue {
    /// The value as `u64`, if it is a non-negative number.
    pub fn as_u64(&self) -> Option<u64> {
        match self {
            VariantValue::UInt32(v) => Some(u64::from(*v)),
            VariantValue::UInt64(v) => Some(*v),
            VariantValue::Int32(v) => u64::try_from(*v).ok(),
            VariantValue::Int64(v) => u64::try_from(*v).ok(),
            _ => None,
        }
    }

    /// The value as `i64`, if it is a number in range.
    pub fn as_i64(&self) -> Option<i64> {
        match self {
            VariantValue::UInt32(v) => Some(i64::from(*v)),
            VariantValue::UInt64(v) => i64::try_from(*v).ok(),
            VariantValue::Int32(v) => Some(i64::from(*v)),
            VariantValue::Int64(v) => Some(*v),
            _ => None,
        }
    }

    /// The value as bytes, if it is a ByteArray.
    pub fn as_byte_array(&self) -> Option<&[u8]> {
        match self {
            VariantValue::ByteArray(bytes) => Some(bytes),
            _ => None,
        }
    }
}

impl std::fmt::Debug for VariantValue {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        match self {
            VariantValue::Bool(v) => f.debug_tuple("Bool").field(v).finish(),
            VariantValue::Int32(v) => f.debug_tuple("Int32").field(v).finish(),
            VariantValue::UInt32(v) => f.debug_tuple("UInt32").field(v).finish(),
            VariantValue::Int64(v) => f.debug_tuple("Int64").field(v).finish(),
            VariantValue::UInt64(v) => f.debug_tuple("UInt64").field(v).finish(),
            VariantValue::String(v) => f.debug_tuple("String").field(v).finish(),
            // Byte arrays here can hold KDF seeds; never print contents.
            VariantValue::ByteArray(bytes) => write!(f, "ByteArray(<{} bytes>)", bytes.len()),
        }
    }
}

/// A parsed VariantDictionary: ordered `(name, value)` entries.
pub type VariantMap = Vec<(String, VariantValue)>;

/// Look up an entry by name (first match wins).
pub fn variant_get<'a>(map: &'a VariantMap, name: &str) -> Option<&'a VariantValue> {
    map.iter().find(|(k, _)| k == name).map(|(_, v)| v)
}

/// Parse a serialized VariantDictionary.
pub fn parse_variant_map(data: &[u8]) -> Result<VariantMap> {
    if data.len() < 2 {
        return Err(corrupt("variant map too short"));
    }
    let version = u16::from_le_bytes([data[0], data[1]]);
    // Mirror KeePassXC: compare only the critical (high) byte.
    if version & 0xFF00 > 0x0100 {
        return Err(corrupt("unsupported variant map version"));
    }
    let mut pos = 2usize;
    let mut entries = Vec::new();
    loop {
        let field_type = *data
            .get(pos)
            .ok_or_else(|| corrupt("variant map truncated"))?;
        pos += 1;
        if field_type == 0 {
            break;
        }
        let name_len = read_u32(data, &mut pos)?;
        if name_len > MAX_NAME_LEN {
            return Err(corrupt("variant map name too large"));
        }
        let name_bytes = take(data, &mut pos, name_len as usize)?;
        let name = std::str::from_utf8(name_bytes)
            .map_err(|_| corrupt("variant map name is not UTF-8"))?
            .to_owned();
        let value_len = read_u32(data, &mut pos)?;
        if value_len > MAX_VALUE_LEN {
            return Err(corrupt("variant map value too large"));
        }
        let value = take(data, &mut pos, value_len as usize)?;
        let parsed = match field_type {
            0x04 => {
                if value.len() != 4 {
                    return Err(corrupt("variant map UInt32 with wrong length"));
                }
                let mut b = [0u8; 4];
                b.copy_from_slice(value);
                VariantValue::UInt32(u32::from_le_bytes(b))
            }
            0x05 => {
                if value.len() != 8 {
                    return Err(corrupt("variant map UInt64 with wrong length"));
                }
                let mut b = [0u8; 8];
                b.copy_from_slice(value);
                VariantValue::UInt64(u64::from_le_bytes(b))
            }
            0x08 => {
                if value.len() != 1 {
                    return Err(corrupt("variant map Bool with wrong length"));
                }
                VariantValue::Bool(value[0] != 0)
            }
            0x0C => {
                if value.len() != 4 {
                    return Err(corrupt("variant map Int32 with wrong length"));
                }
                let mut b = [0u8; 4];
                b.copy_from_slice(value);
                VariantValue::Int32(i32::from_le_bytes(b))
            }
            0x0D => {
                if value.len() != 8 {
                    return Err(corrupt("variant map Int64 with wrong length"));
                }
                let mut b = [0u8; 8];
                b.copy_from_slice(value);
                VariantValue::Int64(i64::from_le_bytes(b))
            }
            0x18 => VariantValue::String(
                std::str::from_utf8(value)
                    .map_err(|_| corrupt("variant map string is not UTF-8"))?
                    .to_owned(),
            ),
            0x42 => VariantValue::ByteArray(value.to_vec()),
            _ => return Err(corrupt("variant map unknown field type")),
        };
        entries.push((name, parsed));
    }
    Ok(entries)
}

/// Serialize a VariantDictionary with version 0x0100.
pub fn serialize_variant_map(map: &VariantMap) -> Result<Vec<u8>> {
    let mut out = Vec::new();
    out.extend_from_slice(&0x0100u16.to_le_bytes());
    for (name, value) in map {
        let (tag, bytes): (u8, Vec<u8>) = match value {
            VariantValue::Bool(v) => (0x08, vec![u8::from(*v)]),
            VariantValue::Int32(v) => (0x0C, v.to_le_bytes().to_vec()),
            VariantValue::UInt32(v) => (0x04, v.to_le_bytes().to_vec()),
            VariantValue::Int64(v) => (0x0D, v.to_le_bytes().to_vec()),
            VariantValue::UInt64(v) => (0x05, v.to_le_bytes().to_vec()),
            VariantValue::String(s) => (0x18, s.as_bytes().to_vec()),
            VariantValue::ByteArray(b) => (0x42, b.clone()),
        };
        out.push(tag);
        push_lp(&mut out, name.as_bytes())?;
        push_lp(&mut out, &bytes)?;
    }
    out.push(0);
    Ok(out)
}

fn push_lp(out: &mut Vec<u8>, bytes: &[u8]) -> Result<()> {
    let len = u32::try_from(bytes.len()).map_err(|_| corrupt("variant map entry too large"))?;
    out.extend_from_slice(&len.to_le_bytes());
    out.extend_from_slice(bytes);
    Ok(())
}

fn read_u32(data: &[u8], pos: &mut usize) -> Result<u32> {
    let bytes = take(data, pos, 4)?;
    let mut b = [0u8; 4];
    b.copy_from_slice(bytes);
    Ok(u32::from_le_bytes(b))
}

fn take<'a>(data: &'a [u8], pos: &mut usize, len: usize) -> Result<&'a [u8]> {
    let end = pos
        .checked_add(len)
        .ok_or_else(|| corrupt("length overflow"))?;
    let slice = data
        .get(*pos..end)
        .ok_or_else(|| corrupt("variant map truncated"))?;
    *pos = end;
    Ok(slice)
}
