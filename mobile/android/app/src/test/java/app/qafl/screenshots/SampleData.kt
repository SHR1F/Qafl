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

package app.qafl.screenshots

import app.qafl.core.FieldKind
import app.qafl.core.FieldView
import app.qafl.core.ItemDetail
import app.qafl.core.ItemSummary
import app.qafl.core.PasskeyView
import app.qafl.data.VaultRef

/** The mockups' sample vault (MOBILE.md mockups v0.2), as the screens receive it. */
object SampleData {
    private var n = 0

    fun item(
        title: String,
        subtitle: String,
        letter: String,
        hue: Int,
        type: String = "login",
        ltr: Boolean = true,
        host: String? = null,
        favorite: Boolean = false,
        code: Boolean = false,
        passkey: Boolean = false,
        copyKey: String = "Password",
        folder: String = "",
        usedDaysAgo: Int = 0,
    ) = ItemSummary(
        id = "00000000-0000-4000-8000-%012d".format(++n),
        title = title,
        subtitle = subtitle,
        subtitleIsLtr = ltr,
        host = host,
        typeId = type,
        tileLetter = letter,
        tileHue = hue.toUByte(),
        favorite = favorite,
        hasCode = code,
        hasPasskey = passkey,
        copyKey = copyKey,
        folder = folder,
        tags = emptyList(),
        modifiedUnix = NOW - 86_400L * 40,
        usedUnix = NOW - 3_600L - 86_400L * usedDaysAgo,
    )

    const val NOW = 1_796_000_000L

    fun github(arabic: Boolean = false) = item(
        "GitHub", "sara.k@mail.com", "G", 2, host = "github.com", code = true, passkey = true, folder = if (arabic) "العمل" else "Work",
    )

    fun recent(arabic: Boolean): List<ItemSummary> = listOf(
        github(arabic),
        item(if (arabic) "بنك لومن" else "Lumen Bank", "sara.khalid", if (arabic) "ب" else "L", 0, host = "lumenbank.example", code = true, usedDaysAgo = 1),
        item(if (arabic) "بريد نورثويند" else "Northwind Mail", "sara@northwind.example", if (arabic) "ب" else "N", 6, host = "northwind.example", code = true, usedDaysAgo = 2),
    )

    fun favorites(arabic: Boolean): List<ItemSummary> = listOf(
        item(if (arabic) "واي فاي المنزل" else "Home Wi-Fi", "Qafl-5G", if (arabic) "و" else "H", 3, type = "wifi", favorite = true, usedDaysAgo = 9),
    )

    fun more(arabic: Boolean): List<ItemSummary> = listOf(
        item(if (arabic) "بطاقة السفر" else "Travel card", "•••• 4021", if (arabic) "ب" else "T", 4, type = "card", copyKey = "Card number", usedDaysAgo = 20),
        item("Cloud Drive", "sara.k@work.example", "C", 1, host = "drive.example", code = true, usedDaysAgo = 5),
        item(if (arabic) "مسجل النطاقات" else "Domain registrar", "sara.k", "D", 3, code = true, usedDaysAgo = 30),
        item("Steam", "sara_k", "S", 5, code = true, usedDaysAgo = 12),
    )

    fun all(arabic: Boolean): List<ItemSummary> = (recent(arabic) + favorites(arabic) + more(arabic)).sortedBy { it.title.lowercase() }

    fun githubDetail(arabic: Boolean = false) = ItemDetail(
        summary = github(arabic),
        fields = listOf(
            FieldView("UserName", "sara.k@mail.com", false, FieldKind.USERNAME),
            FieldView("Password", null, true, FieldKind.SECRET),
        ),
        url = "https://github.com",
        notes = null,
        notesProtected = false,
        passkey = PasskeyView("github.com", "sara.k"),
        attachments = emptyList(),
        createdUnix = NOW - 86_400L * 400,
        expiresUnix = null,
        historyCount = 3u,
    )

    fun wifiDetail(arabic: Boolean = false) = ItemDetail(
        summary = favorites(arabic).first(),
        fields = listOf(
            FieldView("Network name", "Qafl-5G", false, FieldKind.USERNAME),
            FieldView("Security type", "WPA2", false, FieldKind.TEXT),
            FieldView("Password", null, true, FieldKind.SECRET),
        ),
        url = null,
        notes = if (arabic) "الراوتر في غرفة المعيشة" else "Router is in the living room",
        notesProtected = false,
        passkey = null,
        attachments = emptyList(),
        createdUnix = NOW - 86_400L * 200,
        expiresUnix = null,
        historyCount = 0u,
    )

    val vaults = listOf(
        VaultRef("content://com.google.android.apps.docs.storage/document/personal", "Personal.kdbx", "Personal", "Google Drive", lastOpenedMillis = 2),
        VaultRef("content://com.dropbox.android.document/family", "Family.kdbx", "Family", "Dropbox", lastOpenedMillis = 1),
    )
    val vaultsArabic = listOf(
        vaults[0].copy(name = "شخصي"),
        vaults[1].copy(name = "العائلة"),
    )
}
