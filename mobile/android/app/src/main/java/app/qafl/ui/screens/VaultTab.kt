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

import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.core.tween
import androidx.compose.animation.expandHorizontally
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.animation.shrinkHorizontally
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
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
import androidx.compose.foundation.lazy.LazyListScope
import androidx.compose.foundation.lazy.LazyListState
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.derivedStateOf
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.shadow
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.stateDescription
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.LayoutDirection
import app.qafl.R
import app.qafl.core.ItemSummary
import app.qafl.ui.components.CountdownRing
import app.qafl.ui.components.Crest
import app.qafl.ui.components.DirectionalIcon
import app.qafl.ui.components.ItemRow
import app.qafl.ui.components.QIcon
import app.qafl.ui.components.QaflButton
import app.qafl.ui.components.QaflIcons
import app.qafl.ui.components.SearchField
import app.qafl.ui.components.focusRing
import app.qafl.ui.components.groupedRow
import app.qafl.ui.components.typeChip
import app.qafl.ui.theme.Qafl
import app.qafl.ui.theme.motionDurationMs
import app.qafl.ui.vault.ListSection
import app.qafl.ui.vault.TopSection
import app.qafl.ui.vault.VaultLayout
import app.qafl.ui.vault.VaultSort
import kotlinx.coroutines.launch

/** A category of the Vault tab: "all", "passkeys" or an item type id. */
const val FILTER_ALL = "all"
const val FILTER_PASSKEYS = "passkeys"

/** The "needs attention" numbers of the Safety summary row. */
data class Attention(val total: Int, val reused: Int, val weak: Int, val other: Int)

/** The Safety summary at the top of the Vault tab: the score, or still checking. */
data class SafetySummary(val score: Int?, val attention: Int, val checking: Boolean)

data class VaultTabState(
    val vaultName: String,
    val itemCount: Int,
    val recent: List<ItemSummary>,
    val favorites: List<ItemSummary>,
    /** Every item, A to Z (locale-collated). */
    val all: List<ItemSummary>,
    /** Categories to offer after All, in order: type ids and [FILTER_PASSKEYS]. */
    val chips: List<String>,
    val filter: String = FILTER_ALL,
    val query: String = "",
    /** Search results, best first; null while the field is empty. */
    val results: List<ItemSummary>? = null,
    val attention: Attention? = null,
    /** "Showing the copy saved on this phone", etc. */
    val banner: String? = null,
    /** The banner asks for something: a tap on it calls [VaultTabActions.onBanner]. */
    val bannerOpens: Boolean = false,
    val canCreate: Boolean = false,
    val openKeyboard: Boolean = false,
    /** Items of [filter], in A–Z order, computed outside composition. */
    val filtered: List<ItemSummary>? = null,
    val safety: SafetySummary? = null,
    val layout: VaultLayout = VaultLayout(),
    val sort: VaultSort = VaultSort.Name,
    /** The full list for [filter] in [sort] order, split into headed sections. */
    val sections: List<ListSection> = emptyList(),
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
    val onChooseCategory: () -> Unit = {},
    val onChooseSort: () -> Unit = {},
    val onCustomise: () -> Unit = {},
    val onToggleSection: (TopSection) -> Unit = {},
    val onSeeAllRecent: () -> Unit = {},
    val onImport: () -> Unit = {},
    val onBanner: () -> Unit = {},
)

/**
 * The Vault tab (redesign spec §1.3 and §1.5, android-override.md, polish guide C): a large
 * title, the search pill, the sections the user chose (Safety summary, Favourites, Recently
 * used), then every item in headed cards. The title shrinks into a bar once the list scrolls.
 */
