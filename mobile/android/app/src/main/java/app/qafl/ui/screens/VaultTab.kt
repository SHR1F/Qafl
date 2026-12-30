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
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawWithCache
import androidx.compose.ui.draw.shadow
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.platform.LocalDensity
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
import app.qafl.ui.components.ItemRow
import app.qafl.ui.components.LiveLogo
import app.qafl.ui.components.LogoIsland
import app.qafl.ui.components.NoteTone
import app.qafl.ui.components.QIcon
import app.qafl.ui.components.QaflButton
import app.qafl.ui.components.QaflIcons
import app.qafl.ui.components.QaflNote
import app.qafl.ui.components.STACK_FONT
import app.qafl.ui.components.boltShape
import app.qafl.ui.components.focusRing
import app.qafl.ui.components.groupedRow
import app.qafl.ui.components.lattice
import app.qafl.ui.components.typeChip
import app.qafl.ui.theme.Qafl
import app.qafl.ui.vault.ListSection
import app.qafl.ui.vault.TopSection
import app.qafl.ui.vault.VaultLayout

/** What the vault list shows: "all", "favorites", "passkeys", an item type id, or a folder ([folderFilter]). */
const val FILTER_ALL = "all"
const val FILTER_FAVORITES = "favorites"
const val FILTER_PASSKEYS = "passkeys"
private const val FILTER_FOLDER = "folder:"

/** The filter for the items of one folder; an empty name is the vault's top level. */
fun folderFilter(name: String): String = FILTER_FOLDER + name

/** The folder a filter shows, or null when it is no folder. */
fun filterFolder(filter: String): String? = if (filter.startsWith(FILTER_FOLDER)) filter.removePrefix(FILTER_FOLDER) else null

/** The one Safety finding worth a line above the list, and how many items it is about. */
data class SafetyNote(val check: SafetyCheck, val count: Int, val expired: Boolean = false)

/** Something the vault has to say about itself. */
enum class VaultNotice { OfflineCopy, SavedOnPhone, OldEdits }

data class VaultTabState(
    val vaultName: String,
    val itemCount: Int,
    val recent: List<ItemSummary>,
    val favorites: List<ItemSummary>,
    /** Every item, A to Z (locale-collated). */
    val all: List<ItemSummary>,
    val filter: String = FILTER_ALL,
    val notice: VaultNotice? = null,
    /** Where the vault's file lives, for [notice]. */
    val place: String = "",
    val safety: SafetyNote? = null,
    /** Items whose new password was used on the site and not confirmed yet. */
    val changing: List<ItemSummary> = emptyList(),
    val layout: VaultLayout = VaultLayout(),
    /** The full list for [filter] in the chosen order. */
    val sections: List<ListSection> = emptyList(),
)

class VaultTabActions(
    val onOpen: (ItemSummary) -> Unit,
    val onLongPress: (ItemSummary) -> Unit,
    val onCopy: (ItemSummary) -> Unit,
    val onSearch: () -> Unit,
    val onNewItem: () -> Unit,
    val onLock: () -> Unit,
    val onSwitchVault: () -> Unit,
    /** The "Show and sort" sheet. */
    val onShow: () -> Unit,
    val onShowAll: () -> Unit = {},
    val onSafety: () -> Unit = {},
    val onFinishChange: (ItemSummary) -> Unit = {},
    val onNotice: () -> Unit = {},
    val onToggleSection: (TopSection) -> Unit = {},
    val onImport: () -> Unit = {},
)

