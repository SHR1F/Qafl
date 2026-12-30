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

package app.qafl.ui

import app.qafl.core.ItemSummary
import app.qafl.ui.screens.CodeRowUi
import app.qafl.ui.screens.CodeUi
import app.qafl.core.SafetyView
import app.qafl.ui.screens.FILTER_ALL
import app.qafl.ui.screens.FILTER_FAVORITES
import app.qafl.ui.screens.FILTER_PASSKEYS
import app.qafl.ui.screens.SafetyCheck
import app.qafl.ui.screens.SafetyNote
import app.qafl.ui.screens.codeProgress
import app.qafl.ui.screens.filterFolder
import app.qafl.ui.screens.folderFilter
import app.qafl.ui.screens.nextCodeBoundarySec
import app.qafl.ui.screens.remainingSeconds
import java.text.Collator
import java.util.Locale
import org.junit.Assert.assertEquals
import org.junit.Assert.assertSame
import org.junit.Assert.assertTrue
import org.junit.Test

/** Unit tests for locale-collated Vault sorting, derived index/filter helpers, and Codes timing math. */
class VaultSortingAndCodesTest {
    private var nextId = 0

    private fun item(
        title: String,
        typeId: String = "login",
        favorite: Boolean = false,
        hasPasskey: Boolean = false,
        usedUnix: Long = 0L,
    ) = ItemSummary(
        id = "00000000-0000-4000-8000-%012d".format(++nextId),
        title = title,
        subtitle = "user@example.com",
        subtitleIsLtr = true,
        host = "example.com",
        typeId = typeId,
        tileLetter = title.firstOrNull()?.toString().orEmpty(),
        tileHue = 0u,
        favorite = favorite,
        hasCode = false,
        hasPasskey = hasPasskey,
        copyKey = "Password",
        folder = "",
        tags = emptyList(),
        modifiedUnix = 1_000L,
        usedUnix = usedUnix,
    )

    @Test
    fun arabicCollatorOrdersHamzaAndAlphabetCorrectly() {
        val ar = Locale.forLanguageTag("ar")
        // In UTF-16 codepoints, أ (U+0623) < إ (U+0625), so .lowercase() wrongly places أحمد before إبراهيم.
        // With Collator (Arabic order), أ/إ/آ share the primary Alef weight, so the second letter decides: ب < ح.
        val items = listOf(
            item("يوتيوب"),
            item("أحمد"),
            item("بنك"),
            item("إبراهيم"),
            item("متجر"),
            item("تطبيق"),
            item("آدم"),
        )
        val sorted = sortItemsByTitle(items, ar)
        val titles = sorted.map { it.title }
        assertTrue(
            "Expected إبراهيم before أحمد under Arabic Collator, got $titles",
            titles.indexOf("إبراهيم") < titles.indexOf("أحمد"),
        )
        assertTrue(
            "Expected إبراهيم before آدم under Arabic Collator, got $titles",
            titles.indexOf("إبراهيم") < titles.indexOf("آدم"),
        )
        assertTrue(titles.indexOf("أحمد") < titles.indexOf("بنك"))
        assertTrue(titles.indexOf("بنك") < titles.indexOf("تطبيق"))
        assertTrue(titles.indexOf("تطبيق") < titles.indexOf("متجر"))
        assertTrue(titles.indexOf("متجر") < titles.indexOf("يوتيوب"))

        // Verify exact agreement with Collator.SECONDARY.
        val collator = Collator.getInstance(ar).apply { strength = Collator.SECONDARY }
        for (i in 0 until sorted.lastIndex) {
            assertTrue(collator.compare(sorted[i].title, sorted[i + 1].title) <= 0)
        }
    }