@Composable
fun VaultTab(
    state: VaultTabState,
    actions: VaultTabActions,
    bottomPadding: Dp,
    listState: LazyListState = rememberLazyListState(),
) {
    val c = Qafl.colors
    val m = Qafl.metrics
    val focus = remember { FocusRequester() }
    val scope = rememberCoroutineScope()
    LaunchedEffect(state.openKeyboard) {
        if (state.openKeyboard) runCatching { focus.requestFocus() }
    }
    val scrolled by remember { derivedStateOf { listState.firstVisibleItemIndex > 0 } }
    val scrolling by remember { derivedStateOf { listState.isScrollInProgress } }
    Box(Modifier.fillMaxSize().background(c.screen).testTag(VAULT_TAB_TAG)) {
        LazyColumn(
            Modifier.fillMaxSize().statusBarsPadding().testTag(VAULT_LIST_TAG),
            state = listState,
            contentPadding = PaddingValues(
                start = m.space16,
                end = m.space16,
                top = m.space8,
                bottom = bottomPadding + m.buttonHeight + m.space40,
            ),
        ) {
            item(key = "title", contentType = "title") { VaultTitle(state, actions) }
            item(key = "search", contentType = "search") {
                SearchField(
                    value = state.query,
                    onValueChange = actions.onQuery,
                    placeholder = pluralStringResource(R.plurals.search_items, state.itemCount, state.itemCount),
                    focusRequester = focus,
                )
                Spacer(Modifier.height(m.space16))
            }
            if (state.banner != null) {
                item(key = "banner", contentType = "banner") {
                    InfoBanner(state.banner, onClick = actions.onBanner.takeIf { state.bannerOpens })
                    Spacer(Modifier.height(m.space16))
                }
            }
            when {
                state.results != null -> searchResults(state, actions)
                state.all.isEmpty() -> item(key = "emptyvault", contentType = "empty") {
                    EmptyVaultCard(canCreate = state.canCreate, onNewItem = actions.onNewItem, onImport = actions.onImport)
                }
                else -> {
                    for (section in state.layout.visible) {
                        topSection(section, state, actions)
                    }
                    item(key = "listheader", contentType = "listheader") {
                        ListHeader(state, actions)
                    }
                    if (state.sections.isEmpty()) {
                        item(key = "emptyfilter", contentType = "empty") {
                            EmptyCard(QaflIcons.Layers, stringResource(R.string.filter_empty), null)
                        }
                    } else {
                        for (section in state.sections) listSection(section, actions)
                    }
                    if (state.itemCount < FEW_ITEMS) {
                        item(key = "importnudge", contentType = "nudge") { ImportNudge(actions.onImport) }
                    }
                }
            }
        }

        // The collapsed bar: the title at 22 sp with a hairline, once the list scrolls under it.
        val fade = motionDurationMs(m.motionToastMs, Qafl.reducedMotion)
        AnimatedVisibility(
            visible = scrolled,
            enter = fadeIn(tween(fade)),
            exit = fadeOut(tween(fade)),
            modifier = Modifier.align(Alignment.TopCenter),
        ) {
            Column(Modifier.fillMaxWidth().background(c.screen).statusBarsPadding()) {
                Text(
                    stringResource(R.string.tab_vault),
                    style = Qafl.type.screenTitle,
                    color = c.text,
                    modifier = Modifier.padding(horizontal = m.screenHorizontal, vertical = m.space12),
                )
                Box(Modifier.fillMaxWidth().height(m.borderThin).background(c.hairline))
            }
        }

        if (state.canCreate) {
            NewItemButton(
                expanded = !scrolling,
                onClick = actions.onNewItem,
                modifier = Modifier.align(Alignment.BottomEnd).padding(end = m.space16, bottom = bottomPadding + m.space16),
            )
        }
    }
}

@Composable
private fun VaultTitle(state: VaultTabState, actions: VaultTabActions) {
    val c = Qafl.colors
    val m = Qafl.metrics
    Row(
        Modifier.fillMaxWidth().padding(start = m.space4, top = m.space8, bottom = m.space16),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(m.space4),
    ) {
        Text(
            stringResource(R.string.tab_vault),
            style = Qafl.type.largeTitle,
            color = c.text,
            maxLines = 1,
            modifier = Modifier.weight(1f).semantics { heading() },
        )
        RoundButton(QaflIcons.Layers, stringResource(R.string.vault_customise), actions.onCustomise)
        RoundButton(QaflIcons.Lock, stringResource(R.string.lock_vault), actions.onLock)
        val switchLabel = stringResource(R.string.switch_vault) + " · " + state.vaultName
        Box(
            Modifier
                .size(m.minTouchTarget)
                .focusRing(m.radiusIconButton)
                .clip(RoundedCornerShape(m.radiusIconButton))
                .clickable(role = Role.Button, onClickLabel = switchLabel, onClick = actions.onSwitchVault)
                .semantics { contentDescription = switchLabel },
            contentAlignment = Alignment.Center,
        ) { Crest(m.softIcon) }
    }
}

