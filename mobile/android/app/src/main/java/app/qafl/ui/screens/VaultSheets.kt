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

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.lazy.LazyListScope
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.selection.toggleable
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import app.qafl.R
import app.qafl.ui.components.ChoiceMark
import app.qafl.ui.components.ChoiceTile
import app.qafl.ui.components.GroupCard
import app.qafl.ui.components.HeaderButton
import app.qafl.ui.components.LineRow
import app.qafl.ui.components.QaflChip
import app.qafl.ui.components.QaflIcons
import app.qafl.ui.components.SheetTitle
import app.qafl.ui.components.SwitchMark
import app.qafl.ui.components.TileGrid
import app.qafl.ui.components.focusRing
import app.qafl.ui.components.groupedRow
import app.qafl.ui.components.selectableRow
import app.qafl.ui.components.typeIcon
import app.qafl.ui.theme.Qafl
import app.qafl.ui.vault.TopSection
import app.qafl.ui.vault.VaultLayout
import app.qafl.ui.vault.VaultSort

/** A kind of item the vault has, and how many. */
data class ShowChoice(val filter: String, val count: Int)

data class ShowState(
    /** Everything first, then favorites and the kinds this vault has. */
    val choices: List<ShowChoice>,
    val filter: String,
    val sort: VaultSort,
    val hasFolders: Boolean,
)

class ShowActions(
    val onFilter: (String) -> Unit,
    val onSort: (VaultSort) -> Unit,
    val onFolders: () -> Unit,
    val onSections: () -> Unit,
)

/** "Show": what the list holds, its order, a folder, and what stands above it, in one sheet. */
@OptIn(ExperimentalLayoutApi::class)
@Composable
fun ShowContent(state: ShowState, actions: ShowActions) {
    val c = Qafl.colors
    val m = Qafl.metrics
    SheetTitle(stringResource(R.string.show_title))
    TileGrid(state.choices) { choice, modifier ->
        ChoiceTile(
            icon = filterIcon(choice.filter),
            label = filterName(choice.filter),
            detail = choice.count.toString(),
            selected = choice.filter == state.filter,
            compact = state.choices.size > ROOMY_CHOICES,
            modifier = modifier.testTag(showChoiceTag(choice.filter)),
        ) { actions.onFilter(choice.filter) }
    }
    Text(
        stringResource(R.string.sort_title),
        style = Qafl.type.label,
        color = c.textSecondary,
        modifier = Modifier.padding(start = m.space6, end = m.space6, top = m.space18, bottom = m.space4).semantics { heading() },
    )
    FlowRow(Modifier.fillMaxWidth(), horizontalArrangement = Arrangement.spacedBy(m.space8)) {
        for (sort in VaultSort.entries) {
            QaflChip(sortLabel(sort), selected = sort == state.sort, role = Role.RadioButton) { actions.onSort(sort) }
        }
    }
    GroupCard(Modifier.padding(top = m.space14)) {
        if (state.hasFolders) {
            val folder = filterFolder(state.filter)
            LineRow(
                stringResource(R.string.folder),
                detail = if (folder != null) filterName(state.filter) else stringResource(R.string.show_any_folder),
                icon = QaflIcons.Folder,
                opens = true,
                onClick = actions.onFolders,
            )
        }
        LineRow(stringResource(R.string.show_sections), icon = QaflIcons.Layers, opens = true, onClick = actions.onSections)
    }
}

private fun filterIcon(filter: String): ImageVector = when (filter) {
    FILTER_ALL -> QaflIcons.Vault
    FILTER_FAVORITES -> QaflIcons.Star
    FILTER_PASSKEYS -> QaflIcons.Passkey
    else -> typeIcon(filter)
}

@Composable
fun sortLabel(sort: VaultSort): String = stringResource(
    when (sort) {
        VaultSort.Name -> R.string.sort_name
        VaultSort.RecentlyUsed -> R.string.sort_used
        VaultSort.RecentlyChanged -> R.string.sort_changed
    },
)

/** The folders that hold something, to show only one of them. A lazy list, since a vault can have many. */
fun LazyListScope.folderFilterItems(folders: List<ShowChoice>, filter: String, onPick: (String) -> Unit) {
    item(key = "title") { SheetTitle(stringResource(R.string.folder)) }
    itemsIndexed(folders, key = { _, f -> f.filter }) { i, folder ->
        val selected = if (folder.filter == FILTER_ALL) filterFolder(filter) == null else folder.filter == filter
        LineRow(
            if (folder.filter == FILTER_ALL) stringResource(R.string.show_any_folder) else filterName(folder.filter),
            Modifier
                .groupedRow(i == 0, i == folders.lastIndex, Qafl.colors.card)
                .focusRing(Qafl.metrics.radiusRow)
                .selectableRow(selected) { onPick(folder.filter) },
            detail = null,
            icon = if (folder.filter == FILTER_ALL) QaflIcons.Vault else QaflIcons.Folder,
            end = {
                Text(folder.count.toString(), style = Qafl.type.caption, color = Qafl.colors.textSecondary)
                ChoiceMark(selected)
            },
        )
    }
}

@Composable
private fun sectionName(section: TopSection): String = stringResource(
    when (section) {
        TopSection.Safety -> R.string.section_safety
        TopSection.Favorites -> R.string.favorites
        TopSection.Recent -> R.string.recently_used
    },
)

private fun sectionIcon(section: TopSection): ImageVector = when (section) {
    TopSection.Safety -> QaflIcons.ShieldOk
    TopSection.Favorites -> QaflIcons.Star
    TopSection.Recent -> QaflIcons.Clock
}

/** What stands above the items and in which order. Saved at once. */
@Composable
fun SectionsContent(layout: VaultLayout, onChange: (VaultLayout) -> Unit) {
    val c = Qafl.colors
    val m = Qafl.metrics
    SheetTitle(stringResource(R.string.show_sections), stringResource(R.string.show_sections_body))
    GroupCard {
        layout.order.forEachIndexed { index, section ->
            val shown = section !in layout.hidden
            val name = sectionName(section)
            Row(verticalAlignment = Alignment.CenterVertically) {
                LineRow(
                    name,
                    Modifier
                        .weight(1f)
                        .focusRing(m.radiusRow)
                        .toggleable(value = shown, role = Role.Switch) { onChange(layout.toggleHidden(section)) },
                    icon = sectionIcon(section),
                    end = { SwitchMark(shown) },
                )
                val first = index == 0
                // The first one can only go down, the others go up: one arrow for each row is enough.
                Box(Modifier.padding(end = m.space8)) {
                    HeaderButton(
                        QaflIcons.Down,
                        stringResource(if (first) R.string.move_down else R.string.move_up) + " · " + name,
                        { onChange(layout.move(section, if (first) 1 else -1)) },
                        modifier = if (first) Modifier else Modifier.graphicsLayer { rotationZ = 180f },
                        tint = c.textSecondary,
                    )
                }
            }
        }
    }
}

/** More kinds than this and their tiles are one line high, so the whole sheet still fits. */
private const val ROOMY_CHOICES = 6

fun showChoiceTag(filter: String): String = "show-$filter"
