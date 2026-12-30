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

import androidx.compose.foundation.ScrollState
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.selection.toggleable
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.Immutable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.focus.onFocusChanged
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.LiveRegionMode
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.liveRegion
import androidx.compose.ui.semantics.password
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.text.input.VisualTransformation
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextDirection
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.LayoutDirection
import app.qafl.R
import app.qafl.core.PasswordQuality
import app.qafl.ui.components.GhostIconButton
import app.qafl.ui.components.GroupCard
import app.qafl.ui.components.HeaderButton
import app.qafl.ui.components.LineRow
import app.qafl.ui.components.NoteTone
import app.qafl.ui.components.QaflIcons
import app.qafl.ui.components.QaflNote
import app.qafl.ui.components.STACK_FONT
import app.qafl.ui.components.SheetButtons
import app.qafl.ui.components.SheetTitle
import app.qafl.ui.components.StrengthMeter
import app.qafl.ui.components.SwitchMark
import app.qafl.ui.components.boltShape
import app.qafl.ui.components.fieldLabel
import app.qafl.ui.components.focusRing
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
    /** The key of the one-time code shows, not only the line that leads to it. */
    val otpOpen: Boolean = false,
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
    val onOpenOtp: () -> Unit,
)

/** The editor (MOBILE.md §5.6). Closing, the name and Save stay on the screen while the fields scroll. */
@Composable
fun EditItemScreen(state: EditState, actions: EditActions, scroll: ScrollState = rememberScrollState()) {
    val c = Qafl.colors
    val m = Qafl.metrics
    Column(Modifier.fillMaxSize().background(c.screen).statusBarsPadding()) {
        EditHeader(state, actions)
        Column(
            Modifier
                .weight(1f)
                .fillMaxWidth()
                .imePadding()
                .verticalScroll(scroll)
                .navigationBarsPadding()
                .padding(start = m.space16, end = m.space16, top = m.space6, bottom = m.space32),
            verticalArrangement = Arrangement.spacedBy(m.space16),
        ) {
            if (state.error != null) {
                QaflNote(
                    QaflIcons.ShieldWarn,
                    state.error,
                    null,
                    Modifier.semantics { liveRegion = LiveRegionMode.Assertive },
                    tone = NoteTone.Danger,
                )
            }
            EditFields(state, actions)
        }
    }
}

@Composable
private fun EditHeader(state: EditState, actions: EditActions) {
    val c = Qafl.colors
    val m = Qafl.metrics
    val ready = state.dirty && !state.saving
    val shape = boltShape()
    Row(
        Modifier.fillMaxWidth().padding(start = m.space8, end = m.space16, top = m.space4, bottom = m.space4),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(m.space4),
    ) {
        HeaderButton(QaflIcons.Close, stringResource(R.string.close), actions.onBack)
        Text(
            when {
                state.itemId != null -> stringResource(R.string.edit)
                LocalDensity.current.fontScale >= STACK_FONT -> typeName(state.typeId)
                else -> stringResource(R.string.new_type, typeName(state.typeId))
            },
            style = Qafl.type.screenTitle,
            color = c.text,
            maxLines = 2,
            overflow = TextOverflow.Ellipsis,
            modifier = Modifier.weight(1f).semantics { heading() },
        )
        Box(
            Modifier
                .focusRing(shape)
                .clip(shape)
                .clickable(enabled = ready, role = Role.Button, onClick = actions.onSave)
                .heightIn(min = m.minTouchTarget)
                .testTag(EDIT_SAVE_TAG),
            contentAlignment = Alignment.Center,
        ) {
            Box(
                Modifier
                    .clip(shape)
                    .background(if (ready) c.accent else c.disabledContainer)
                    .heightIn(min = m.squareButtonInner)
                    .padding(horizontal = m.space20, vertical = m.space8),
                contentAlignment = Alignment.Center,
            ) {
                Text(stringResource(R.string.save), style = Qafl.type.bodyStrong, color = if (ready) c.onAccent else c.disabledContent)
            }
        }
    }
}

const val EDIT_SAVE_TAG = "edit-save"
const val EDIT_OTP_TAG = "edit-otp"

@Composable
private fun EditFields(state: EditState, actions: EditActions) {
    val c = Qafl.colors
    val m = Qafl.metrics
    // A new item starts with its name: the field has the keyboard, once.
    val name = remember { FocusRequester() }
    var asked by rememberSaveable { mutableStateOf(state.itemId != null || state.dirty || state.title.isNotEmpty()) }
    LaunchedEffect(Unit) {
        if (!asked) {
            asked = true
            name.requestFocus()
        }
    }
    FormField(
        fieldLabel("Title"),
        state.title,
        actions.onTitle,
        hint = stringResource(R.string.title_hint),
        focusRequester = name,
    )
    val note = state.typeId == "secure-note"
    if (note) NotesField(state, actions, lines = 8)
    for (field in state.fields) {
        val label = fieldLabel(field.key)
        if (!field.protected) {
            FormField(label, field.value, { actions.onField(field.key, it) }, ltr = field.ltr)
            continue
        }
        val shown = field.key in state.revealed
        Column(verticalArrangement = Arrangement.spacedBy(m.space10)) {
            FormField(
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
                        GhostIconButton(QaflIcons.Dice, stringResource(R.string.generate), c.tintText, { actions.onGenerate(field.key) }, size = m.iconNav)
                    }
                },
            )
            if (field.key == "Password" && field.value.isNotEmpty()) StrengthMeter(state.quality, Modifier.padding(horizontal = m.space4))
        }
    }
    if (state.typeId in setOf("login", "api-key", "server")) {
        FormField(fieldLabel("URL"), state.url, actions.onUrl, ltr = true, keyboard = KeyboardType.Uri)
        OtpField(state, actions)
    }
    if (!note) NotesField(state, actions, lines = 3)
    GroupCard {
        LineRow(
            stringResource(R.string.folder),
            detail = state.folderPath.ifEmpty { stringResource(R.string.folder_top) },
            icon = QaflIcons.Folder,
            opens = true,
            onClick = actions.onFolder,
        )
        LineRow(
            stringResource(R.string.favorite),
            Modifier.focusRing(m.radiusRow).toggleable(value = state.favorite, role = Role.Switch, onValueChange = actions.onFavorite),
            icon = if (state.favorite) QaflIcons.StarFilled else QaflIcons.Star,
            end = { SwitchMark(state.favorite) },
        )
    }
}

