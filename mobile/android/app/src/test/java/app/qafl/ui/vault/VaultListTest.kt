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

package app.qafl.ui.vault

import app.qafl.core.ItemSummary
import app.qafl.ui.sortItemsByTitle
import java.util.Locale
import java.util.TimeZone
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

class VaultListTest {
    private var n = 0

    private fun item(title: String, used: Long = 0, modified: Long = 0) = ItemSummary(
        id = "00000000-0000-4000-8000-%012d".format(++n),
        title = title,
        subtitle = "",
        subtitleIsLtr = true,
        host = null,
        typeId = "login",
        tileLetter = title.take(1),
        tileHue = 0u,
        favorite = false,
        hasCode = false,
        hasPasskey = false,
        copyKey = "Password",
        folder = "",
        tags = emptyList(),
        modifiedUnix = modified,
        usedUnix = used,
    )

    private val utc = TimeZone.getTimeZone("UTC")

    @Test
    fun nameSortGroupsByFirstLetterWithAccentsFolded() {
        val items = sortItemsByTitle(listOf(item("Éclair"), item("apple"), item("Amazon"), item("bank"), item("42 club")), Locale.ENGLISH)
        val sections = sectionedList(items, VaultSort.Name, Locale.ENGLISH, utc, neverUsedLabel = "Not used yet")
        assertEquals(listOf("#", "A", "B", "E"), sections.map { it.label })
        assertEquals(listOf("Amazon", "apple"), sections[1].items.map { it.title })
    }

    @Test
    fun aLetterNeverGetsTwoSectionsEvenWhenItsTitlesAreApart() {
        val sections = sectionedList(
            listOf(item("1Password export"), item("Apple"), item("2FA backup"), item("apricot")),
            VaultSort.Name, Locale.ENGLISH, neverUsedLabel = "Never",
        )
        assertEquals(listOf("#", "A"), sections.map { it.label })
        assertEquals(sections.size, sections.map { it.key }.toSet().size)
        assertEquals(listOf("1Password export", "2FA backup"), sections[0].items.map { it.title })
    }

    @Test
    fun arabicTitlesFileHamzaFormsUnderAlif() {
        val items = sortItemsByTitle(listOf(item("أمازون"), item("البنك"), item("إيميل"), item("بريد")), Locale.forLanguageTag("ar"))
        val sections = sectionedList(items, VaultSort.Name, Locale.forLanguageTag("ar"), utc, neverUsedLabel = "لم يُستخدم بعد")
        assertEquals("ا", sections.first().label)
        assertEquals(3, sections.first().items.size)
        assertEquals("ب", sections.last().label)
    }

    @Test
    fun recentlyUsedSortsNewestFirstWithMonthHeadersAndNeverUsedLast() {
        val dec = 1_796_000_000L // 30 November 2026, UTC
        val items = listOf(item("A", used = dec), item("B", used = 0), item("C", used = dec - 86_400L * 60), item("D", used = dec + 3_600))
        val sections = sectionedList(items, VaultSort.RecentlyUsed, Locale.ENGLISH, utc, neverUsedLabel = "Not used yet")
        assertEquals(listOf("D", "A"), sections.first().items.map { it.title })
        assertEquals("Not used yet", sections.last().label)
        assertEquals(listOf("B"), sections.last().items.map { it.title })
        assertTrue(sections.first().label.endsWith("2026"))
    }

    @Test
    fun monthHeadersUseWesternDigitsInArabic() {
        val sections = sectionedList(
            listOf(item("A", modified = 1_796_000_000L)),
            VaultSort.RecentlyChanged,
            Locale.forLanguageTag("ar-EG"),
            utc,
            neverUsedLabel = "",
        )
        assertTrue(sections.single().label, sections.single().label.contains("2026"))
    }

    @Test
    fun layoutRoundTripsAndKeepsSectionsAddedLater() {
        val layout = VaultLayout.decode("recent,-safety", "favorites")
        assertEquals(listOf(TopSection.Recent, TopSection.Safety, TopSection.Favorites), layout.order)
        assertEquals(setOf(TopSection.Safety), layout.hidden)
        assertEquals(listOf(TopSection.Recent, TopSection.Favorites), layout.visible)
        assertEquals(setOf(TopSection.Favorites), layout.collapsed)
        val again = VaultLayout.decode(layout.encodeOrder(), layout.encodeCollapsed())
        assertEquals(layout, again)
        assertEquals(listOf(TopSection.Safety, TopSection.Recent, TopSection.Favorites), layout.move(TopSection.Safety, -1).order)
        assertEquals(VaultLayout(), VaultLayout.decode("", ""))
        assertEquals(VaultLayout(), VaultLayout.decode("nonsense,,", null))
    }

    @Test
    fun letterKeyHandlesBlankAndSymbols() {
        assertEquals("#", letterKey(""))
        assertEquals("#", letterKey("   "))
        assertEquals("#", letterKey("(work)"[0].toString()))
        assertEquals("W", letterKey("(work)"))
        assertEquals("ه", letterKey("ةabc"))
    }
}