/**
 * The Vault tab (MOBILE.md §5.2): the logo and the vault's name at the top, what needs you, what
 * you use most, then everything. Search and the + button wait under the thumb.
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
    Column(Modifier.fillMaxSize().background(c.screen).testTag(VAULT_TAB_TAG)) {
        VaultHeader(state, actions)
        if (state.all.isEmpty()) {
            EmptyVault(state, actions, Modifier.weight(1f))
        } else {
            Box(Modifier.weight(1f)) {
                LazyColumn(
                    Modifier.fillMaxSize().testTag(VAULT_LIST_TAG),
                    state = listState,
                    contentPadding = PaddingValues(
                        start = m.space14,
                        end = m.space14,
                        bottom = bottomPadding + m.dockHeight + m.space28,
                    ),
                ) {
                    vaultList(state, actions)
                }
                Dock(
                    text = pluralStringResource(R.plurals.search_items, state.itemCount, state.itemCount),
                    onSearch = actions.onSearch,
                    onNewItem = actions.onNewItem,
                    modifier = Modifier.align(Alignment.BottomCenter).padding(bottom = bottomPadding),
                )
            }
        }
    }
}

private fun LazyListScope.vaultList(state: VaultTabState, actions: VaultTabActions) {
    val whole = state.filter == FILTER_ALL
    // Always here and never without height (a list doesn't count an item that has none), so that a
    // note that comes later pushes the list down instead of hiding above it.
    item(key = "notes", contentType = "notes") { Box(Modifier.heightIn(min = Qafl.metrics.space2)) { Notes(state, actions) } }
    if (whole) {
        for (section in state.layout.visible) {
            when (section) {
                TopSection.Safety -> Unit // one of the notes
                TopSection.Favorites -> topSection("fav", R.string.favorites, state.favorites, state.layout, section, actions)
                TopSection.Recent -> topSection("rec", R.string.recently_used, state.recent, state.layout, section, actions)
            }
        }
    } else {
        item(key = "filter", contentType = "filter") { FilterHeader(state.filter, state.sections.sumOf { it.items.size }, actions.onShowAll) }
    }
    state.sections.forEachIndexed { i, section ->
        val label = section.label
        // By name there is one block; it needs its title only under the shorter ones.
        if (label != null || (whole && hasTopSections(state))) {
            item(key = "label_${section.key}", contentType = "label") { SectionTitle(label ?: stringResource(R.string.show_everything)) }
        } else if (i > 0) {
            item(key = "gap_${section.key}", contentType = "gap") { Spacer(Modifier.height(Qafl.metrics.space12)) }
        }
        itemRows(section.key, section.items, actions.onOpen, actions.onLongPress, actions.onCopy)
    }
    if (state.sections.isEmpty()) {
        item(key = "emptyfilter", contentType = "empty") { EmptyCard(stringResource(R.string.filter_empty), null) }
    }
    if (whole && state.itemCount < FEW_ITEMS) {
        item(key = "import", contentType = "nudge") {
            QaflNote(
                QaflIcons.Download,
                stringResource(R.string.vault_import_nudge),
                stringResource(R.string.vault_import_nudge_action),
                Modifier.padding(top = Qafl.metrics.space14),
                tone = NoteTone.Plain,
                onClick = actions.onImport,
            )
        }
    }
}

private fun hasTopSections(state: VaultTabState): Boolean = state.layout.visible.any {
    (it == TopSection.Favorites && state.favorites.isNotEmpty()) || (it == TopSection.Recent && state.recent.isNotEmpty())
}

/** The logo that locks, the vault's name that switches, and the button for what the list shows. */
@Composable
private fun VaultHeader(state: VaultTabState, actions: VaultTabActions) {
    val c = Qafl.colors
    val m = Qafl.metrics
    Row(
        Modifier.fillMaxWidth().statusBarsPadding().padding(start = m.space8, end = m.space8, top = m.space4, bottom = m.space8),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        LogoIsland(stringResource(R.string.lock_vault), actions.onLock, Modifier.weight(1f)) {
            val switchLabel = stringResource(R.string.switch_vault)
            Row(
                Modifier
                    .focusRing(m.radiusIconButton)
                    .clip(RoundedCornerShape(m.radiusIconButton))
                    .clickable(role = Role.Button, onClickLabel = switchLabel, onClick = actions.onSwitchVault)
                    .heightIn(min = m.minTouchTarget)
                    .padding(horizontal = m.space8, vertical = m.space4)
                    .testTag(VAULT_NAME_TAG),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(m.space6),
            ) {
                Text(
                    state.vaultName,
                    style = Qafl.type.screenTitle,
                    color = c.text,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                    modifier = Modifier.weight(1f, fill = false).semantics { heading() },
                )
                QIcon(QaflIcons.Down, c.textSecondary, size = m.iconSmall)
            }
        }
        if (state.all.isNotEmpty()) {
            val filtered = state.filter != FILTER_ALL
            val label = stringResource(R.string.vault_show)
            val showing = if (filtered) stringResource(R.string.filter_showing, filterName(state.filter)) else null
            Box(
                Modifier
                    .size(m.minTouchTarget)
                    .focusRing(CircleShape)
                    .clip(CircleShape)
                    .background(if (filtered) c.tint else Color.Transparent)
                    .clickable(role = Role.Button, onClickLabel = label, onClick = actions.onShow)
                    .semantics {
                        contentDescription = label
                        if (showing != null) stateDescription = showing
                    }
                    .testTag(VAULT_SHOW_TAG),
                contentAlignment = Alignment.Center,
            ) { QIcon(QaflIcons.Tune, if (filtered) c.tintText else c.text, size = m.iconNav) }
        }
    }
}

