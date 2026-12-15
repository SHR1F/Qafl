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
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.selection.selectable
import androidx.compose.foundation.selection.toggleable
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import app.qafl.R
import app.qafl.ui.components.GhostIconButton
import app.qafl.ui.components.QIcon
import app.qafl.ui.components.QaflIcons
import app.qafl.ui.components.focusRing
import app.qafl.ui.components.typeChip
import app.qafl.ui.components.typeIcon
import app.qafl.ui.theme.Qafl
import app.qafl.ui.vault.TopSection
import app.qafl.ui.vault.VaultLayout
import app.qafl.ui.vault.VaultSort

/** A picker sheet's big title (polish guide C, pickers). */
@Composable
private fun PickerTitle(title: String, body: String? = null) {
    val m = Qafl.metrics
    Column(Modifier.fillMaxWidth().padding(start = m.space4, end = m.space4, bottom = m.space12)) {
        Text(title, style = Qafl.type.screenTitle, color = Qafl.colors.text, modifier = Modifier.semantics { heading() })
        if (body != null) Text(body, style = Qafl.type.caption, color = Qafl.colors.textSecondary, modifier = Modifier.padding(top = m.space4))
    }
}

/** The options sit in one inset rounded container (polish guide A10). */
@Composable
private fun PickerGroup(content: @Composable ColumnScope.() -> Unit) {
    val c = Qafl.colors
    val m = Qafl.metrics
    val shape = RoundedCornerShape(m.radiusCard)
    Column(
        Modifier.fillMaxWidth().clip(shape).background(c.card).border(m.borderThin, c.hairline, shape).padding(vertical = m.space4),
        content = content,
    )
}

/** A picker row: a 44 dp tinted icon circle, the label, and a radio at the end. */
@Composable
private fun PickerRow(icon: ImageVector, label: String, selected: Boolean, onClick: () -> Unit) {
    val c = Qafl.colors
    val m = Qafl.metrics
    Row(
        Modifier
            .fillMaxWidth()
            .focusRing(m.radiusInput)
            .selectable(selected = selected, role = Role.RadioButton, onClick = onClick)
            .heightIn(min = m.sheetActionHeight)
            .padding(horizontal = m.space12, vertical = m.space6),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(m.space14),
    ) {
        Box(Modifier.size(m.squareButtonInner).clip(CircleShape).background(c.tint), contentAlignment = Alignment.Center) {
            QIcon(icon, c.tintText)
        }
        Text(label, style = Qafl.type.bodyStrong, color = c.text, modifier = Modifier.weight(1f))
        Radio(selected)
    }
}

@Composable
internal fun Radio(selected: Boolean) {
    val c = Qafl.colors
    val m = Qafl.metrics
    Box(
        Modifier
            .size(m.icon)
            .clip(CircleShape)
            .border(m.borderStrong, if (selected) c.accent else c.inputBorder, CircleShape),
        contentAlignment = Alignment.Center,
    ) {
        if (selected) Box(Modifier.size(m.space10).clip(CircleShape).background(c.accent))
    }
}

/** "Show": All items, then each category the vault has. */
@Composable
fun CategoryPickerContent(categories: List<String>, selected: String, onPick: (String) -> Unit) {
    PickerTitle(stringResource(R.string.category_title))
    PickerGroup {
        PickerRow(QaflIcons.Vault, stringResource(R.string.all_items), selected == FILTER_ALL) { onPick(FILTER_ALL) }
        for (id in categories) {
            val label = if (id == FILTER_PASSKEYS) stringResource(R.string.chip_passkeys) else typeChip(id)
            val icon = if (id == FILTER_PASSKEYS) QaflIcons.Passkey else typeIcon(id)
            PickerRow(icon, label, selected == id) { onPick(id) }
        }
    }
}

