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
import java.text.SimpleDateFormat
import java.util.Date
import java.util.Locale
import java.util.TimeZone

/** How the Vault tab's full list is ordered (redesign spec §1.5). */
enum class VaultSort { Name, RecentlyUsed, RecentlyChanged }

/** The sections at the top of the Vault tab that the user can hide and reorder. */
enum class TopSection(val key: String) {
    Safety("safety"),
    Favorites("favorites"),
    Recent("recent"),
    ;

    companion object {
        fun fromKey(key: String): TopSection? = entries.firstOrNull { it.key == key }
    }
}

/**
 * Which top sections show, in which order, and which are folded. Saved as two short strings
 * (`"safety,favorites,-recent"`: a leading minus hides a section) so new sections can be
 * added later without a migration.
 */
data class VaultLayout(
    val order: List<TopSection> = TopSection.entries.toList(),
    val hidden: Set<TopSection> = emptySet(),
    val collapsed: Set<TopSection> = emptySet(),
) {
    val visible: List<TopSection> get() = order.filter { it !in hidden }

    fun encodeOrder(): String = order.joinToString(",") { (if (it in hidden) "-" else "") + it.key }

    fun encodeCollapsed(): String = collapsed.joinToString(",") { it.key }

    fun toggleCollapsed(section: TopSection): VaultLayout =
        copy(collapsed = if (section in collapsed) collapsed - section else collapsed + section)

    fun toggleHidden(section: TopSection): VaultLayout =
        copy(hidden = if (section in hidden) hidden - section else hidden + section)

    /** Moves [section] one place up (negative [by]) or down. */
    fun move(section: TopSection, by: Int): VaultLayout {
        val from = order.indexOf(section)
        if (from < 0) return this
        val to = (from + by).coerceIn(0, order.lastIndex)
        if (to == from) return this
        val list = order.toMutableList()
        list.removeAt(from)
        list.add(to, section)
        return copy(order = list)
    }

    companion object {
        fun decode(order: String?, collapsed: String?): VaultLayout {
            val seen = LinkedHashSet<TopSection>()
            val hidden = HashSet<TopSection>()
            order.orEmpty().split(',').map { it.trim() }.filter { it.isNotEmpty() }.forEach { raw ->
                val off = raw.startsWith("-")
                val section = TopSection.fromKey(raw.removePrefix("-")) ?: return@forEach
                if (seen.add(section) && off) hidden += section
            }
            // Sections added in a later version appear at the end, shown.
            TopSection.entries.forEach { seen.add(it) }
            val folded = collapsed.orEmpty().split(',').mapNotNull { TopSection.fromKey(it.trim()) }.toSet()
            return VaultLayout(seen.toList(), hidden, folded)
        }
    }
}

/** One group of the full list: everything at once by name (no [label]), a month for the date sorts. */
data class ListSection(val key: String, val label: String?, val items: List<ItemSummary>)

/**
 * The full list in [sort] order, in its groups. [byName] must already be in
 * locale-collated title order (the cached vault index); the date sorts reorder it.
 */
fun sectionedList(
    byName: List<ItemSummary>,
    sort: VaultSort,
    locale: Locale,
    timeZone: TimeZone = TimeZone.getDefault(),
    neverUsedLabel: String,
): List<ListSection> {
    if (byName.isEmpty()) return emptyList()
    return when (sort) {
        // Every tile already shows its letter, so the names run on in one block.
        VaultSort.Name -> listOf(ListSection("all", null, byName))
        VaultSort.RecentlyUsed -> {
            val used = byName.filter { it.usedUnix > 0 }.sortedByDescending { it.usedUnix }
            val never = byName.filter { it.usedUnix <= 0 }
            monthSections(used, locale, timeZone) { it.usedUnix } +
                if (never.isEmpty()) emptyList() else listOf(ListSection("never", neverUsedLabel, never))
        }
        VaultSort.RecentlyChanged ->
            monthSections(byName.sortedByDescending { it.modifiedUnix }, locale, timeZone) { it.modifiedUnix }
    }
}

private fun monthSections(
    items: List<ItemSummary>,
    locale: Locale,
    timeZone: TimeZone,
    time: (ItemSummary) -> Long,
): List<ListSection> {
    if (items.isEmpty()) return emptyList()
    // Western digits in every language, like the rest of the app ("ديسمبر 2026").
    val latin = Locale.Builder().setLocale(locale).setUnicodeLocaleKeyword("nu", "latn").build()
    val keyFormat = SimpleDateFormat("yyyy-MM", Locale.ROOT).apply { this.timeZone = timeZone }
    val labelFormat = SimpleDateFormat("LLLL yyyy", latin).apply { this.timeZone = timeZone }
    return groupConsecutive(items) { keyFormat.format(Date(time(it) * 1000)) }.map { (key, group) ->
        ListSection("month:$key", labelFormat.format(Date(time(group.first()) * 1000)), group)
    }
}

private inline fun <K> groupConsecutive(items: List<ItemSummary>, key: (ItemSummary) -> K): List<Pair<K, List<ItemSummary>>> {
    val out = ArrayList<Pair<K, List<ItemSummary>>>()
    var currentKey: K? = null
    var current = ArrayList<ItemSummary>()
    for (item in items) {
        val k = key(item)
        if (current.isNotEmpty() && k != currentKey) {
            @Suppress("UNCHECKED_CAST")
            out += (currentKey as K) to current
            current = ArrayList()
        }
        currentKey = k
        current += item
    }
    @Suppress("UNCHECKED_CAST")
    if (current.isNotEmpty()) out += (currentKey as K) to current
    return out
}