/** A round 40 dp button on a 48 dp target (polish guide C, the Vault title's actions). */
@Composable
internal fun RoundButton(icon: ImageVector, description: String, onClick: () -> Unit) {
    val c = Qafl.colors
    val m = Qafl.metrics
    Box(
        Modifier
            .size(m.minTouchTarget)
            .focusRing(m.minTouchTarget / 2)
            .clip(CircleShape)
            .clickable(role = Role.Button, onClickLabel = description, onClick = onClick)
            .semantics { contentDescription = description },
        contentAlignment = Alignment.Center,
    ) {
        Box(
            Modifier.size(m.softIcon).clip(CircleShape).background(c.field),
            contentAlignment = Alignment.Center,
        ) { QIcon(icon, c.text) }
    }
}

@Composable
private fun InfoBanner(text: String, onClick: (() -> Unit)? = null) {
    val c = Qafl.colors
    val m = Qafl.metrics
    Row(
        Modifier
            .fillMaxWidth()
            .then(if (onClick != null) Modifier.focusRing(m.radiusInput) else Modifier)
            .clip(RoundedCornerShape(m.radiusInput))
            .background(c.tint)
            .then(if (onClick != null) Modifier.clickable(role = Role.Button, onClick = onClick) else Modifier)
            .padding(horizontal = m.space16, vertical = m.space12),
        horizontalArrangement = Arrangement.spacedBy(m.space10),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        QIcon(QaflIcons.Info, c.tintText)
        Text(text, style = Qafl.type.bodySmall, color = c.text)
    }
}

private fun LazyListScope.searchResults(state: VaultTabState, actions: VaultTabActions) {
    val results = state.results ?: return
    if (results.isEmpty()) {
        item(key = "noresults", contentType = "empty") {
            EmptyCard(QaflIcons.Search, stringResource(R.string.search_no_results, state.query), stringResource(R.string.search_no_results_body))
        }
        return
    }
    item(key = "label_results", contentType = "label") {
        SectionHeader(pluralStringResource(R.plurals.search_results, results.size, results.size))
    }
    rows("r", results, actions)
}

private fun LazyListScope.topSection(section: TopSection, state: VaultTabState, actions: VaultTabActions) {
    when (section) {
        TopSection.Safety -> {
            val summary = state.safety ?: return
            if (!summary.checking && summary.score == null) return
            item(key = "top_safety", contentType = "safety") {
                SafetySummaryCard(summary, actions.onAttention)
                Spacer(Modifier.height(Qafl.metrics.space16))
            }
        }
        TopSection.Favorites -> {
            if (state.favorites.isEmpty()) return
            collapsibleSection("fav", res(R.string.favorites), state.favorites, state.layout, TopSection.Favorites, actions)
        }
        TopSection.Recent -> {
            if (state.recent.isEmpty()) return
            collapsibleSection(
                "rec",
                res(R.string.recently_used),
                state.recent,
                state.layout,
                TopSection.Recent,
                actions,
                footer = { SeeAllLink(actions.onSeeAllRecent) },
            )
        }
    }
}

/** A string read when the lazy item composes (list builders themselves are not composable). */
private fun res(id: Int): (@Composable () -> String) = { stringResource(id) }

private fun LazyListScope.collapsibleSection(
    prefix: String,
    title: @Composable () -> String,
    items: List<ItemSummary>,
    layout: VaultLayout,
    section: TopSection,
    actions: VaultTabActions,
    footer: (@Composable () -> Unit)? = null,
) {
    val folded = section in layout.collapsed
    item(key = "head_$prefix", contentType = "collapsible") {
        CollapsibleHeader(title(), items.size, folded) { actions.onToggleSection(section) }
    }
    if (!folded) {
        rows(prefix, items, actions, lastIsCardEnd = footer == null)
        if (footer != null) {
            item(key = "foot_$prefix", contentType = "footer") {
                val c = Qafl.colors
                Box(Modifier.groupedRow(first = false, last = true, c.card, c.hairline)) { footer() }
            }
        }
    }
    item(key = "gap_$prefix", contentType = "gap") { Spacer(Modifier.height(Qafl.metrics.space20)) }
}

