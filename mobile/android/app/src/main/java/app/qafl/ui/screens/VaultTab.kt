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

package app.qafl.ui.screens

import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.horizontalScroll
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.shadow
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import app.qafl.R
import app.qafl.core.ItemSummary
import app.qafl.ui.components.BarRow
import app.qafl.ui.components.Crest
import app.qafl.ui.components.DirectionalIcon
import app.qafl.ui.components.EmptyState
import app.qafl.ui.components.ItemRow
import app.qafl.ui.components.QIcon
import app.qafl.ui.components.QaflChip
import app.qafl.ui.components.QaflIcons
import app.qafl.ui.components.SearchField
import app.qafl.ui.components.SectionLabel
import app.qafl.ui.components.SquareIconButton
import app.qafl.ui.components.groupedRow
import app.qafl.ui.components.typeChip
import app.qafl.ui.theme.Qafl

/** A chip of the Vault tab: "all", "passkeys" or an item type id. */
const val FILTER_ALL = "all"
const val FILTER_PASSKEYS = "passkeys"

/** The "needs attention" card's numbers (only shown when something needs fixing). */
data class Attention(val total: Int, val reused: Int, val weak: Int, val other: Int)

data class VaultTabState(
    val vaultName: String,
    val itemCount: Int,
    val recent: List<ItemSummary>,
    val favorites: List<ItemSummary>,
    /** Every item, A to Z, for the "All items" section and the type chips. */
    val all: List<ItemSummary>,
    /** Chips to show after All, in order: type ids and [FILTER_PASSKEYS]. */
    val chips: List<String>,
    val filter: String = FILTER_ALL,
    val query: String = "",
    /** Search results, best first; null while the field is empty. */
    val results: List<ItemSummary>? = null,
    val attention: Attention? = null,
    /** "Showing the copy saved on this phone", etc. */
    val banner: String? = null,
    val canCreate: Boolean = false,
    val openKeyboard: Boolean = false,
    /** Pre-filtered items for [filter] when [filter] != [FILTER_ALL], computed outside composition. */
    val filtered: List<ItemSummary>? = null,
)

class VaultTabActions(
    val onQuery: (String) -> Unit,
    val onFilter: (String) -> Unit,
    val onOpen: (ItemSummary) -> Unit,
    val onLongPress: (ItemSummary) -> Unit,
    val onCopy: (ItemSummary) -> Unit,
    val onAttention: () -> Unit,
    val onSwitchVault: () -> Unit,
    val onLock: () -> Unit,
    val onNewItem: () -> Unit,
)

