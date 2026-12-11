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

//! Item types, identical to the desktop's (`QaflNewItem.cpp`): the same
//! ids, the same extra fields with the same protection flags, stored
//! in the same unprotected `Qafl type` attribute, and the same rules
//! for an entry that has no type attribute. Passkeys are read from
//! KeePassXC's `KPEX_PASSKEY_*` attributes, so a passkey saved on the
//! phone works on the desktop and the other way round.

use crate::model::Entry;
use crate::totp;

/// The attribute that holds an item's type id.
pub const TYPE_ATTRIBUTE: &str = "Qafl type";

/// One extra field of a type.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct TypeField {
    /// Field name (also the KeePassXC attribute key).
    pub name: &'static str,
    /// Whether the field is stored protected.
    pub protected: bool,
}

/// An item type.
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct ItemType {
    /// Stable id stored in `Qafl type`.
    pub id: &'static str,
    /// English display name (the app translates it).
    pub name: &'static str,
    /// Extra fields beyond the five standard ones.
    pub fields: &'static [TypeField],
    /// Listed under "More types" in the picker.
    pub more: bool,
}

const fn f(name: &'static str) -> TypeField {
    TypeField {
        name,
        protected: false,
    }
}

const fn p(name: &'static str) -> TypeField {
    TypeField {
        name,
        protected: true,
    }
}

/// Every type, in the desktop's order. Index 0 is Login, the default.
pub static ITEM_TYPES: [ItemType; 10] = [
    ItemType {
        id: "login",
        name: "Login",
        fields: &[],
        more: false,
    },
    ItemType {
        id: "secure-note",
        name: "Secure note",
        fields: &[],
        more: false,
    },
    ItemType {
        id: "card",
        name: "Card",
        fields: &[
            f("Cardholder name"),
            p("Card number"),
            f("Expiry date"),
            p("Security code"),
            p("PIN"),
        ],
        more: false,
    },
    ItemType {
        id: "identity",
        name: "Identity",
        fields: &[
            f("First name"),
            f("Last name"),
            f("Email"),
            f("Phone"),
            f("Address"),
            f("Date of birth"),
        ],
        more: false,
    },
    ItemType {
        id: "api-key",
        name: "API key",
        fields: &[f("Key ID")],
        more: false,
    },
    ItemType {
        id: "wifi",
        name: "Wi-Fi",
        fields: &[f("Network name"), f("Security type")],
        more: false,
    },
    ItemType {
        id: "bank-account",
        name: "Bank account",
        fields: &[
            f("Account holder"),
            p("Account number"),
            f("IBAN"),
            f("SWIFT/BIC"),
            p("PIN"),
        ],
        more: true,
    },
    ItemType {
        id: "passport",
        name: "Passport",
        fields: &[
            f("Full name"),
            p("Passport number"),
            f("Country"),
            f("Issue date"),
            f("Expiry date"),
        ],
        more: true,
    },
    ItemType {
        id: "server",
        name: "Server",
        fields: &[f("Hostname"), f("Port")],
        more: true,
    },
    ItemType {
        id: "software-licence",
        name: "Software licence",
        fields: &[f("Licensed to"), p("Licence key"), f("Version")],
        more: true,
    },
];

/// Look a type up by id.
pub fn by_id(id: &str) -> Option<&'static ItemType> {
    ITEM_TYPES.iter().find(|t| t.id == id)
}

/// The entry's type, with the desktop's `detectTypeIndex` rules: an
/// unprotected `Qafl type` with a known id wins; otherwise an entry
/// with a one-time code or a URL is a Login, one with only notes is a
/// Secure note, and anything else is a Login.
pub fn detect(entry: &Entry) -> &'static ItemType {
    if let Some(field) = entry.fields.iter().find(|f| f.key == TYPE_ATTRIBUTE) {
        if !field.protected {
            if let Some(found) = by_id(field.value.as_str()) {
                return found;
            }
        }
    }
    let login = &ITEM_TYPES[0];
    if totp::from_entry(entry).is_some() || !entry.url().is_empty() {
        return login;
    }
    let has_user = !entry.username().is_empty();
    let has_password = !entry.password().is_empty();
    if !has_user && !has_password && !entry.notes().is_empty() {
        return &ITEM_TYPES[1];
    }
    login
}

/// Prepare a new entry of `item_type`: the type attribute and its empty
/// extra fields with their protection flags, as the desktop creates them.
pub fn apply(entry: &mut Entry, item_type: &ItemType) {
    entry.set_field_protected(TYPE_ATTRIBUTE, item_type.id, false);
    for field in item_type.fields {
        if entry.field_value(field.name).is_none() {
            entry.set_field_protected(field.name, "", field.protected);
        }
    }
}

/// What a row copies and shows for each type (MOBILE.md §5.2, §5.3).
#[derive(Clone, Copy, Debug, PartialEq, Eq)]
pub struct TypeKeys {
    /// The field shown under the title in lists.
    pub subtitle: &'static str,
    /// The field the row's copy button copies.
    pub secret: &'static str,
}