/** "Favourites · 9 ⌄": secondary semibold, with the count; a tap folds the card (polish guide A8). */
@Composable
private fun CollapsibleHeader(title: String, count: Int, folded: Boolean, onToggle: () -> Unit) {
    val c = Qafl.colors
    val m = Qafl.metrics
    val action = if (folded) stringResource(R.string.section_expand, title)
    else stringResource(R.string.section_collapse, title)
    Row(
        Modifier
            .fillMaxWidth()
            .heightIn(min = m.minTouchTarget)
            .focusRing(m.radiusIconButton)
            .clip(RoundedCornerShape(m.radiusIconButton))
            .clickable(role = Role.Button, onClickLabel = action, onClick = onToggle)
            .padding(horizontal = m.space4)
            .semantics(mergeDescendants = true) {
                heading()
                stateDescription = action
            },
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(m.space6),
    ) {
        Text("$title · $count", style = Qafl.type.label, color = c.textSecondary, modifier = Modifier.weight(1f))
        // Folded, the chevron points along the reading direction.
        val rtl = LocalLayoutDirection.current == LayoutDirection.Rtl
        QIcon(
            QaflIcons.Down,
            c.textSecondary,
            size = m.iconSmall,
            modifier = if (folded) Modifier.graphicsLayer { rotationZ = if (rtl) 90f else -90f } else Modifier,
        )
    }
}

/** "See all", a centred text link at the bottom of a card (polish guide A8). */
@Composable
private fun SeeAllLink(onClick: () -> Unit) {
    val m = Qafl.metrics
    Box(Modifier.fillMaxWidth().padding(vertical = m.space4), contentAlignment = Alignment.Center) {
        Text(
            stringResource(R.string.see_all),
            style = Qafl.type.bodySmallStrong,
            color = Qafl.colors.tintText,
            modifier = Modifier
                .focusRing(m.radiusIconButton)
                .clip(RoundedCornerShape(m.radiusIconButton))
                .clickable(role = Role.Button, onClick = onClick)
                .heightIn(min = m.minTouchTarget)
                .padding(horizontal = m.space16, vertical = m.space14),
        )
    }
}

/** "Safety 82 · Good", "17 items need attention", with a small score ring. */
@Composable
private fun SafetySummaryCard(summary: SafetySummary, onClick: () -> Unit) {
    val c = Qafl.colors
    val m = Qafl.metrics
    val t = Qafl.type
    val shape = RoundedCornerShape(m.radiusCard)
    Row(
        Modifier
            .fillMaxWidth()
            .focusRing(m.radiusCard)
            .clip(shape)
            .background(c.card)
            .border(m.borderThin, c.hairline, shape)
            .clickable(role = Role.Button, onClick = onClick)
            .padding(horizontal = m.space16, vertical = m.space14)
            .testTag(VAULT_SAFETY_TAG),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(m.space14),
    ) {
        val score = summary.score
        if (summary.checking || score == null) {
            CountdownRing(0f, c.accent, size = m.softIcon, stroke = m.space4)
            Column(Modifier.weight(1f)) {
                Text(stringResource(R.string.tab_safety), style = t.bodyStrong, color = c.text)
                Text(stringResource(R.string.safety_checking_row), style = t.caption, color = c.textSecondary)
            }
        } else {
            CountdownRing(score / 100f, if (summary.attention > 0) c.attentionText else c.accent, size = m.softIcon, stroke = m.space4)
            Column(Modifier.weight(1f)) {
                Text(
                    stringResource(R.string.safety_summary, score, scoreWord(score)),
                    style = t.bodyStrong,
                    color = c.text,
                )
                Text(
                    if (summary.attention > 0) {
                        pluralStringResource(R.plurals.need_attention, summary.attention, summary.attention)
                    } else {
                        stringResource(R.string.safety_summary_ok)
                    },
                    style = t.caption,
                    color = c.textSecondary,
                )
            }
        }
        DirectionalIcon(QaflIcons.Chevron, c.textSecondary, size = m.iconSmall)
    }
}

/** "All items ▾" and the sort pill above the full list. */
@Composable
private fun ListHeader(state: VaultTabState, actions: VaultTabActions) {
    val m = Qafl.metrics
    val category = when (state.filter) {
        FILTER_ALL -> stringResource(R.string.all_items)
        FILTER_PASSKEYS -> stringResource(R.string.chip_passkeys)
        else -> typeChip(state.filter)
    }
    Row(
        Modifier.fillMaxWidth().padding(bottom = m.space8),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(m.space8),
    ) {
        PillButton(category, QaflIcons.Down, actions.onChooseCategory, Modifier.testTag(VAULT_CATEGORY_TAG))
        Spacer(Modifier.weight(1f))
        PillButton(sortLabel(state.sort), QaflIcons.Layers, actions.onChooseSort, Modifier.testTag(VAULT_SORT_TAG), iconFirst = true)
    }
}

@Composable
fun sortLabel(sort: VaultSort): String = stringResource(
    when (sort) {
        VaultSort.Name -> R.string.sort_name
        VaultSort.RecentlyUsed -> R.string.sort_used
        VaultSort.RecentlyChanged -> R.string.sort_changed
    },
)