/** "Cards", "Passkeys", a folder's own name: what the list shows now. */
@Composable
fun filterName(filter: String): String {
    val folder = filterFolder(filter)
    return when {
        folder != null -> folder.ifEmpty { stringResource(R.string.folder_top) }
        filter == FILTER_ALL -> stringResource(R.string.show_everything)
        filter == FILTER_FAVORITES -> stringResource(R.string.favorites)
        filter == FILTER_PASSKEYS -> stringResource(R.string.chip_passkeys)
        else -> typeChip(filter)
    }
}

@Composable
private fun Notes(state: VaultTabState, actions: VaultTabActions) {
    val m = Qafl.metrics
    // One thing at a time: a change that waits for an answer comes before the next one to make.
    val safety = state.safety?.takeIf { state.changing.isEmpty() && state.filter == FILTER_ALL && TopSection.Safety in state.layout.visible }
    if (state.notice == null && safety == null && state.changing.isEmpty()) return
    Column(Modifier.padding(bottom = m.space4), verticalArrangement = Arrangement.spacedBy(m.space8)) {
        for (item in state.changing) ChangingNote(item) { actions.onFinishChange(item) }
        when (state.notice) {
            VaultNotice.OfflineCopy -> QaflNote(
                QaflIcons.Cloud,
                stringResource(R.string.offline_title),
                stringResource(R.string.offline_body, state.place),
                tone = NoteTone.Plain,
            )
            VaultNotice.SavedOnPhone -> QaflNote(
                QaflIcons.Cloud,
                stringResource(R.string.waiting_title),
                stringResource(R.string.waiting_body, state.place),
                tone = NoteTone.Plain,
            )
            VaultNotice.OldEdits -> QaflNote(
                QaflIcons.ShieldWarn,
                stringResource(R.string.old_edits_note_title),
                stringResource(R.string.old_edits_note_body),
                tone = NoteTone.Attention,
                onClick = actions.onNotice,
            )
            null -> Unit
        }
        if (safety != null) {
            val (title, body) = when {
                safety.expired -> R.plurals.note_expired to R.string.note_expired_body
                safety.check == SafetyCheck.Reused -> R.plurals.note_reused to R.string.note_reused_body
                else -> R.plurals.note_weak to R.string.note_weak_body
            }
            QaflNote(
                QaflIcons.ShieldWarn,
                pluralStringResource(title, safety.count, safety.count),
                stringResource(body),
                Modifier.testTag(VAULT_SAFETY_TAG),
                tone = NoteTone.Attention,
                onClick = actions.onSafety,
            )
        }
    }
}

private fun LazyListScope.topSection(
    prefix: String,
    title: Int,
    items: List<ItemSummary>,
    layout: VaultLayout,
    section: TopSection,
    actions: VaultTabActions,
) {
    if (items.isEmpty()) return
    val folded = section in layout.collapsed
    item(key = "head_$prefix", contentType = "head") {
        FoldingTitle(stringResource(title), items.size, folded) { actions.onToggleSection(section) }
    }
    if (!folded) itemRows(prefix, items, actions.onOpen, actions.onLongPress, actions.onCopy)
}

/** "Favorites ⌄": a tap folds the block under it; folded, it says how many are in it. */
@Composable
private fun FoldingTitle(title: String, count: Int, folded: Boolean, onToggle: () -> Unit) {
    val c = Qafl.colors
    val m = Qafl.metrics
    val action = stringResource(if (folded) R.string.section_expand else R.string.section_collapse, title)
    Row(
        Modifier
            .focusRing(m.radiusIconButton)
            .clip(RoundedCornerShape(m.radiusIconButton))
            .clickable(role = Role.Button, onClickLabel = action, onClick = onToggle)
            .heightIn(min = m.minTouchTarget)
            .padding(horizontal = m.space6)
            .semantics(mergeDescendants = true) {
                heading()
                stateDescription = action
            },
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(m.space6),
    ) {
        Text(if (folded) "$title · $count" else title, style = Qafl.type.label, color = c.textSecondary)
        // Folded, the arrow points along the reading direction.
        val rtl = LocalLayoutDirection.current == LayoutDirection.Rtl
        QIcon(
            QaflIcons.Down,
            c.textSecondary,
            size = m.space14,
            modifier = if (folded) Modifier.graphicsLayer { rotationZ = if (rtl) 90f else -90f } else Modifier,
        )
    }
}