    @Test
    fun buildVaultIndexAndFilterItemsWorkWithoutResorting() {
        val items = listOf(
            item("Zebra", typeId = "login", favorite = true, usedUnix = 100),
            item("apple", typeId = "card", favorite = true, usedUnix = 500),
            item("Beta", typeId = "login", hasPasskey = true, usedUnix = 300),
            item("Wifi", typeId = "wifi", usedUnix = 0),
            item("Note", typeId = "secure-note", usedUnix = 200),
            item("Delta", typeId = "login", usedUnix = 400),
            item("Gamma", typeId = "login", usedUnix = 600),
            item("Echo", typeId = "login", usedUnix = 50),
        )
        val index = buildVaultIndex(items, Locale.US)

        assertEquals(listOf("apple", "Beta", "Delta", "Echo", "Gamma", "Note", "Wifi", "Zebra"), index.all.map { it.title })
        assertEquals(listOf("apple", "Zebra"), index.favorites.map { it.title })
        assertEquals(listOf("Gamma", "apple", "Delta", "Beta"), index.recent.map { it.title })
        // Nothing stands twice above the list: the favorites have their own block.
        assertEquals(listOf("Gamma", "Delta", "Beta", "Note"), index.recentOthers.map { it.title })
        assertEquals(listOf("login", "card", FILTER_PASSKEYS, "secure-note", "wifi"), index.chips)
        assertEquals(items.size, index.byId.size)

        assertSame(index.all, filterItems(index.all, FILTER_ALL))
        assertEquals(listOf("Beta"), filterItems(index.all, FILTER_PASSKEYS).map { it.title })
        assertEquals(listOf("apple"), filterItems(index.all, "card").map { it.title })
        assertEquals(listOf("apple", "Zebra"), filterItems(index.all, FILTER_FAVORITES).map { it.title })
        assertEquals("a vault without folders offers none", emptyList<Pair<String, Int>>(), index.folders)
    }

    @Test
    fun aFolderShowsOnlyWhatIsInIt() {
        val items = listOf(
            item("Bank").copy(folder = "Money"),
            item("Mail"),
            item("Card").copy(folder = "Money"),
            item("Visa").copy(folder = "Travel"),
        )
        val index = buildVaultIndex(items, Locale.US)
        assertEquals(listOf("" to 1, "Money" to 2, "Travel" to 1), index.folders)
        assertEquals(listOf("Bank", "Card"), filterItems(index.all, folderFilter("Money")).map { it.title })
        assertEquals(listOf("Mail"), filterItems(index.all, folderFilter("")).map { it.title })
        // A folder may be called like a kind of item, or like a filter.
        assertEquals("card", filterFolder(folderFilter("card")))
        assertEquals(null, filterFolder(FILTER_PASSKEYS))
    }

    @Test
    fun oneSafetyFindingStandsAboveTheListTheMostUrgentFirst() {
        val nothing = SafetyView(
            score = 100.toUByte(), eligible = 5u, attention = 0u, reused = emptyList(), weak = emptyList(), expired = emptyList(),
            expiring = emptyList(), old = emptyList(), noCode = emptyList(), noPasskey = emptyList(),
        )
        assertEquals(null, safetyNote(nothing))
        assertEquals("these wait in Safety", null, safetyNote(nothing.copy(old = listOf("a"), noCode = listOf("b"), expiring = listOf("c"))))
        val weak = nothing.copy(weak = listOf("a"))
        assertEquals(SafetyNote(SafetyCheck.Weak, 1), safetyNote(weak))
        val reused = weak.copy(reused = listOf(listOf("a", "b"), listOf("c", "d", "e")))
        assertEquals(SafetyNote(SafetyCheck.Reused, 5), safetyNote(reused))
        assertEquals(SafetyNote(SafetyCheck.Expiring, 1, expired = true), safetyNote(reused.copy(expired = listOf("f"))))
    }

    @Test
    fun codeProgressAndPeriodBoundaryCalculations() {
        assertEquals(30, remainingSeconds(60_000L, 30))
        assertEquals(1.0f, codeProgress(60_000L, 30), 0.0001f)

        assertEquals(15, remainingSeconds(75_000L, 30))
        assertEquals(0.5f, codeProgress(75_000L, 30), 0.0001f)

        assertEquals(1, remainingSeconds(89_000L, 30))
        assertEquals(1, remainingSeconds(89_999L, 30))
        assertTrue(codeProgress(89_999L, 30) in 0.0f..0.001f)

        assertEquals(30, remainingSeconds(90_000L, 30))
        assertEquals(1.0f, codeProgress(90_000L, 30), 0.0001f)

        val row30 = CodeRowUi("1", "A", "A", 0, CodeUi("111 222", "333 444", 18, 30, false))
        val row60 = CodeRowUi("2", "B", "B", 1, CodeUi("555 666", "777 888", 48, 60, false))
        val row15 = CodeRowUi("3", "C", "C", 2, CodeUi("999 000", "123 456", 3, 15, false))
        assertEquals(0L, nextCodeBoundarySec(emptyList(), 72L))
        assertEquals(90L, nextCodeBoundarySec(listOf(row30), 72L))
        assertEquals(90L, nextCodeBoundarySec(listOf(row30, row60), 72L))
        assertEquals(75L, nextCodeBoundarySec(listOf(row30, row60, row15), 72L))
    }
}
