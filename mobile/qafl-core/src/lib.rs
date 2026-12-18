/*
 *  Copyright (C) 2026 Qafl contributors
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  this program is free software: you can redistribute it and/or modify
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

//! Shared Rust core for Qafl vaults: reads and writes KDBX 4.0/4.1
//! files byte-compatible with KeePassXC, with no UI and written
//! entirely in safe Rust.
//!
//! ```no_run
//! use qafl_core::{CompositeKey, Vault};
//!
//! let bytes: Vec<u8> = std::fs::read("vault.kdbx").unwrap();
//! let key = CompositeKey::password("correct horse battery staple");
//! let mut vault = Vault::open(&bytes, &key).unwrap();
//! let root = vault.root_group().uuid;
//! let saved = vault.save(&key).unwrap();
//! # let _ = root;
//! # let _ = saved;
//! ```

mod format;
mod inner;
mod xml_read;
mod xml_write;

pub mod compat;
pub mod domain;
pub mod error;
pub mod health;
pub mod item_type;
pub mod kdf;
pub mod key;
pub mod merge;
pub mod model;
pub mod passgen;
pub mod passkey;
pub mod release_sig;
pub mod safety;
pub mod scan;
pub mod search;
pub mod secret;
pub mod tile;
pub mod time;
pub mod totp;
pub mod variant;

pub use domain::{DomainIndex, Matches};
pub use error::{Error, Result};
pub use format::OpenTimings;
pub use kdf::{AesKdfSettings, Argon2Settings, KdfSettings};
pub use key::CompositeKey;
pub use merge::{MergeMode, MergeSummary};
pub use model::{
    Attachment, AutoTypeAssociation, AutoTypeSettings, Cipher, Compression, CustomData,
    CustomDataItem, CustomIcon, DeletedObject, Entry, EntryField, Group, MemoryProtection,
    Metadata, TimeInfo, TriState, Vault, XmlFragment,
};
pub use search::SearchIndex;
pub use secret::SecretString;
pub use time::KdbxTime;
pub use variant::{VariantMap, VariantValue};