/** The name over a block of rows. */
@Composable
internal fun SectionTitle(text: String) {
    val m = Qafl.metrics
    Text(
        text,
        style = Qafl.type.label,
        color = Qafl.colors.textSecondary,
        modifier = Modifier
            .padding(start = m.space6, end = m.space6, top = m.space16, bottom = m.space12)
            .semantics { heading() },
    )
}

/** "Cards · 3" and the way back to everything. */
@Composable
private fun FilterHeader(filter: String, count: Int, onShowAll: () -> Unit) {
    val c = Qafl.colors
    val m = Qafl.metrics
    Row(
        Modifier.fillMaxWidth().padding(start = m.space6, bottom = m.space4),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(m.space8),
    ) {
        Text(
            "${filterName(filter)} · $count",
            style = Qafl.type.label,
            color = c.textSecondary,
            modifier = Modifier.weight(1f).semantics { heading() },
        )
        Row(
            Modifier
                .focusRing(m.radiusIconButton)
                .clip(RoundedCornerShape(m.radiusIconButton))
                .clickable(role = Role.Button, onClick = onShowAll)
                .heightIn(min = m.minTouchTarget)
                .padding(horizontal = m.space10),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(m.space6),
        ) {
            Text(stringResource(R.string.filter_clear), style = Qafl.type.bodySmallStrong, color = c.tintText)
            QIcon(QaflIcons.Close, c.tintText, size = m.space14)
        }
    }
}

/**
 * A lazy key for every row: its id, and a number after it where a vault repeats one. Two rows with
 * the same key would stop the app, and such a vault could not be opened at all.
 */
internal fun rowKeys(ids: List<String>): List<String> {
    val seen = HashMap<String, Int>(ids.size * 2)
    return ids.map { id ->
        val before = seen[id] ?: 0
        seen[id] = before + 1
        if (before == 0) id else "$id#$before"
    }
}

/** One block of item rows; every row is its own lazy item, so a long list stays quick. */
internal fun LazyListScope.itemRows(
    prefix: String,
    list: List<ItemSummary>,
    onOpen: (ItemSummary) -> Unit,
    onLongPress: (ItemSummary) -> Unit,
    onCopy: (ItemSummary) -> Unit,
) {
    val keys = rowKeys(list.map { it.id })
    itemsIndexed(list, key = { i, _ -> "$prefix:${keys[i]}" }, contentType = { _, _ -> "row" }) { index, item ->
        ItemRow(
            item = item,
            onOpen = { onOpen(item) },
            onLongPress = { onLongPress(item) },
            onCopy = { onCopy(item) },
            modifier = Modifier.groupedRow(index == 0, index == list.lastIndex, Qafl.colors.card),
        )
    }
}

