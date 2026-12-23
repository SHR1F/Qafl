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

import androidx.compose.foundation.lazy.LazyListScope
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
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
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.LiveRegionMode
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.liveRegion
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.unit.dp
import app.qafl.R
import app.qafl.ui.components.GhostIconButton
import app.qafl.ui.components.LtrText
import app.qafl.ui.components.QIcon
import app.qafl.ui.components.QaflButton
import app.qafl.ui.components.QaflChip
import app.qafl.ui.components.QaflIcons
import app.qafl.ui.components.SoftIcon
import app.qafl.ui.components.typeIcon
import app.qafl.ui.components.typeName
import app.qafl.ui.theme.Qafl

/** The type picker (MOBILE.md §5.6): the desktop's types, the rarer ones under More types. */
@Composable
fun TypePickerContent(showMore: Boolean, onMore: () -> Unit, onPick: (String) -> Unit) {
    val c = Qafl.colors
    Text(stringResource(R.string.new_item), style = Qafl.type.sheetTitle, color = c.text, modifier = Modifier.padding(horizontal = 4.dp).semantics { heading() })
    val main = listOf("login", "secure-note", "card", "identity", "api-key", "wifi")
    val more = listOf("bank-account", "passport", "server", "software-licence")
    Column(Modifier.padding(top = 10.dp)) {
        for (id in main + if (showMore) more else emptyList()) {
            Row(
                Modifier
                    .fillMaxWidth()
                    .clip(RoundedCornerShape(16.dp))
                    .clickable(role = Role.Button) { onPick(id) }
                    .heightIn(min = 56.dp)
                    .padding(horizontal = 8.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(14.dp),
            ) {
                SoftIcon(typeIcon(id), c.tint, c.tintText)
                Text(typeName(id), style = Qafl.type.bodyStrong, color = c.text)
            }
        }
        if (!showMore) {
            Row(
                Modifier
                    .fillMaxWidth()
                    .clip(RoundedCornerShape(16.dp))
                    .clickable(role = Role.Button, onClick = onMore)
                    .heightIn(min = 56.dp)
                    .padding(horizontal = 8.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(14.dp),
            ) {
                SoftIcon(QaflIcons.More, c.screen, c.textSecondary)
                Text(stringResource(R.string.more_types), style = Qafl.type.bodyStrong, color = c.textSecondary)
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
)

class GeneratorActions(
    val onChange: (GeneratorState) -> Unit,
    val onRegenerate: () -> Unit,
    val onUse: () -> Unit,
)

@Composable
fun GeneratorContent(state: GeneratorState, actions: GeneratorActions) {
    val c = Qafl.colors
    val t = Qafl.type
    Text(stringResource(R.string.generator_title), style = t.sheetTitle, color = c.text, modifier = Modifier.padding(horizontal = 4.dp).semantics { heading() })
    Column(Modifier.padding(top = 12.dp), verticalArrangement = Arrangement.spacedBy(14.dp)) {
        Row(
            Modifier
                .fillMaxWidth()
                .clip(RoundedCornerShape(18.dp))
                .background(c.card)
                .border(1.dp, c.hairline, RoundedCornerShape(18.dp))
                .padding(start = 16.dp, end = 4.dp, top = 12.dp, bottom = 12.dp),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            LtrText(state.preview, t.secret, c.text, Modifier.weight(1f), maxLines = 4)
            GhostIconButton(QaflIcons.Sync, stringResource(R.string.generate_again), c.tintText, actions.onRegenerate)
        }
        Text(stringResource(R.string.generator_bits, state.entropyBits), style = t.caption, color = c.textSecondary, modifier = Modifier.padding(horizontal = 4.dp))
        Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
            QaflChip(stringResource(R.string.generator_password), !state.passphrase, role = Role.RadioButton) {
                actions.onChange(state.copy(passphrase = false))
            }
            QaflChip(stringResource(R.string.generator_passphrase), state.passphrase, role = Role.RadioButton) {
                actions.onChange(state.copy(passphrase = true))
            }
        }
        val sliderColors = SliderDefaults.colors(thumbColor = c.accent, activeTrackColor = c.accent, inactiveTrackColor = c.hairline)
        if (!state.passphrase) {
            Text(stringResource(R.string.generator_length, state.length), style = t.bodyStrong, color = c.text)
            Slider(
                value = state.length.toFloat(),
                onValueChange = { actions.onChange(state.copy(length = it.toInt())) },
                valueRange = 8f..64f,
                colors = sliderColors,
            )
            Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                QaflChip("A-Z", state.upper, role = Role.Checkbox) { actions.onChange(state.copy(upper = !state.upper)) }
                QaflChip("a-z", state.lower, role = Role.Checkbox) { actions.onChange(state.copy(lower = !state.lower)) }
                QaflChip("0-9", state.digits, role = Role.Checkbox) { actions.onChange(state.copy(digits = !state.digits)) }
                QaflChip("#$%", state.symbols, role = Role.Checkbox) { actions.onChange(state.copy(symbols = !state.symbols)) }
            }
        } else {
            Text(stringResource(R.string.generator_words, state.words), style = t.bodyStrong, color = c.text)
            Slider(
                value = state.words.toFloat(),
                onValueChange = { actions.onChange(state.copy(words = it.toInt())) },
                valueRange = 4f..12f,
                colors = sliderColors,
            )
        }
        QaflButton(stringResource(R.string.use_password), actions.onUse, Modifier.fillMaxWidth(), icon = QaflIcons.Check)
    }
}

/** ⋯ on the item page: Duplicate, Move to folder, Password history, Delete (last, red). */
@Composable
fun ItemMenuContent(hasHistory: Boolean, onDuplicate: () -> Unit, onMove: () -> Unit, onHistory: () -> Unit, onDelete: () -> Unit) {
    val c = Qafl.colors
    @Composable
    fun Action(icon: androidx.compose.ui.graphics.vector.ImageVector, text: String, danger: Boolean = false, onClick: () -> Unit) {
        Row(
            Modifier
                .fillMaxWidth()
                .clip(RoundedCornerShape(16.dp))
                .clickable(role = Role.Button, onClick = onClick)
                .heightIn(min = 56.dp)
                .padding(horizontal = 8.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(14.dp),
        ) {
            SoftIcon(icon, if (danger) c.attention else c.tint, if (danger) c.danger else c.tintText)
            Text(text, style = Qafl.type.bodyStrong, color = if (danger) c.danger else c.text)
        }
    }
    Action(QaflIcons.Copy, stringResource(R.string.duplicate), onClick = onDuplicate)
    Action(QaflIcons.Folder, stringResource(R.string.move_to_folder), onClick = onMove)
    if (hasHistory) Action(QaflIcons.Clock, stringResource(R.string.password_history), onClick = onHistory)
    Action(QaflIcons.Close, stringResource(R.string.delete), danger = true, onClick = onDelete)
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
        Text(
            stringResource(R.string.old_edits_title),
            style = Qafl.type.sheetTitle,
            color = c.text,
            modifier = Modifier.padding(horizontal = m.space4).semantics { heading() },
        )
        Text(
            stringResource(R.string.old_edits_body),
            style = Qafl.type.bodySmall,
            color = c.textSecondary,
            modifier = Modifier.padding(horizontal = m.space4),
        )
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
        TextLink(keyFileName ?: stringResource(R.string.unlock_use_key_file), onChooseKeyFile)
        TextLink(stringResource(R.string.old_edits_delete), { if (!working) confirmDelete = true })
    }
}

/** Delete, confirmed. */
@Composable
fun DeleteContent(title: String, toRecycleBin: Boolean, onDelete: () -> Unit, onCancel: () -> Unit) = ConfirmDelete(
    question = stringResource(R.string.delete_question, title),
    note = stringResource(if (toRecycleBin) R.string.delete_recycle_note else R.string.delete_forever_note),
    onDelete = onDelete,
    onCancel = onCancel,
)

@Composable
private fun ConfirmDelete(question: String, note: String, onDelete: () -> Unit, onCancel: () -> Unit) {
    val c = Qafl.colors
    Text(question, style = Qafl.type.sheetTitle, color = c.text, modifier = Modifier.padding(horizontal = 4.dp))
    Text(
        note,
        style = Qafl.type.bodySmall,
        color = c.textSecondary,
        modifier = Modifier.padding(4.dp),
    )
    Row(Modifier.padding(top = 8.dp), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
        QaflButton(stringResource(R.string.cancel), onCancel, Modifier.weight(1f), primary = false)
        Row(
            Modifier
                .weight(1f)
                .heightIn(min = 52.dp)
                .clip(RoundedCornerShape(16.dp))
                .background(c.danger)
                .clickable(role = Role.Button, onClick = onDelete),
            horizontalArrangement = Arrangement.Center,
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Text(stringResource(R.string.delete), style = Qafl.type.actionStrong, color = c.onDanger)
        }
    }
}

/** Pick a folder (Move to folder, and the editor's folder row). */
/** "Move to folder": every folder, the current one ticked. Lazy, so a deep tree stays smooth. */
fun LazyListScope.folderPickerItems(folders: List<Pair<String, String>>, currentId: String?, onPick: (String) -> Unit) {
    item(key = "title", contentType = "title") {
        Text(
            stringResource(R.string.move_to_folder),
            style = Qafl.type.sheetTitle,
            color = Qafl.colors.text,
            modifier = Modifier.padding(start = Qafl.metrics.space4, end = Qafl.metrics.space4, bottom = Qafl.metrics.space8),
        )
    }
    items(folders, key = { it.first }, contentType = { "folder" }) { (id, path) ->
        val c = Qafl.colors
        val m = Qafl.metrics
        Row(
            Modifier
                .fillMaxWidth()
                .clip(RoundedCornerShape(m.radiusInput))
                .clickable(role = Role.Button) { onPick(id) }
                .heightIn(min = m.buttonHeight)
                .padding(horizontal = m.space8),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(m.space12),
        ) {
            QIcon(QaflIcons.Folder, if (id == currentId) c.tintText else c.textSecondary)
            Text(path.ifEmpty { stringResource(R.string.folder_top) }, style = Qafl.type.body, color = c.text, modifier = Modifier.weight(1f))
            if (id == currentId) QIcon(QaflIcons.Check, c.tintText)
        }
    }
}

/** Password history: when each earlier password was replaced; tap copies it. Lazy. */
fun LazyListScope.historyItems(rows: List<Pair<String, Boolean>>, onCopy: (Int) -> Unit) {
    item(key = "title", contentType = "title") {
        Text(
            stringResource(R.string.password_history),
            style = Qafl.type.sheetTitle,
            color = Qafl.colors.text,
            modifier = Modifier.padding(start = Qafl.metrics.space4, end = Qafl.metrics.space4, bottom = Qafl.metrics.space8),
        )
    }
    val shown = rows.withIndex().filter { it.value.second }
    items(shown, key = { it.index }, contentType = { "history" }) { (i, row) ->
        val c = Qafl.colors
        val m = Qafl.metrics
        Row(
            Modifier
                .fillMaxWidth()
                .clip(RoundedCornerShape(m.radiusInput))
                .clickable(role = Role.Button) { onCopy(i) }
                .heightIn(min = m.buttonHeight)
                .padding(horizontal = m.space8),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(m.space12),
        ) {
            QIcon(QaflIcons.Clock, c.textSecondary)
            Text(stringResource(R.string.history_row, row.first), style = Qafl.type.body, color = c.text, modifier = Modifier.weight(1f))
            QIcon(QaflIcons.Copy, c.tintText)
        }
    }
}
