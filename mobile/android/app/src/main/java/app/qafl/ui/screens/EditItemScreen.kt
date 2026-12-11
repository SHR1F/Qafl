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
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawingPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Switch
import androidx.compose.material3.SwitchDefaults
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.Immutable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.password
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.text.input.VisualTransformation
import androidx.compose.ui.text.style.TextDirection
import androidx.compose.ui.unit.dp
import app.qafl.R
import app.qafl.core.PasswordQuality
import app.qafl.ui.components.BarRow
import app.qafl.ui.components.GhostIconButton
import app.qafl.ui.components.QIcon
import app.qafl.ui.components.QaflIcons
import app.qafl.ui.components.SectionLabel
import app.qafl.ui.components.fieldLabel
import app.qafl.ui.components.typeIcon
import app.qafl.ui.components.typeName
import app.qafl.ui.theme.Qafl

/** One editable field. [value] is text only while the editor is open. */
@Immutable
data class EditFieldUi(val key: String, val value: String, val protected: Boolean, val ltr: Boolean = false)

/** The editor's state (MOBILE.md §5.6): the same fields as the item page, editable. */
@Immutable
data class EditState(
    val itemId: String?,
    val typeId: String,
    val title: String,
    val fields: List<EditFieldUi>,
    val url: String,
    val notes: String,
    val otp: String,
    val favorite: Boolean,
    val folderPath: String,
    val revealed: Set<String> = emptySet(),
    val quality: PasswordQuality? = null,
    val dirty: Boolean = false,
    val saving: Boolean = false,
    val error: String? = null,
    val confirmDiscard: Boolean = false,
)

class EditActions(
    val onBack: () -> Unit,
    val onSave: () -> Unit,
    val onTitle: (String) -> Unit,
    val onField: (key: String, value: String) -> Unit,
    val onToggleReveal: (String) -> Unit,
    val onGenerate: (key: String) -> Unit,
    val onUrl: (String) -> Unit,
    val onNotes: (String) -> Unit,
    val onOtp: (String) -> Unit,
    val onScanOtp: (() -> Unit)?,
    val onFavorite: (Boolean) -> Unit,
    val onFolder: () -> Unit,
    val onDiscard: () -> Unit,
    val onKeepEditing: () -> Unit,
)