/** A filled pill button on the field colour (polish guide A6). */
@Composable
internal fun PillButton(
    text: String,
    icon: ImageVector,
    onClick: () -> Unit,
    modifier: Modifier = Modifier,
    iconFirst: Boolean = false,
) {
    val c = Qafl.colors
    val m = Qafl.metrics
    val shape = RoundedCornerShape(percent = 50)
    Row(
        modifier
            .heightIn(min = m.minTouchTarget)
            .focusRing(m.minTouchTarget / 2)
            .clip(shape)
            .clickable(role = Role.Button, onClick = onClick)
            .padding(vertical = m.space6),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Row(
            Modifier
                .clip(shape)
                .background(c.field)
                .heightIn(min = m.chipMinHeight)
                .padding(horizontal = m.space14),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(m.space6),
        ) {
            if (iconFirst) QIcon(icon, c.textSecondary, size = m.iconSmall)
            Text(text, style = Qafl.type.bodySmallStrong, color = c.text, maxLines = 1, overflow = TextOverflow.Ellipsis)
            if (!iconFirst) QIcon(icon, c.textSecondary, size = m.iconSmall)
        }
    }
}

private fun LazyListScope.listSection(section: ListSection, actions: VaultTabActions) {
    item(key = "label_${section.key}", contentType = "label") { SectionHeader(section.label) }
    rows(section.key, section.items, actions)
    item(key = "gap_${section.key}", contentType = "gap") { Spacer(Modifier.height(Qafl.metrics.space16)) }
}

/** A section label above a card: secondary text, semibold, 13 sp (polish guide C). */
@Composable
private fun SectionHeader(text: String) {
    val m = Qafl.metrics
    Text(
        text,
        style = Qafl.type.label,
        color = Qafl.colors.textSecondary,
        modifier = Modifier
            .padding(start = m.space4, end = m.space4, bottom = m.space8)
            .semantics { heading() },
    )
}

private fun LazyListScope.rows(
    prefix: String,
    list: List<ItemSummary>,
    actions: VaultTabActions,
    lastIsCardEnd: Boolean = true,
) {
    itemsIndexed(list, key = { _, item -> "$prefix:${item.id}" }, contentType = { _, _ -> "row" }) { index, item ->
        val c = Qafl.colors
        ItemRow(
            item = item,
            onOpen = { actions.onOpen(item) },
            onLongPress = { actions.onLongPress(item) },
            onCopy = { actions.onCopy(item) },
            showDivider = index > 0,
            modifier = Modifier.groupedRow(index == 0, lastIsCardEnd && index == list.lastIndex, c.card, c.hairline),
        )
    }
}

/** Empty: an icon, a one-line title, a one-line helper (polish guide A11). */
@Composable
internal fun EmptyCard(
    icon: ImageVector,
    title: String,
    body: String?,
    content: @Composable () -> Unit = {},
) {
    val c = Qafl.colors
    val m = Qafl.metrics
    val shape = RoundedCornerShape(m.radiusCard)
    Column(
        Modifier
            .fillMaxWidth()
            .clip(shape)
            .background(c.card)
            .border(m.borderThin, c.hairline, shape)
            .padding(horizontal = m.space24, vertical = m.space28),
        horizontalAlignment = Alignment.CenterHorizontally,
        verticalArrangement = Arrangement.spacedBy(m.space8),
    ) {
        Box(Modifier.size(m.tileSizeHero).clip(CircleShape).background(c.tint), contentAlignment = Alignment.Center) {
            QIcon(icon, c.tintText, size = m.iconBar)
        }
        Text(title, style = Qafl.type.bodyStrong, color = c.text, textAlign = TextAlign.Center, modifier = Modifier.padding(top = m.space4))
        if (body != null) Text(body, style = Qafl.type.caption, color = c.textSecondary, textAlign = TextAlign.Center)
        content()
    }
}

@Composable
private fun EmptyVaultCard(canCreate: Boolean, onNewItem: () -> Unit, onImport: () -> Unit) {
    val m = Qafl.metrics
    EmptyCard(
        QaflIcons.Vault,
        stringResource(R.string.vault_empty_title),
        stringResource(R.string.vault_empty_body),
    ) {
        Column(Modifier.fillMaxWidth().padding(top = m.space12), verticalArrangement = Arrangement.spacedBy(m.space10)) {
            if (canCreate) {
                QaflButton(stringResource(R.string.vault_empty_add), onNewItem, Modifier.fillMaxWidth(), icon = QaflIcons.Plus)
            }
            QaflButton(stringResource(R.string.vault_import), onImport, Modifier.fillMaxWidth(), primary = false)
        }
    }
}

