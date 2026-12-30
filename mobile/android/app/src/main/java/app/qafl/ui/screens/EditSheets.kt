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
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.lazy.LazyListScope
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Slider
import androidx.compose.material3.SliderDefaults
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.Immutable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.LiveRegionMode
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.liveRegion
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextDirection
import androidx.compose.ui.unit.LayoutDirection
import app.qafl.R
import app.qafl.core.PasswordQuality
import app.qafl.ui.components.ChoiceMark
import app.qafl.ui.components.ChoiceTile
import app.qafl.ui.components.GhostIconButton
import app.qafl.ui.components.GroupCard
import app.qafl.ui.components.LineRow
import app.qafl.ui.components.QIcon
import app.qafl.ui.components.QaflButton
import app.qafl.ui.components.QaflChip
import app.qafl.ui.components.QaflIcons
import app.qafl.ui.components.Segments
import app.qafl.ui.components.SheetButtons
import app.qafl.ui.components.SheetTitle
import app.qafl.ui.components.StrengthMeter
import app.qafl.ui.components.TileGrid
import app.qafl.ui.components.focusRing
import app.qafl.ui.components.groupedRow
import app.qafl.ui.components.isFine
import app.qafl.ui.components.secretText
import app.qafl.ui.components.selectableRow
import app.qafl.ui.components.typeIcon
import app.qafl.ui.components.typeName
import app.qafl.ui.theme.Qafl

/** The kinds people add most, as tiles, and the others as lines under them (MOBILE.md §5.6). */
private val MAIN_TYPES = listOf("login", "card", "secure-note", "wifi")
private val OTHER_TYPES = listOf("identity", "api-key", "bank-account")
private val RARE_TYPES = listOf("passport", "server", "software-licence")

/** The type picker: what is being added. */
@Composable
fun TypePickerContent(showMore: Boolean, onMore: () -> Unit, onPick: (String) -> Unit) {
    val m = Qafl.metrics
    SheetTitle(stringResource(R.string.new_item_question))
    Column(verticalArrangement = Arrangement.spacedBy(m.space14)) {
        TileGrid(MAIN_TYPES) { id, modifier -> ChoiceTile(typeIcon(id), typeName(id), modifier, onClick = { onPick(id) }) }
        GroupCard {
            for (id in OTHER_TYPES + if (showMore) RARE_TYPES else emptyList()) {
                LineRow(typeName(id), icon = typeIcon(id), onClick = { onPick(id) })
            }
            if (!showMore) {
                LineRow(stringResource(R.string.more_types), detail = stringResource(R.string.more_types_sub), icon = QaflIcons.More, onClick = onMore)
            }
        }
    }
}

/** The generator's settings (MOBILE.md §5.6). */
@Immutable
data class GeneratorState(
    val passphrase: Boolean = false,
    val length: Int = 20,
    val upper: Boolean = true,
    val lower: Boolean = true,
    val digits: Boolean = true,
    val symbols: Boolean = true,
    val words: Int = 7,
    val preview: String = "",
    val entropyBits: Int = 0,
    /** Opened on its own (the shortcut): there is no field to put it in, so it is copied. */
    val copies: Boolean = false,
)

class GeneratorActions(
    val onChange: (GeneratorState) -> Unit,
    val onRegenerate: () -> Unit,
    val onUse: () -> Unit,
)