@Composable
fun EditItemScreen(state: EditState, actions: EditActions) {
    val c = Qafl.colors
    val t = Qafl.type
    Column(
        Modifier
            .fillMaxSize()
            .background(c.screen)
            .safeDrawingPadding()
            .imePadding()
            .verticalScroll(rememberScrollState())
            .padding(start = 20.dp, end = 20.dp, top = 12.dp, bottom = 32.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        BarRow {
            GhostIconButton(QaflIcons.Back, stringResource(R.string.back), c.text, actions.onBack, size = 24.dp, directional = true)
            Text(
                if (state.itemId == null) stringResource(R.string.new_type, typeName(state.typeId)) else stringResource(R.string.edit_item),
                style = t.sheetTitle,
                color = c.text,
                modifier = Modifier.weight(1f).padding(start = 4.dp).semantics { heading() },
            )
            Text(
                stringResource(R.string.save),
                style = t.bodyStrong.copy(fontWeight = FontWeight.SemiBold),
                color = if (state.dirty && !state.saving) c.tintText else c.textSecondary,
                modifier = Modifier
                    .clip(RoundedCornerShape(12.dp))
                    .clickable(enabled = state.dirty && !state.saving, role = Role.Button, onClick = actions.onSave)
                    .heightIn(min = 48.dp)
                    .padding(horizontal = 12.dp, vertical = 12.dp),
            )
        }
        if (state.confirmDiscard) {
            Column(
                Modifier
                    .fillMaxWidth()
                    .clip(RoundedCornerShape(16.dp))
                    .background(c.attention)
                    .padding(16.dp),
                verticalArrangement = Arrangement.spacedBy(10.dp),
            ) {
                Text(stringResource(R.string.discard_question), style = t.bodyStrong, color = c.text)
                Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
                    app.qafl.ui.components.QaflButton(stringResource(R.string.keep_editing), actions.onKeepEditing, Modifier.weight(1f), primary = false)
                    app.qafl.ui.components.QaflButton(stringResource(R.string.discard), actions.onDiscard, Modifier.weight(1f))
                }
            }
        }
        if (state.error != null) Text(state.error, style = t.caption, color = c.danger)

        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            QIcon(typeIcon(state.typeId), c.tintText)
            Text(typeName(state.typeId), style = t.label, color = c.tintText)
        }
        EditBox(fieldLabel("Title"), state.title, actions.onTitle)
        for (field in state.fields) {
            val label = fieldLabel(field.key)
            if (field.protected) {
                val shown = field.key in state.revealed
                EditBox(
                    label = label,
                    value = field.value,
                    onChange = { actions.onField(field.key, it) },
                    secret = !shown,
                    ltr = true,
                    trailing = {
                        GhostIconButton(
                            if (shown) QaflIcons.EyeOff else QaflIcons.Eye,
                            stringResource(if (shown) R.string.hide else R.string.show),
                            c.textSecondary,
                            { actions.onToggleReveal(field.key) },
                        )
                        if (field.key == "Password") {
                            GhostIconButton(QaflIcons.Sync, stringResource(R.string.generate), c.tintText, { actions.onGenerate(field.key) })
                        }
                    },
                )
                if (field.key == "Password" && field.value.isNotEmpty()) StrengthBar(state.quality)
            } else {
                EditBox(label, field.value, { actions.onField(field.key, it) }, ltr = field.ltr)
            }
        }
        if (state.typeId in setOf("login", "api-key", "server")) {
            EditBox(fieldLabel("URL"), state.url, actions.onUrl, ltr = true, keyboard = KeyboardType.Uri)
            EditBox(
                stringResource(R.string.one_time_code_setup),
                state.otp,
                actions.onOtp,
                ltr = true,
                secret = "otp" !in state.revealed,
                trailing = {
                    GhostIconButton(
                        if ("otp" in state.revealed) QaflIcons.EyeOff else QaflIcons.Eye,
                        stringResource(if ("otp" in state.revealed) R.string.hide else R.string.show),
                        c.textSecondary,
                        { actions.onToggleReveal("otp") },
                    )
                    if (actions.onScanOtp != null) {
                        GhostIconButton(QaflIcons.Scan, stringResource(R.string.scan_code), c.tintText, actions.onScanOtp)
                    }
                },
            )
        }
        EditBox(fieldLabel("Notes"), state.notes, actions.onNotes, singleLine = false)

        SectionLabel(stringResource(R.string.organise), Modifier.padding(top = 8.dp))
        Row(
            Modifier
                .fillMaxWidth()
                .clip(RoundedCornerShape(16.dp))
                .background(c.card)
                .border(1.dp, c.hairline, RoundedCornerShape(16.dp))
                .clickable(role = Role.Button, onClick = actions.onFolder)
                .heightIn(min = 56.dp)
                .padding(horizontal = 16.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(10.dp),
        ) {
            QIcon(QaflIcons.Folder, c.textSecondary)
            Text(stringResource(R.string.folder), style = t.body, color = c.text, modifier = Modifier.weight(1f))
            Text(state.folderPath.ifEmpty { stringResource(R.string.folder_top) }, style = t.caption, color = c.textSecondary)
        }
        Row(
            Modifier
                .fillMaxWidth()
                .clip(RoundedCornerShape(16.dp))
                .background(c.card)
                .border(1.dp, c.hairline, RoundedCornerShape(16.dp))
                .clickable(role = Role.Switch) { actions.onFavorite(!state.favorite) }
                .heightIn(min = 56.dp)
                .padding(horizontal = 16.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(10.dp),
        ) {
            QIcon(if (state.favorite) QaflIcons.StarFilled else QaflIcons.Star, c.brass)
            Text(stringResource(R.string.favorite), style = t.body, color = c.text, modifier = Modifier.weight(1f))
            Switch(
                checked = state.favorite,
                onCheckedChange = null,
                colors = SwitchDefaults.colors(
                    checkedThumbColor = c.onAccent,
                    checkedTrackColor = c.accent,
                    uncheckedThumbColor = c.inputBorder,
                    uncheckedTrackColor = c.screen,
                    uncheckedBorderColor = c.inputBorder,
                ),
            )
        }
        Spacer(Modifier.width(1.dp))
    }
}

@Composable
private fun StrengthBar(quality: PasswordQuality?) {
    val c = Qafl.colors
    val (level, word, color) = when (quality) {
        PasswordQuality.EXCELLENT -> Triple(4, stringResource(R.string.strength_strong), c.accent)
        PasswordQuality.GOOD -> Triple(3, stringResource(R.string.strength_good), c.accent)
        PasswordQuality.WEAK -> Triple(2, stringResource(R.string.strength_weak), c.attentionText)
        else -> Triple(1, stringResource(R.string.strength_very_weak), c.danger)
    }
    Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(6.dp)) {
        for (i in 1..4) {
            Box(
                Modifier
                    .weight(1f)
                    .heightIn(min = 6.dp, max = 6.dp)
                    .clip(RoundedCornerShape(3.dp))
                    .background(if (i <= level) color else c.hairline),
            )
        }
        Text(word, style = Qafl.type.label, color = if (color == c.accent) c.tintText else color, modifier = Modifier.padding(start = 6.dp))
    }
}

/** A labelled, input-bordered field (MOBILE.md §5.6). */
@Composable
fun EditBox(
    label: String,
    value: String,
    onChange: (String) -> Unit,
    secret: Boolean = false,
    ltr: Boolean = false,
    singleLine: Boolean = true,
    keyboard: KeyboardType = KeyboardType.Text,
    trailing: (@Composable () -> Unit)? = null,
) {
    val c = Qafl.colors
    val t = Qafl.type
    Row(
        Modifier
            .fillMaxWidth()
            .heightIn(min = 60.dp)
            .clip(RoundedCornerShape(16.dp))
            .background(c.card)
            .border(1.dp, c.inputBorder, RoundedCornerShape(16.dp))
            .padding(start = 16.dp, end = if (trailing != null) 4.dp else 16.dp, top = 8.dp, bottom = 8.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Column(Modifier.weight(1f)) {
            Text(label, style = t.caption, color = c.textSecondary)
            BasicTextField(
                value = value,
                onValueChange = onChange,
                singleLine = singleLine,
                minLines = if (singleLine) 1 else 3,
                textStyle = (if (secret) t.body else t.body).copy(
                    color = c.text,
                    textDirection = if (ltr) TextDirection.Ltr else TextDirection.Content,
                ),
                cursorBrush = SolidColor(c.accent),
                visualTransformation = if (secret) PasswordVisualTransformation() else VisualTransformation.None,
                keyboardOptions = KeyboardOptions(
                    keyboardType = if (secret) KeyboardType.Password else keyboard,
                    imeAction = if (singleLine) ImeAction.Next else ImeAction.Default,
                    autoCorrectEnabled = !secret && !ltr,
                ),
                modifier = Modifier.fillMaxWidth().semantics {
                    contentDescription = label
                    if (secret) password()
                },
            )
        }
        trailing?.let { Row { it() } }
    }
}
