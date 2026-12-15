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
import androidx.compose.foundation.selection.toggleable
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Switch
import androidx.compose.material3.SwitchDefaults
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
import androidx.compose.ui.focus.onFocusChanged
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.password
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.text.input.VisualTransformation
import androidx.compose.ui.text.style.TextDirection
import app.qafl.R
import app.qafl.core.PasswordQuality
import app.qafl.ui.components.BarRow
import app.qafl.ui.components.GhostIconButton
import app.qafl.ui.components.QIcon
import app.qafl.ui.components.QaflButton
import app.qafl.ui.components.QaflIcons
import app.qafl.ui.components.SectionLabel
import app.qafl.ui.components.fieldLabel
import app.qafl.ui.components.focusRing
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
    val m = Qafl.metrics
    val cardShape = RoundedCornerShape(m.radiusInput)
    Column(
        Modifier
            .fillMaxSize()
            .background(c.screen)
            .safeDrawingPadding()
            .imePadding()
            .verticalScroll(rememberScrollState())
            .padding(start = m.screenHorizontal, end = m.screenHorizontal, top = m.screenVertical, bottom = m.space32),
        verticalArrangement = Arrangement.spacedBy(m.space12),
    ) {
        BarRow {
            GhostIconButton(QaflIcons.Back, stringResource(R.string.back), c.text, actions.onBack, size = m.iconBar, directional = true)
            Text(
                if (state.itemId == null) stringResource(R.string.new_type, typeName(state.typeId)) else stringResource(R.string.edit_item),
                style = t.sheetTitle,
                color = c.text,
                modifier = Modifier.weight(1f).padding(start = m.space4).semantics { heading() },
            )
            Text(
                stringResource(R.string.save),
                style = t.actionStrong,
                color = if (state.dirty && !state.saving) c.tintText else c.disabledContent,
                modifier = Modifier
                    .focusRing(m.radiusIconButton)
                    .clip(RoundedCornerShape(m.radiusIconButton))
                    .clickable(enabled = state.dirty && !state.saving, role = Role.Button, onClick = actions.onSave)
                    .heightIn(min = m.minTouchTarget)
                    .padding(horizontal = m.space12, vertical = m.space12),
            )
        }
        if (state.confirmDiscard) {
            Column(
                Modifier
                    .fillMaxWidth()
                    .clip(cardShape)
                    .background(c.attention)
                    .padding(m.space16),
                verticalArrangement = Arrangement.spacedBy(m.space10),
            ) {
                Text(stringResource(R.string.discard_question), style = t.bodyStrong, color = c.text)
                Row(horizontalArrangement = Arrangement.spacedBy(m.space10)) {
                    QaflButton(stringResource(R.string.keep_editing), actions.onKeepEditing, Modifier.weight(1f), primary = false)
                    QaflButton(stringResource(R.string.discard), actions.onDiscard, Modifier.weight(1f))
                }
            }
        }
        if (state.error != null) Text(state.error, style = t.caption, color = c.danger)

        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(m.space10)) {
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
                    mono = true,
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
                mono = true,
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

        SectionLabel(stringResource(R.string.organise), Modifier.padding(top = m.space8))
        Row(
            Modifier
                .fillMaxWidth()
                .focusRing(m.radiusInput)
                .clip(cardShape)
                .background(c.card)
                .border(m.borderThin, c.hairline, cardShape)
                .clickable(role = Role.Button, onClick = actions.onFolder)
                .heightIn(min = m.inputHeight)
                .padding(horizontal = m.space16),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(m.space10),
        ) {
            QIcon(QaflIcons.Folder, c.textSecondary)
            Text(stringResource(R.string.folder), style = t.body, color = c.text, modifier = Modifier.weight(1f))
            Text(state.folderPath.ifEmpty { stringResource(R.string.folder_top) }, style = t.caption, color = c.textSecondary)
        }
        Row(
            Modifier
                .fillMaxWidth()
                .focusRing(m.radiusInput)
                .clip(cardShape)
                .background(c.card)
                .border(m.borderThin, c.hairline, cardShape)
                .toggleable(value = state.favorite, role = Role.Switch, onValueChange = actions.onFavorite)
                .heightIn(min = m.inputHeight)
                .padding(horizontal = m.space16),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(m.space10),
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
        Spacer(Modifier.width(m.borderThin))
    }
}

@Composable
private fun StrengthBar(quality: PasswordQuality?) {
    val c = Qafl.colors
    val m = Qafl.metrics
    val (level, word, color) = when (quality) {
        PasswordQuality.EXCELLENT -> Triple(4, stringResource(R.string.strength_strong), c.accent)
        PasswordQuality.GOOD -> Triple(3, stringResource(R.string.strength_good), c.accent)
        PasswordQuality.WEAK -> Triple(2, stringResource(R.string.strength_weak), c.attentionText)
        else -> Triple(1, stringResource(R.string.strength_very_weak), c.danger)
    }
    Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(m.space6)) {
        for (i in 1..4) {
            Box(
                Modifier
                    .weight(1f)
                    .heightIn(min = m.strengthBarHeight, max = m.strengthBarHeight)
                    .clip(RoundedCornerShape(m.radiusXs))
                    .background(if (i <= level) color else c.hairline),
            )
        }
        Text(word, style = Qafl.type.label, color = if (color == c.accent) c.tintText else color, modifier = Modifier.padding(start = m.space6))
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
    mono: Boolean = false,
    singleLine: Boolean = true,
    keyboard: KeyboardType = KeyboardType.Text,
    trailing: (@Composable () -> Unit)? = null,
) {
    val c = Qafl.colors
    val t = Qafl.type
    val m = Qafl.metrics
    val shape = RoundedCornerShape(m.radiusInput)
    var focused by remember { mutableStateOf(false) }
    Row(
        Modifier
            .fillMaxWidth()
            .heightIn(min = m.editBoxHeight)
            .clip(shape)
            .background(c.card)
            .border(if (focused) m.focusRingWidth else m.borderThin, if (focused) c.accent else c.inputBorder, shape)
            .padding(start = m.space16, end = if (trailing != null) m.space4 else m.space16, top = m.space8, bottom = m.space8),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Column(Modifier.weight(1f)) {
            Text(label, style = t.caption, color = c.textSecondary)
            BasicTextField(
                value = value,
                onValueChange = onChange,
                singleLine = singleLine,
                minLines = if (singleLine) 1 else 3,
                textStyle = (if (mono && !secret) t.secret else t.body).copy(
                    color = c.text,
                    textDirection = if (ltr || secret) TextDirection.Ltr else TextDirection.Content,
                ),
                cursorBrush = SolidColor(c.accent),
                visualTransformation = if (secret) PasswordVisualTransformation() else VisualTransformation.None,
                keyboardOptions = KeyboardOptions(
                    keyboardType = if (secret) KeyboardType.Password else keyboard,
                    imeAction = if (singleLine) ImeAction.Next else ImeAction.Default,
                    autoCorrectEnabled = !secret && !ltr,
                ),
                modifier = Modifier
                    .fillMaxWidth()
                    .onFocusChanged { focused = it.isFocused || it.hasFocus }
                    .semantics {
                        contentDescription = label
                        if (secret) password()
                    },
            )
        }
        trailing?.let { Row { it() } }
    }
}