@Composable
fun VaultTab(state: VaultTabState, actions: VaultTabActions, bottomPadding: Dp) {
    val c = Qafl.colors
    val t = Qafl.type
    val focus = remember { FocusRequester() }
    val filteredItems = state.filtered ?: remember(state.all, state.filter) {
        if (state.filter == FILTER_ALL) {
            state.all
        } else {
            state.all.filter { if (state.filter == FILTER_PASSKEYS) it.hasPasskey else it.typeId == state.filter }
        }
    }
    LaunchedEffect(state.openKeyboard) {
        if (state.openKeyboard) runCatching { focus.requestFocus() }
    }
    Box(Modifier.fillMaxSize().background(c.screen)) {
        LazyColumn(
            Modifier.fillMaxSize().statusBarsPadding(),
            contentPadding = PaddingValues(start = 20.dp, end = 20.dp, top = 12.dp, bottom = bottomPadding + 96.dp),
        ) {
            item(key = "bar") {
                BarRow {
                    Row(
                        Modifier
                            .weight(1f)
                            .clip(RoundedCornerShape(12.dp))
                            .clickable(role = Role.Button, onClickLabel = stringResource(R.string.switch_vault), onClick = actions.onSwitchVault)
                            .heightIn(min = 48.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(10.dp),
                    ) {
                        Crest(36.dp)
                        Text(state.vaultName, style = t.screenTitle, color = c.text, maxLines = 1, modifier = Modifier.weight(1f, fill = false))
                        QIcon(QaflIcons.Down, c.textSecondary, size = 16.dp)
                    }
                    SquareIconButton(QaflIcons.Lock, stringResource(R.string.lock_vault), actions.onLock)
                }
                Spacer(Modifier.height(14.dp))
            }
            item(key = "search") {
                SearchField(
                    value = state.query,
                    onValueChange = actions.onQuery,
                    placeholder = pluralStringResource(R.plurals.search_items, state.itemCount, state.itemCount),
                    focusRequester = focus,
                )
                Spacer(Modifier.height(16.dp))
            }
            if (state.results == null) {
                item(key = "chips") {
                    Row(
                        Modifier.horizontalScroll(rememberScrollState()),
                        horizontalArrangement = Arrangement.spacedBy(8.dp),
                    ) {
                        QaflChip(stringResource(R.string.chip_all), state.filter == FILTER_ALL) { actions.onFilter(FILTER_ALL) }
                        for (chip in state.chips) {
                            val label = if (chip == FILTER_PASSKEYS) stringResource(R.string.chip_passkeys) else typeChip(chip)
                            QaflChip(label, state.filter == chip) { actions.onFilter(chip) }
                        }
                    }
                    Spacer(Modifier.height(16.dp))
                }
            }
            if (state.banner != null) {
                item(key = "banner") {
                    Row(
                        Modifier
                            .fillMaxWidth()
                            .clip(RoundedCornerShape(16.dp))
                            .background(c.tint)
                            .padding(horizontal = 16.dp, vertical = 12.dp),
                        horizontalArrangement = Arrangement.spacedBy(10.dp),
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        QIcon(QaflIcons.Info, c.tintText)
                        Text(state.banner, style = t.caption.copy(fontSize = 14.sp), color = c.text)
                    }
                    Spacer(Modifier.height(16.dp))
                }
            }
            when {
                state.results != null -> {
                    if (state.results.isEmpty()) {
                        item(key = "noresults") {
                            EmptyState(stringResource(R.string.search_no_results, state.query), stringResource(R.string.search_no_results_body))
                        }
                    } else {
                        sectionLabel(this, "results", state.results.size)
                        rows(this, "r", state.results, actions)
                    }
                }
                state.filter != FILTER_ALL -> {
                    if (filteredItems.isEmpty()) {
                        item(key = "emptyfilter") { EmptyState(stringResource(R.string.filter_empty), null) }
                    } else {
                        rows(this, "f", filteredItems, actions)
                    }
                }
                state.all.isEmpty() -> {
                    item(key = "emptyvault") {
                        EmptyState(stringResource(R.string.vault_empty_title), stringResource(R.string.vault_empty_body))
                    }
                }
                else -> {
                    val attention = state.attention
                    if (attention != null && attention.total > 0) {
                        item(key = "attention") {
                            AttentionCard(attention, actions.onAttention)
                            Spacer(Modifier.height(22.dp))
                        }
                    }
                    if (state.recent.isNotEmpty()) {
                        sectionLabel(this, "recent", null, R.string.recently_used)
                        rows(this, "rec", state.recent, actions)
                        item(key = "recent_gap") { Spacer(Modifier.height(22.dp)) }
                    }
                    if (state.favorites.isNotEmpty()) {
                        sectionLabel(this, "favs", null, R.string.favorites)
                        rows(this, "fav", state.favorites, actions)
                        item(key = "favs_gap") { Spacer(Modifier.height(22.dp)) }
                    }
                    sectionLabel(this, "all", null, R.string.all_items)
                    rows(this, "all", state.all, actions)
                }
            }
        }
        if (state.canCreate) {
            val label = stringResource(R.string.new_item)
            Box(
                Modifier
                    .align(Alignment.BottomEnd)
                    .padding(end = 20.dp, bottom = bottomPadding + 20.dp)
                    .shadow(12.dp, RoundedCornerShape(20.dp), ambientColor = c.shadow, spotColor = c.shadow)
                    .size(60.dp)
                    .clip(RoundedCornerShape(20.dp))
                    .background(c.accent)
                    .clickable(role = Role.Button, onClickLabel = label, onClick = actions.onNewItem)
                    .semantics { contentDescription = label },
                contentAlignment = Alignment.Center,
            ) {
                QIcon(QaflIcons.Plus, c.onAccent, size = 26.dp)
            }
        }
    }
}

private fun sectionLabel(
    scope: androidx.compose.foundation.lazy.LazyListScope,
    key: String,
    resultCount: Int?,
    label: Int = 0,
) {
    scope.item(key = "label_$key") {
        val text = if (resultCount != null) {
            pluralStringResource(R.plurals.search_results, resultCount, resultCount)
        } else {
            stringResource(label)
        }
        SectionLabel(text)
        Spacer(Modifier.height(8.dp))
    }
}

private fun rows(
    scope: androidx.compose.foundation.lazy.LazyListScope,
    prefix: String,
    list: List<ItemSummary>,
    actions: VaultTabActions,
) {
    scope.itemsIndexed(list, key = { _, item -> "$prefix:${item.id}" }) { index, item ->
        val c = Qafl.colors
        ItemRow(
            item = item,
            onOpen = { actions.onOpen(item) },
            onLongPress = { actions.onLongPress(item) },
            onCopy = { actions.onCopy(item) },
            showDivider = index > 0,
            modifier = Modifier.groupedRow(index == 0, index == list.lastIndex, c.card, c.hairline),
        )
    }
}

@Composable
private fun AttentionCard(attention: Attention, onClick: () -> Unit) {
    val c = Qafl.colors
    val t = Qafl.type
    val parts = buildList {
        if (attention.reused > 0) add(pluralStringResource(R.plurals.reused_count, attention.reused, attention.reused))
        if (attention.weak > 0) add(pluralStringResource(R.plurals.weak_count, attention.weak, attention.weak))
        if (attention.other > 0) add(pluralStringResource(R.plurals.other_count, attention.other, attention.other))
    }
    Row(
        Modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(18.dp))
            .background(c.attention)
            .clickable(role = Role.Button, onClick = onClick)
            .padding(horizontal = 14.dp, vertical = 13.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        Box(
            Modifier.size(38.dp).clip(RoundedCornerShape(12.dp)).background(c.card),
            contentAlignment = Alignment.Center,
        ) { QIcon(QaflIcons.ShieldWarn, c.attentionText) }
        Column(Modifier.weight(1f)) {
            Text(
                pluralStringResource(R.plurals.need_attention, attention.total, attention.total),
                style = t.bodyStrong.copy(fontSize = 15.sp, fontWeight = FontWeight.SemiBold),
                color = c.text,
            )
            if (parts.isNotEmpty()) Text(parts.joinToString(" · "), style = t.caption, color = c.textSecondary)
        }
        DirectionalIcon(QaflIcons.Chevron, c.textSecondary, size = 18.dp)
        Spacer(Modifier.width(2.dp))
    }
}
