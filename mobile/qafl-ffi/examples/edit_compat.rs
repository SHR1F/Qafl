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

//! Writes a vault edited the way the phone edits (`scripts/edit-compat.sh`
//! then opens it with keepassxc-cli). Uses only the public bindings API.
//!
//! Usage: `edit_compat <fixture.kdbx> <password> <out.kdbx>`

use qafl_ffi::{EditField, ItemEdit, PasskeyCreate, QaflVault, ScanTarget};

fn main() {
    let args: Vec<String> = std::env::args().collect();
    let [_, fixture, password, out] = args.as_slice() else {
        eprintln!("usage: edit_compat <fixture.kdbx> <password> <out.kdbx>");
        std::process::exit(2);
    };
    let bytes = std::fs::read(fixture).expect("read fixture");
    let vault =
        QaflVault::unlock(bytes, Some(password.as_bytes().to_vec()), None, 1024).expect("unlock");

    // 1. Edit the Arabic login: new password, a one-time code, favorite.
    let arabic = vault
        .items()
        .unwrap()
        .into_iter()
        .find(|i| i.title == "حساب البنك")
        .expect("fixture item");
    let mut edit = vault.edit_values(arabic.id.clone()).unwrap();
    for field in &mut edit.fields {
        if field.key == "Password" {
            field.value = b"edited-on-the-phone-2026".to_vec();
        }
    }
    edit.otp = b"JBSWY3DPEHPK3PXP".to_vec();
    edit.favorite = true;
    vault.update_item(arabic.id.clone(), edit).unwrap();

    // 2. A new card in Banking.
    let banking = vault
        .folders()
        .unwrap()
        .into_iter()
        .find(|f| f.path == "Banking")
        .expect("Banking");
    vault
        .create_item(
            "card".into(),
            Some(banking.id),
            ItemEdit {
                title: "Phone card".into(),
                fields: vec![
                    EditField {
                        key: "Card number".into(),
                        value: b"4111111111111111".to_vec(),
                        protected: true,
                    },
                    EditField {
                        key: "Cardholder name".into(),
                        value: b"Sara Khalid".to_vec(),
                        protected: false,
                    },
                ],
                url: String::new(),
                notes: "بطاقة للسفر".as_bytes().to_vec(),
                otp: Vec::new(),
                favorite: false,
            },
        )
        .unwrap();

    // 3. Link an app, delete an item (recycle bin), duplicate another.
    let email = vault
        .items()
        .unwrap()
        .into_iter()
        .find(|i| i.title == "Email")
        .expect("Email");
    vault
        .link_app(email.id.clone(), "com.example.mail".into())
        .unwrap();
    let root = vault
        .items()
        .unwrap()
        .into_iter()
        .find(|i| i.title == "Root Entry")
        .expect("Root Entry");
    vault.delete_item(root.id).unwrap();
    vault
        .duplicate_item(email.id, "Email (copy)".into())
        .unwrap();

    // 4. A code from a scanned QR code, as a new item.
    vault
        .apply_scan(
            b"otpauth://totp/Scanned%20Shop:sara?secret=JBSWY3DPEHPK3PXP&digits=8".to_vec(),
            vec![ScanTarget {
                index: 0,
                item_id: None,
            }],
            None,
        )
        .unwrap();

    // 5. A passkey made on the phone, in KeePassXC's KPEX_PASSKEY_* layout.
    vault
        .create_passkey(
            PasskeyCreate {
                rp_id: "example.com".into(),
                rp_name: "Example passkey".into(),
                user_id: "dXNlci0x".into(),
                user_name: "sara".into(),
                algorithms: vec![-7],
                client_data_json:
                    r#"{"type":"webauthn.create","challenge":"AA","origin":"https://example.com"}"#
                        .into(),
                client_data_hash: None,
                origin: "https://example.com".into(),
            },
            None,
            None,
        )
        .unwrap();

    std::fs::write(out, vault.save().unwrap()).expect("write");
}