/** Search and the + button at the bottom, where the thumb is. The list fades out behind them. */
@Composable
private fun Dock(text: String, onSearch: () -> Unit, onNewItem: () -> Unit, modifier: Modifier = Modifier) {
    val c = Qafl.colors
    val m = Qafl.metrics
    Row(
        modifier
            .fillMaxWidth()
            .drawWithCache {
                val fade = Brush.verticalGradient(0f to c.screen.copy(alpha = 0f), DOCK_FADE to c.screen, 1f to c.screen)
                onDrawBehind { drawRect(fade) }
            }
            .padding(start = m.space14, end = m.space14, top = m.space20, bottom = m.space8),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(m.space10),
    ) {
        val pill = RoundedCornerShape(m.radiusDock)
        Row(
            Modifier
                .weight(1f)
                .shadow(m.dockElevation, pill, ambientColor = c.shadow, spotColor = c.shadow)
                .focusRing(pill)
                .clip(pill)
                .background(c.card)
                .border(m.borderThin, c.hairline, pill)
                .clickable(role = Role.Button, onClick = onSearch)
                .heightIn(min = m.dockHeight)
                .padding(horizontal = m.space18, vertical = m.space8)
                .testTag(VAULT_SEARCH_TAG),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(m.space12),
        ) {
            QIcon(QaflIcons.Search, c.textSecondary, size = m.iconNav)
            // Large text has no room for the number; TalkBack still reads all of it.
            val short = LocalDensity.current.fontScale >= STACK_FONT
            Text(
                if (short) stringResource(R.string.shortcut_search) else text,
                style = Qafl.type.body,
                color = c.textSecondary,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
                modifier = if (short) Modifier.semantics { contentDescription = text } else Modifier,
            )
        }
        val label = stringResource(R.string.new_item)
        val bolt = boltShape(m.radiusInput)
        Box(
            Modifier
                .shadow(m.dockElevation, bolt, ambientColor = c.shadow, spotColor = c.shadow)
                .focusRing(bolt)
                .clip(bolt)
                .background(c.accent)
                .clickable(role = Role.Button, onClickLabel = label, onClick = onNewItem)
                .size(width = m.dockButtonWidth, height = m.dockHeight)
                .semantics { contentDescription = label }
                .testTag(VAULT_NEW_ITEM_TAG),
            contentAlignment = Alignment.Center,
        ) { QIcon(QaflIcons.Plus, c.onAccent, size = m.space26) }
    }
}

/** An empty block: one plain sentence, and what can be done about it. */
@Composable
internal fun EmptyCard(title: String, body: String?, content: @Composable () -> Unit = {}) {
    val c = Qafl.colors
    val m = Qafl.metrics
    Column(
        Modifier.fillMaxWidth().padding(horizontal = m.space24, vertical = m.space40),
        horizontalAlignment = Alignment.CenterHorizontally,
        verticalArrangement = Arrangement.spacedBy(m.space8),
    ) {
        Text(title, style = Qafl.type.sheetTitle, color = c.text, textAlign = TextAlign.Center, modifier = Modifier.semantics { heading() })
        if (body != null) Text(body, style = Qafl.type.subtitle, color = c.textSecondary, textAlign = TextAlign.Center)
        content()
    }
}

/** A vault with nothing in it yet: the lock on its lattice, and the two ways to fill it. */
@Composable
private fun EmptyVault(state: VaultTabState, actions: VaultTabActions, modifier: Modifier = Modifier) {
    val c = Qafl.colors
    val m = Qafl.metrics
    Column(
        modifier.fillMaxWidth().verticalScroll(rememberScrollState()).padding(horizontal = m.space14),
        horizontalAlignment = Alignment.CenterHorizontally,
    ) {
        Notes(state, actions)
        Box(Modifier.fillMaxWidth().lattice(c.lattice).padding(top = m.space68, bottom = m.space32), contentAlignment = Alignment.Center) {
            LiveLogo(m.doorMarkCreate)
        }
        Column(
            Modifier.fillMaxWidth().padding(horizontal = m.space16),
            horizontalAlignment = Alignment.CenterHorizontally,
            verticalArrangement = Arrangement.spacedBy(m.space8),
        ) {
            Text(
                stringResource(R.string.vault_empty_title),
                style = Qafl.type.hero,
                color = c.text,
                textAlign = TextAlign.Center,
                modifier = Modifier.semantics { heading() },
            )
            Text(stringResource(R.string.vault_empty_body), style = Qafl.type.body, color = c.textSecondary, textAlign = TextAlign.Center)
            QaflButton(stringResource(R.string.vault_import), actions.onImport, Modifier.fillMaxWidth().padding(top = m.space16), icon = QaflIcons.Download)
            QaflButton(
                stringResource(R.string.vault_empty_add),
                actions.onNewItem,
                Modifier.fillMaxWidth().padding(bottom = m.space24).testTag(VAULT_NEW_ITEM_TAG),
                icon = QaflIcons.Plus,
                primary = false,
            )
        }
    }
}

private const val FEW_ITEMS = 5

/** Where the list has faded out behind the dock, as a share of the dock's height. */
private const val DOCK_FADE = 0.34f

const val VAULT_TAB_TAG = "vault-tab"
const val VAULT_LIST_TAG = "vault-list"
const val VAULT_NAME_TAG = "vault-name"
const val VAULT_SAFETY_TAG = "vault-safety"
const val VAULT_SHOW_TAG = "vault-show"
const val VAULT_SEARCH_TAG = "vault-search"
const val VAULT_NEW_ITEM_TAG = "vault-new-item"