@Composable
private fun ImportNudge(onImport: () -> Unit) {
    val c = Qafl.colors
    val m = Qafl.metrics
    val shape = RoundedCornerShape(m.radiusCard)
    Row(
        Modifier
            .fillMaxWidth()
            .padding(top = m.space8)
            .focusRing(m.radiusCard)
            .clip(shape)
            .background(c.card)
            .border(m.borderThin, c.hairline, shape)
            .clickable(role = Role.Button, onClick = onImport)
            .padding(horizontal = m.space16, vertical = m.space14),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(m.space14),
    ) {
        Box(Modifier.size(m.softIconCircle).clip(CircleShape).background(c.tint), contentAlignment = Alignment.Center) {
            QIcon(QaflIcons.Layers, c.tintText, size = m.iconSmall)
        }
        Column(Modifier.weight(1f)) {
            Text(stringResource(R.string.vault_import_nudge), style = Qafl.type.bodyStrong, color = c.text)
            Text(stringResource(R.string.vault_import_nudge_action), style = Qafl.type.caption, color = c.tintText)
        }
        DirectionalIcon(QaflIcons.Chevron, c.textSecondary, size = m.iconSmall)
    }
}

/** "+ New item": an extended button that shrinks to its icon while the list scrolls (spec §1.1). */
@Composable
private fun NewItemButton(expanded: Boolean, onClick: () -> Unit, modifier: Modifier = Modifier) {
    val c = Qafl.colors
    val m = Qafl.metrics
    val label = stringResource(R.string.new_item)
    val shape = RoundedCornerShape(m.radiusTileHero)
    val duration = motionDurationMs(m.motionCardMs, Qafl.reducedMotion)
    Row(
        modifier
            .shadow(m.toastElevation, shape, ambientColor = c.shadow, spotColor = c.shadow)
            .focusRing(m.radiusTileHero)
            .clip(shape)
            .background(c.accent)
            .clickable(role = Role.Button, onClickLabel = label, onClick = onClick)
            .heightIn(min = m.inputHeight)
            .padding(horizontal = m.space16)
            .semantics { contentDescription = label }
            .testTag(VAULT_NEW_ITEM_TAG),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        QIcon(QaflIcons.Plus, c.onAccent, size = m.iconBar)
        AnimatedVisibility(
            visible = expanded,
            enter = fadeIn(tween(duration)) + expandHorizontally(tween(duration)),
            exit = fadeOut(tween(duration)) + shrinkHorizontally(tween(duration)),
        ) {
            Row {
                Spacer(Modifier.width(m.space10))
                Text(label, style = Qafl.type.bodyStrong, color = c.onAccent, maxLines = 1)
                Spacer(Modifier.width(m.space4))
            }
        }
    }
}

private const val FEW_ITEMS = 5

const val VAULT_TAB_TAG = "vault-tab"
const val VAULT_LIST_TAG = "vault-list"
const val VAULT_SAFETY_TAG = "vault-safety"
const val VAULT_CATEGORY_TAG = "vault-category"
const val VAULT_SORT_TAG = "vault-sort"
const val VAULT_NEW_ITEM_TAG = "vault-new-item"

/**
 * The lazy index of the "All items" header in [state]'s list, mirroring [VaultTab]'s item
 * order, so "See all" can scroll straight to the full list.
 */
fun vaultListHeaderIndex(state: VaultTabState): Int {
    var index = 2 // title, search
    if (state.banner != null) index++
    if (state.results != null || state.all.isEmpty()) return index
    for (section in state.layout.visible) {
        index += when (section) {
            TopSection.Safety -> {
                val summary = state.safety
                if (summary == null || (!summary.checking && summary.score == null)) 0 else 1
            }
            TopSection.Favorites -> collapsibleCount(state.favorites.size, section in state.layout.collapsed, footer = false)
            TopSection.Recent -> collapsibleCount(state.recent.size, section in state.layout.collapsed, footer = true)
        }
    }
    return index
}

private fun collapsibleCount(items: Int, folded: Boolean, footer: Boolean): Int = when {
    items == 0 -> 0
    folded -> 2 // header, gap
    else -> 2 + items + if (footer) 1 else 0
}