@Composable
private fun NotesField(state: EditState, actions: EditActions, lines: Int) =
    FormField(fieldLabel("Notes"), state.notes, actions.onNotes, singleLine = false, minLines = lines)

/** One-time codes: one quiet line until it is asked for, then the key itself with the way to scan it. */
@Composable
private fun OtpField(state: EditState, actions: EditActions) {
    val c = Qafl.colors
    val on = state.otp.isNotBlank()
    if (!state.otpOpen && !(on && state.error != null)) {
        GroupCard {
            LineRow(
                stringResource(R.string.one_time_code),
                Modifier.testTag(EDIT_OTP_TAG),
                detail = stringResource(if (on) R.string.otp_on else R.string.otp_off),
                icon = QaflIcons.Timer,
                opens = true,
                onClick = actions.onOpenOtp,
            )
        }
        return
    }
    val shown = "otp" in state.revealed
    FormField(
        stringResource(R.string.one_time_code),
        state.otp,
        actions.onOtp,
        hint = stringResource(R.string.otp_hint),
        help = stringResource(R.string.otp_help),
        ltr = true,
        secret = !shown,
        mono = true,
        trailing = {
            GhostIconButton(
                if (shown) QaflIcons.EyeOff else QaflIcons.Eye,
                stringResource(if (shown) R.string.hide else R.string.show),
                c.textSecondary,
                { actions.onToggleReveal("otp") },
            )
            if (actions.onScanOtp != null) {
                GhostIconButton(QaflIcons.Scan, stringResource(R.string.scan_code), c.tintText, actions.onScanOtp, size = Qafl.metrics.iconNav)
            }
        },
    )
}

/** A field of a form: its name above the box, so the box holds only what was typed. */
@Composable
fun FormField(
    label: String,
    value: String,
    onChange: (String) -> Unit,
    modifier: Modifier = Modifier,
    hint: String? = null,
    help: String? = null,
    secret: Boolean = false,
    ltr: Boolean = false,
    mono: Boolean = false,
    singleLine: Boolean = true,
    minLines: Int = 1,
    keyboard: KeyboardType = KeyboardType.Text,
    focusRequester: FocusRequester? = null,
    trailing: (@Composable () -> Unit)? = null,
) {
    val c = Qafl.colors
    val t = Qafl.type
    val m = Qafl.metrics
    val rtl = LocalLayoutDirection.current == LayoutDirection.Rtl
    val shape = RoundedCornerShape(m.radiusInput)
    var focused by remember { mutableStateOf(false) }
    Column(modifier.fillMaxWidth(), verticalArrangement = Arrangement.spacedBy(m.space6)) {
        Text(label, style = t.label, color = c.textSecondary, modifier = Modifier.padding(horizontal = m.space4).clearAndSetSemantics { })
        Row(
            Modifier
                .fillMaxWidth()
                .heightIn(min = m.inputHeight)
                .clip(shape)
                .background(c.card)
                .border(if (focused) m.focusRingWidth else m.borderThin, if (focused) c.accent else c.inputBorder, shape)
                .padding(start = m.space16, end = if (trailing != null) m.space4 else m.space16),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Box(Modifier.weight(1f).padding(vertical = m.space12)) {
                if (value.isEmpty() && hint != null) {
                    Text(hint, style = t.body, color = c.textSecondary, maxLines = 1, overflow = TextOverflow.Ellipsis, modifier = Modifier.clearAndSetSemantics { })
                }
                BasicTextField(
                    value = value,
                    onValueChange = onChange,
                    singleLine = singleLine,
                    minLines = minLines,
                    textStyle = (if (mono && !secret) t.secret else t.body).copy(
                        color = c.text,
                        textDirection = if (ltr || secret) TextDirection.Ltr else TextDirection.Content,
                        // One line stays on the side its label is on, whatever language it is in.
                        textAlign = if (!singleLine) TextAlign.Unspecified else if (rtl) TextAlign.Right else TextAlign.Left,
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
                        .then(if (focusRequester != null) Modifier.focusRequester(focusRequester) else Modifier)
                        .onFocusChanged { focused = it.isFocused || it.hasFocus }
                        .semantics {
                            contentDescription = label
                            if (secret) password()
                        },
                )
            }
            if (trailing != null) Row { trailing() }
        }
        if (help != null) Text(help, style = t.caption, color = c.textSecondary, modifier = Modifier.padding(horizontal = m.space4))
    }
}

/** What is asked before the changes of the editor are thrown away. */
@Composable
fun DiscardContent(name: String, isNew: Boolean, onKeep: () -> Unit, onDrop: () -> Unit) {
    SheetTitle(
        stringResource(R.string.discard_question),
        when {
            isNew -> stringResource(R.string.discard_new)
            name.isBlank() -> stringResource(R.string.discard_changes)
            else -> stringResource(R.string.discard_changes_of, name)
        },
    )
    SheetButtons(
        stringResource(R.string.keep_editing),
        onKeep,
        other = stringResource(R.string.discard),
        onOther = onDrop,
    )
}
