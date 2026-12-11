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

package app.qafl.ui.components

import androidx.compose.runtime.Composable
import androidx.compose.ui.res.stringResource
import app.qafl.R

/**
 * Display names for the desktop's field keys and item types. The keys themselves stay
 * as the desktop writes them (so KeePassXC and Qafl desktop read the same vault); only
 * the label is translated. Unknown custom fields show their own name.
 */
private val FIELD_LABELS = mapOf(
    "Title" to R.string.field_title,
    "UserName" to R.string.field_username,
    "Password" to R.string.field_password,
    "URL" to R.string.field_website,
    "Notes" to R.string.field_notes,
    "Cardholder name" to R.string.field_cardholder,
    "Card number" to R.string.field_card_number,
    "Expiry date" to R.string.field_expiry,
    "Security code" to R.string.field_security_code,
    "PIN" to R.string.field_pin,
    "First name" to R.string.field_first_name,
    "Last name" to R.string.field_last_name,
    "Email" to R.string.field_email,
    "Phone" to R.string.field_phone,
    "Address" to R.string.field_address,
    "Date of birth" to R.string.field_birth,
    "Key ID" to R.string.field_key_id,
    "Network name" to R.string.field_network,
    "Security type" to R.string.field_security_type,
    "Account holder" to R.string.field_account_holder,
    "Account number" to R.string.field_account_number,
    "IBAN" to R.string.field_iban,
    "SWIFT/BIC" to R.string.field_swift,
    "Full name" to R.string.field_full_name,
    "Passport number" to R.string.field_passport_number,
    "Country" to R.string.field_country,
    "Issue date" to R.string.field_issue_date,
    "Hostname" to R.string.field_hostname,
    "Port" to R.string.field_port,
    "Licensed to" to R.string.field_licensed_to,
    "Licence key" to R.string.field_licence_key,
    "Version" to R.string.field_version,
)

@Composable
fun fieldLabel(key: String): String = FIELD_LABELS[key]?.let { stringResource(it) } ?: key

/** The same label outside composition (toasts). */
fun fieldLabel(context: android.content.Context, key: String): String = FIELD_LABELS[key]?.let { context.getString(it) } ?: key

private val TYPE_NAMES = mapOf(
    "login" to R.string.type_login,
    "secure-note" to R.string.type_note,
    "card" to R.string.type_card,
    "identity" to R.string.type_identity,
    "api-key" to R.string.type_api_key,
    "wifi" to R.string.type_wifi,
    "bank-account" to R.string.type_bank,
    "passport" to R.string.type_passport,
    "server" to R.string.type_server,
    "software-licence" to R.string.type_licence,
)

/** The plural chip label for a type ("Logins", "Cards"). */
private val TYPE_CHIPS = mapOf(
    "login" to R.string.chip_logins,
    "secure-note" to R.string.chip_notes,
    "card" to R.string.chip_cards,
    "identity" to R.string.chip_identities,
    "api-key" to R.string.chip_api_keys,
    "wifi" to R.string.chip_wifi,
    "bank-account" to R.string.chip_bank,
    "passport" to R.string.chip_passports,
    "server" to R.string.chip_servers,
    "software-licence" to R.string.chip_licences,
)

@Composable
fun typeName(id: String): String = TYPE_NAMES[id]?.let { stringResource(it) } ?: id

@Composable
fun typeChip(id: String): String = TYPE_CHIPS[id]?.let { stringResource(it) } ?: id

fun typeIcon(id: String) = when (id) {
    "secure-note" -> QaflIcons.Note
    "card" -> QaflIcons.Card
    "identity" -> QaflIcons.Identity
    "api-key" -> QaflIcons.Code
    "wifi" -> QaflIcons.Wifi
    "bank-account" -> QaflIcons.Bank
    "passport" -> QaflIcons.Identity
    "server" -> QaflIcons.Server
    "software-licence" -> QaflIcons.Key
    else -> QaflIcons.Login
}