/** "Sort by": name, recently used, recently changed. */
@Composable
fun SortPickerContent(selected: VaultSort, onPick: (VaultSort) -> Unit) {
    PickerTitle(stringResource(R.string.sort_title))
    PickerGroup {
        PickerRow(QaflIcons.Layers, sortLabel(VaultSort.Name), selected == VaultSort.Name) { onPick(VaultSort.Name) }
        PickerRow(QaflIcons.Clock, sortLabel(VaultSort.RecentlyUsed), selected == VaultSort.RecentlyUsed) { onPick(VaultSort.RecentlyUsed) }
        PickerRow(QaflIcons.Sync, sortLabel(VaultSort.RecentlyChanged), selected == VaultSort.RecentlyChanged) { onPick(VaultSort.RecentlyChanged) }
    }
}

@Composable
private fun sectionName(section: TopSection): String = stringResource(
    when (section) {
        TopSection.Safety -> R.string.tab_safety
        TopSection.Favorites -> R.string.favorites
        TopSection.Recent -> R.string.recently_used
    },
)

private fun sectionIcon(section: TopSection): ImageVector = when (section) {
    TopSection.Safety -> QaflIcons.ShieldOk
    TopSection.Favorites -> QaflIcons.Star
    TopSection.Recent -> QaflIcons.Clock
}

/** Customise: turn each top section on or off and move it up or down. Saved at once. */
@Composable
fun CustomiseVaultContent(layout: VaultLayout, onChange: (VaultLayout) -> Unit) {
    val c = Qafl.colors
    val m = Qafl.metrics
    PickerTitle(stringResource(R.string.vault_customise_title), stringResource(R.string.vault_customise_body))
    PickerGroup {
        layout.order.forEachIndexed { index, section ->
            val shown = section !in layout.hidden
            val name = sectionName(section)
            Row(
                Modifier.fillMaxWidth().heightIn(min = m.sheetActionHeight).padding(start = m.space12, end = m.space4),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(m.space8),
            ) {
                Row(
                    Modifier
                        .weight(1f)
                        .focusRing(m.radiusInput)
                        .clip(RoundedCornerShape(m.radiusInput))
                        .toggleable(value = shown, role = Role.Checkbox) { onChange(layout.toggleHidden(section)) }
                        .heightIn(min = m.minTouchTarget),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(m.space14),
                ) {
                    Box(Modifier.size(m.softIconCircle).clip(CircleShape).background(c.tint), contentAlignment = Alignment.Center) {
                        QIcon(sectionIcon(section), c.tintText, size = m.iconSmall)
                    }
                    Text(name, style = Qafl.type.bodyStrong, color = if (shown) c.text else c.textSecondary, modifier = Modifier.weight(1f))
                    CheckBox(shown)
                }
                GhostIconButton(
                    QaflIcons.Down,
                    stringResource(R.string.move_up) + " · " + name,
                    if (index > 0) c.text else c.disabledContent,
                    { if (index > 0) onChange(layout.move(section, -1)) },
                    modifier = Modifier.graphicsLayer { rotationZ = 180f },
                    size = m.iconSmall,
                )
                GhostIconButton(
                    QaflIcons.Down,
                    stringResource(R.string.move_down) + " · " + name,
                    if (index < layout.order.lastIndex) c.text else c.disabledContent,
                    { if (index < layout.order.lastIndex) onChange(layout.move(section, 1)) },
                    size = m.iconSmall,
                )
            }
        }
    }
}

@Composable
private fun CheckBox(checked: Boolean) {
    val c = Qafl.colors
    val m = Qafl.metrics
    val shape = RoundedCornerShape(m.space6)
    Box(
        Modifier
            .size(m.icon)
            .clip(shape)
            .background(if (checked) c.accent else c.card)
            .border(m.borderStrong, if (checked) c.accent else c.inputBorder, shape),
        contentAlignment = Alignment.Center,
    ) {
        if (checked) QIcon(QaflIcons.Check, c.onAccent, size = m.iconSmall)
    }
}