/// The list subtitle and the copied secret for a type.
pub fn keys(item_type: &ItemType) -> TypeKeys {
    match item_type.id {
        "card" => TypeKeys {
            subtitle: "Cardholder name",
            secret: "Card number",
        },
        "secure-note" => TypeKeys {
            subtitle: "Notes",
            secret: "Notes",
        },
        "identity" => TypeKeys {
            subtitle: "Email",
            secret: "Phone",
        },
        "api-key" => TypeKeys {
            subtitle: "Key ID",
            secret: "Password",
        },
        "wifi" => TypeKeys {
            subtitle: "Network name",
            secret: "Password",
        },
        "bank-account" => TypeKeys {
            subtitle: "Account holder",
            secret: "Account number",
        },
        "passport" => TypeKeys {
            subtitle: "Full name",
            secret: "Passport number",
        },
        "server" => TypeKeys {
            subtitle: "Hostname",
            secret: "Password",
        },
        "software-licence" => TypeKeys {
            subtitle: "Licensed to",
            secret: "Licence key",
        },
        _ => TypeKeys {
            subtitle: "UserName",
            secret: "Password",
        },
    }
}

/// KeePassXC's passkey attributes.
pub mod passkey {
    /// Marker attribute KeePassXC sets on a passkey entry.
    pub const MARKER: &str = "KPEX_PASSKEY";
    /// Relying party id (the website's domain).
    pub const RELYING_PARTY: &str = "KPEX_PASSKEY_RELYING_PARTY";
    /// Account name shown to the user.
    pub const USERNAME: &str = "KPEX_PASSKEY_USERNAME";
    /// Base64url credential id.
    pub const CREDENTIAL_ID: &str = "KPEX_PASSKEY_CREDENTIAL_ID";
    /// Base64url user handle.
    pub const USER_HANDLE: &str = "KPEX_PASSKEY_USER_HANDLE";
    /// Older name of the user handle.
    pub const GENERATED_USER_ID: &str = "KPEX_PASSKEY_GENERATED_USER_ID";
    /// PKCS#8 private key in PEM (protected).
    pub const PRIVATE_KEY_PEM: &str = "KPEX_PASSKEY_PRIVATE_KEY_PEM";
    /// Backup eligible flag.
    pub const FLAG_BE: &str = "KPEX_PASSKEY_FLAG_BE";
    /// Backup state flag.
    pub const FLAG_BS: &str = "KPEX_PASSKEY_FLAG_BS";
}

/// Display data of a passkey saved on an entry.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct PasskeyInfo {
    /// The relying party (for example `github.com`).
    pub relying_party: String,
    /// The account name.
    pub username: String,
}

/// The entry's passkey, if it has one (a relying party and a private key).
pub fn passkey_info(entry: &Entry) -> Option<PasskeyInfo> {
    let relying_party = entry.field_value(passkey::RELYING_PARTY)?.trim();
    let has_key = entry
        .field_value(passkey::PRIVATE_KEY_PEM)
        .is_some_and(|pem| !pem.trim().is_empty());
    if relying_party.is_empty() || !has_key {
        return None;
    }
    Some(PasskeyInfo {
        relying_party: relying_party.to_owned(),
        username: entry
            .field_value(passkey::USERNAME)
            .unwrap_or_else(|| entry.username())
            .to_owned(),
    })
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn detects_like_the_desktop() {
        let mut card = Entry::new();
        apply(&mut card, by_id("card").unwrap());
        assert_eq!(detect(&card).id, "card");
        assert!(
            card.fields
                .iter()
                .find(|f| f.key == "Card number")
                .unwrap()
                .protected
        );
        assert!(
            !card
                .fields
                .iter()
                .find(|f| f.key == TYPE_ATTRIBUTE)
                .unwrap()
                .protected
        );

        let mut note = Entry::new();
        note.set_notes("door code is in the drawer");
        assert_eq!(detect(&note).id, "secure-note");

        let mut site = Entry::new();
        site.set_url("https://example.com");
        site.set_notes("x");
        assert_eq!(detect(&site).id, "login");

        let mut unknown = Entry::new();
        unknown.set_field(TYPE_ATTRIBUTE, "spaceship");
        assert_eq!(detect(&unknown).id, "login");

        let mut protected = Entry::new();
        protected.set_field_protected(TYPE_ATTRIBUTE, "card", true);
        assert_eq!(
            detect(&protected).id,
            "login",
            "a protected type attribute is ignored"
        );
    }

    #[test]
    fn ten_types_with_four_under_more() {
        assert_eq!(ITEM_TYPES.len(), 10);
        assert_eq!(ITEM_TYPES.iter().filter(|t| t.more).count(), 4);
    }

    #[test]
    fn passkeys() {
        let mut entry = Entry::new();
        entry.set_field(passkey::RELYING_PARTY, "github.com");
        entry.set_field(passkey::USERNAME, "sara");
        assert!(passkey_info(&entry).is_none(), "no key, no passkey");
        entry.set_field_protected(
            passkey::PRIVATE_KEY_PEM,
            "-----BEGIN PRIVATE KEY-----",
            true,
        );
        assert_eq!(passkey_info(&entry).unwrap().relying_party, "github.com");
    }
}