/** The strength of a password that was made with [bits] of chance, on the steps the vault's own check uses. */
fun qualityOf(bits: Int): PasswordQuality = when {
    bits >= 100 -> PasswordQuality.EXCELLENT
    bits >= 75 -> PasswordQuality.GOOD
    bits >= 40 -> PasswordQuality.WEAK
    else -> PasswordQuality.POOR
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
fun GeneratorContent(state: GeneratorState, actions: GeneratorActions) {
    val c = Qafl.colors
    val t = Qafl.type
    val m = Qafl.metrics
    val rtl = LocalLayoutDirection.current == LayoutDirection.Rtl
    SheetTitle(stringResource(R.string.generator_title))
    Column(verticalArrangement = Arrangement.spacedBy(m.space14)) {
        Row(
            Modifier
                .fillMaxWidth()
                .clip(RoundedCornerShape(m.radiusCard))
                .background(c.card)
                .padding(start = m.space18, end = m.space6, top = m.space14, bottom = m.space14),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Text(
                secretText(state.preview),
                style = t.secret.copy(textDirection = TextDirection.Ltr, textAlign = if (rtl) TextAlign.Right else TextAlign.Left),
                color = c.text,
                modifier = Modifier.weight(1f),
            )
            GhostIconButton(QaflIcons.Refresh, stringResource(R.string.generate_again), c.tintText, actions.onRegenerate, size = m.iconNav)
        }
        if (state.entropyBits > 0) {
            val quality = qualityOf(state.entropyBits)
            StrengthMeter(
                quality,
                Modifier.padding(horizontal = m.space6),
                words = stringResource(if (quality.isFine) R.string.generator_fine else R.string.generator_short),
            )
        }
        Segments(
            listOf(stringResource(R.string.generator_words_tab), stringResource(R.string.generator_chars_tab)),
            if (state.passphrase) 0 else 1,
            { actions.onChange(state.copy(passphrase = it == 0)) },
        )
        if (!state.passphrase) {
            CountSlider(stringResource(R.string.generator_length), state.length, 8..64) { actions.onChange(state.copy(length = it)) }
            FlowRow(horizontalArrangement = Arrangement.spacedBy(m.space8)) {
                QaflChip("A-Z", state.upper, role = Role.Checkbox) { actions.onChange(state.copy(upper = !state.upper)) }
                QaflChip("a-z", state.lower, role = Role.Checkbox) { actions.onChange(state.copy(lower = !state.lower)) }
                QaflChip("0-9", state.digits, role = Role.Checkbox) { actions.onChange(state.copy(digits = !state.digits)) }
                QaflChip("\u2066#$%\u2069", state.symbols, role = Role.Checkbox) { actions.onChange(state.copy(symbols = !state.symbols)) }
            }
        } else {
            CountSlider(stringResource(R.string.generator_words), state.words, 4..12) { actions.onChange(state.copy(words = it)) }
        }
    }
    SheetButtons(
        stringResource(if (state.copies) R.string.copy_it else R.string.use_password),
        actions.onUse,
        icon = if (state.copies) QaflIcons.Copy else QaflIcons.Check,
    )
}

/** A number on a line: what it counts, how many, and the slider. */
@Composable
private fun CountSlider(label: String, value: Int, range: IntRange, onChange: (Int) -> Unit) {
    val c = Qafl.colors
    val m = Qafl.metrics
    Column(Modifier.padding(horizontal = m.space6)) {
        Row(horizontalArrangement = Arrangement.spacedBy(m.space8)) {
            Text(label, style = Qafl.type.body, color = c.text, modifier = Modifier.weight(1f))
            Text(value.toString(), style = Qafl.type.bodyStrong, color = c.tintText)
        }
        Slider(
            value = value.toFloat(),
            onValueChange = { if (it.toInt() != value) onChange(it.toInt()) },
            valueRange = range.first.toFloat()..range.last.toFloat(),
            colors = SliderDefaults.colors(thumbColor = c.accent, activeTrackColor = c.accent, inactiveTrackColor = c.hairline),
            modifier = Modifier.semantics { contentDescription = label },
        )
    }
}

/** What the item page's menu can do; null leaves the line out. */
class ItemMenuActions(
    /** The guided change, for a login that has a password. */
    val onChange: (() -> Unit)?,
    val onLargeType: (() -> Unit)?,
    val onDuplicate: () -> Unit,
    val onMove: () -> Unit,
    val onCopyWebsite: (() -> Unit)?,
    val onDelete: () -> Unit,
)

/** ⋯ on the item page. Delete stands alone at the end, in red. */
@Composable
fun ItemMenuContent(actions: ItemMenuActions) {
    Column(verticalArrangement = Arrangement.spacedBy(Qafl.metrics.space14)) {
        GroupCard {
            if (actions.onChange != null) LineRow(stringResource(R.string.change_password), icon = QaflIcons.Sync, onClick = actions.onChange)
            if (actions.onLargeType != null) LineRow(stringResource(R.string.large_type), icon = QaflIcons.Eye, onClick = actions.onLargeType)
            LineRow(stringResource(R.string.duplicate), icon = QaflIcons.Layers, onClick = actions.onDuplicate)
            LineRow(stringResource(R.string.move_to_folder), icon = QaflIcons.Folder, onClick = actions.onMove)
            if (actions.onCopyWebsite != null) LineRow(stringResource(R.string.copy_website), icon = QaflIcons.Globe, onClick = actions.onCopyWebsite)
        }
        GroupCard { LineRow(stringResource(R.string.delete), icon = QaflIcons.Trash, danger = true, onClick = actions.onDelete) }
    }
}

/**
 * The edits this phone kept from before the master password changed on another device:
 * the old password brings them in, or they are deleted (confirmed first).
 */
@Composable
fun OldEditsContent(
    keyFileName: String?,
    working: Boolean,
    error: String?,
    onAdd: (ByteArray) -> Unit,
    onChooseKeyFile: () -> Unit,
    onDelete: () -> Unit,
) {
    var confirmDelete by remember { mutableStateOf(false) }
    if (confirmDelete) {
        ConfirmDelete(
            question = stringResource(R.string.old_edits_delete_question),
            note = stringResource(R.string.old_edits_delete_note),
            onDelete = onDelete,
            onCancel = { confirmDelete = false },
        )
        return
    }
    val c = Qafl.colors
    val m = Qafl.metrics
    // Like the unlock screen's field: in memory only, never in the saved state.
    var password by remember { mutableStateOf("") }
    val canAdd = !working && (password.isNotEmpty() || keyFileName != null)
    val add = { if (canAdd) onAdd(password.encodeToByteArray()) }
    Column(verticalArrangement = Arrangement.spacedBy(m.space12)) {
        SheetTitle(stringResource(R.string.old_edits_title), stringResource(R.string.old_edits_body))
        InputField(
            label = stringResource(R.string.old_edits_password),
            value = password,
            onChange = { password = it },
            icon = QaflIcons.Key,
            secret = true,
            error = error != null,
            imeAction = ImeAction.Go,
            onSubmit = add,
        )
        if (error != null) {
            Text(
                error,
                style = Qafl.type.caption,
                color = c.danger,
                modifier = Modifier.padding(horizontal = m.space4).semantics { liveRegion = LiveRegionMode.Assertive },
            )
        }
        QaflButton(stringResource(R.string.old_edits_add), add, Modifier.fillMaxWidth(), enabled = canAdd || working, loading = working)
        GroupCard {
            LineRow(
                keyFileName ?: stringResource(R.string.unlock_use_key_file),
                icon = QaflIcons.File,
                opens = true,
                onClick = onChooseKeyFile,
            )
            LineRow(stringResource(R.string.old_edits_delete), icon = QaflIcons.Trash, danger = true, onClick = { if (!working) confirmDelete = true })
        }
    }
}

/**
 * Asked before a delete that cannot be taken back on the phone. A delete that can be undone is not
 * asked about: it happens, and the message offers the way back.
 */
@Composable
fun DeleteContent(title: String, toRecycleBin: Boolean, onDelete: () -> Unit, onCancel: () -> Unit) = ConfirmDelete(
    question = stringResource(if (toRecycleBin) R.string.delete_question else R.string.delete_forever_question, title),
    note = stringResource(if (toRecycleBin) R.string.delete_recycle_note else R.string.delete_forever_note),
    action = stringResource(if (toRecycleBin) R.string.delete else R.string.delete_forever),
    onDelete = onDelete,
    onCancel = onCancel,
)

@Composable
private fun ConfirmDelete(question: String, note: String, onDelete: () -> Unit, onCancel: () -> Unit, action: String = stringResource(R.string.delete)) {
    SheetTitle(question, note)
    SheetButtons(action, onDelete, other = stringResource(R.string.cancel), onOther = onCancel, danger = true)
}

/** "Move to": every folder, the current one ticked. Lazy, so a deep tree stays smooth. */
fun LazyListScope.folderPickerItems(folders: List<Pair<String, String>>, currentId: String?, onPick: (String) -> Unit) {
    item(key = "title", contentType = "title") { SheetTitle(stringResource(R.string.move_to)) }
    itemsIndexed(folders, key = { _, f -> f.first }, contentType = { _, _ -> "folder" }) { i, (id, path) ->
        LineRow(
            path.ifEmpty { stringResource(R.string.folder_top) },
            Modifier
                .groupedRow(i == 0, i == folders.lastIndex, Qafl.colors.card)
                .focusRing(Qafl.metrics.radiusRow)
                .selectableRow(id == currentId) { onPick(id) },
            icon = if (path.isEmpty()) QaflIcons.Vault else QaflIcons.Folder,
            end = { ChoiceMark(id == currentId) },
        )
    }
}

/** Earlier passwords: when each was replaced; a tap copies it. Lazy. */
fun LazyListScope.historyItems(rows: List<Pair<String, Boolean>>, onCopy: (Int) -> Unit) {
    item(key = "title", contentType = "title") { SheetTitle(stringResource(R.string.password_history), stringResource(R.string.password_history_sub)) }
    val shown = rows.withIndex().filter { it.value.second }
    itemsIndexed(shown, key = { _, row -> row.index }, contentType = { _, _ -> "history" }) { i, (index, row) ->
        LineRow(
            stringResource(R.string.history_row, row.first),
            Modifier.groupedRow(i == 0, i == shown.lastIndex, Qafl.colors.card),
            icon = QaflIcons.Clock,
            onClick = { onCopy(index) },
            end = { QIcon(QaflIcons.Copy, Qafl.colors.tintText) },
        )
    }
}
