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
import androidx.compose.foundation.layout.WindowInsets
import androidx.compose.foundation.layout.WindowInsetsSides
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.only
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawing
import androidx.compose.foundation.layout.safeDrawingPadding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.windowInsetsPadding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.focus.onFocusChanged
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.graphics.vector.ImageVector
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
import app.qafl.ui.components.DirectionalIcon
import app.qafl.ui.components.Door
import app.qafl.ui.components.DoorMarkPlace
import app.qafl.ui.components.DoorShows
import app.qafl.ui.components.GhostIconButton
import app.qafl.ui.components.GroupCard
import app.qafl.ui.components.HeaderButton
import app.qafl.ui.components.QIcon
import app.qafl.ui.components.QaflButton
import app.qafl.ui.components.QaflIcons
import app.qafl.ui.components.QaflNote
import app.qafl.ui.components.SoftIcon
import app.qafl.ui.components.focusRing
import app.qafl.ui.components.rememberDoor
import app.qafl.ui.theme.Qafl

/**
 * First run (MOBILE.md §5.8): the closed door, then three ways in. With [write] the letter is written
 * on the door the way a hand writes it, once per phone; [onWritten] is called as it begins.
 */
@Composable
fun FirstRunScreen(
    onOpen: () -> Unit,
    onCreate: () -> Unit,
    onHowTo: () -> Unit,
    write: Boolean = false,
    onWritten: () -> Unit = {},
) {
    val c = Qafl.colors
    val t = Qafl.type
    val m = Qafl.metrics
    val door = Qafl.door
    val lock = rememberDoor()
    val still = Qafl.reducedMotion
    val writes = remember { write && !still }
    LaunchedEffect(lock) {
        if (write) onWritten()
        if (writes) lock.write()
    }
    DoorShows(lock) { if (writes) blank() else rest() }
    DoorSystemBars(navigation = false)
    Column(Modifier.fillMaxSize().background(c.screen).verticalScroll(rememberScrollState())) {
        Door(lock, Modifier.fillMaxWidth()) {
            Column(
                Modifier
                    .fillMaxWidth()
                    .windowInsetsPadding(WindowInsets.safeDrawing.only(WindowInsetsSides.Top + WindowInsetsSides.Horizontal))
                    .padding(horizontal = m.space24)
                    .padding(top = m.space40, bottom = m.space28),
                horizontalAlignment = Alignment.CenterHorizontally,
            ) {
                DoorMarkPlace(lock, m.doorMarkFirstRun)
                Text(
                    stringResource(R.string.first_run_title),
                    style = t.hero,
                    color = door.text,
                    textAlign = TextAlign.Center,
                    modifier = Modifier.padding(top = m.space28).semantics { heading() }.testTag(FIRST_RUN_TITLE_TAG),
                )
                Text(
                    stringResource(R.string.first_run_sub),
                    style = t.subtitle,
                    color = door.soft,
                    textAlign = TextAlign.Center,
                    modifier = Modifier.padding(top = m.space6),
                )
            }
        }
        Column(
            Modifier
                .fillMaxWidth()
                .windowInsetsPadding(WindowInsets.safeDrawing.only(WindowInsetsSides.Bottom + WindowInsetsSides.Horizontal))
                .padding(horizontal = m.screenHorizontal, vertical = m.space20),
        ) {
            GroupCard {
                Choice(QaflIcons.File, stringResource(R.string.first_run_open), stringResource(R.string.first_run_open_sub), true, onOpen)
                Choice(QaflIcons.Plus, stringResource(R.string.first_run_create), stringResource(R.string.first_run_create_sub), false, onCreate)
                Choice(QaflIcons.Info, stringResource(R.string.first_run_howto), stringResource(R.string.first_run_howto_sub), false, onHowTo)
            }
            Text(
                stringResource(R.string.skeleton_line),
                style = t.bodySmall,
                color = c.textSecondary,
                textAlign = TextAlign.Center,
                modifier = Modifier.fillMaxWidth().padding(top = m.space20),
            )
        }
    }
}

@Composable
private fun Choice(icon: ImageVector, title: String, subtitle: String, primary: Boolean, onClick: () -> Unit) {
    val c = Qafl.colors
    val t = Qafl.type
    val m = Qafl.metrics
    Row(
        Modifier
            .fillMaxWidth()
            .focusRing(m.radiusRow)
            .clickable(role = Role.Button, onClick = onClick)
            .heightIn(min = m.choiceHeight)
            .padding(horizontal = m.space16, vertical = m.space14),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(m.space14),
    ) {
        SoftIcon(icon, if (primary) c.accent else c.tint, if (primary) c.onAccent else c.tintText)
        Column(Modifier.weight(1f)) {
            Text(title, style = t.bodyStrong, color = c.text)
            Text(subtitle, style = t.caption, color = c.textSecondary)
        }
        DirectionalIcon(QaflIcons.Chevron, c.textSecondary, size = m.iconSmall)
    }
}

/** "How do I get my vault onto this phone?": four steps, and who keeps the file. */
@Composable
fun HowToScreen(onBack: () -> Unit, onOpen: () -> Unit) {
    val c = Qafl.colors
    val t = Qafl.type
    val m = Qafl.metrics
    Column(Modifier.fillMaxSize().background(c.screen).safeDrawingPadding()) {
        Row(Modifier.fillMaxWidth().padding(start = m.space8, end = m.space16, top = m.space4), verticalAlignment = Alignment.CenterVertically) {
            HeaderButton(QaflIcons.Back, stringResource(R.string.back), onBack, directional = true)
            Text(stringResource(R.string.howto_title), style = t.screenTitle, color = c.text, modifier = Modifier.padding(start = m.space4).semantics { heading() })
        }
        Column(
            Modifier.fillMaxSize().verticalScroll(rememberScrollState()).padding(start = m.space16, end = m.space16, top = m.space8, bottom = m.space24),
            verticalArrangement = Arrangement.spacedBy(m.space14),
        ) {
            GroupCard {
                listOf(R.string.howto_step1, R.string.howto_step2, R.string.howto_step3, R.string.howto_step4).forEachIndexed { i, step ->
                    Row(
                        Modifier.fillMaxWidth().padding(horizontal = m.space16, vertical = m.space14),
                        horizontalArrangement = Arrangement.spacedBy(m.space14),
                    ) {
                        StepNumber(i + 1, c.tint, c.tintText)
                        Text(stringResource(step), style = t.body, color = c.text, modifier = Modifier.weight(1f).padding(top = m.space4))
                    }
                }
            }
            QaflNote(QaflIcons.Shield, stringResource(R.string.howto_note_title), stringResource(R.string.howto_note))
            QaflButton(stringResource(R.string.first_run_open), onOpen, Modifier.fillMaxWidth().padding(top = m.space4), icon = QaflIcons.File)
        }
    }
}

/** The round number of a step. It keeps its size, so its number does too; the words beside it grow with the text. */
@Composable
internal fun StepNumber(number: Int, fill: Color, ink: Color) {
    val m = Qafl.metrics
    val size = with(LocalDensity.current) { m.space14.toSp() }
    Box(Modifier.size(m.stepBadge).clip(CircleShape).background(fill), contentAlignment = Alignment.Center) {
        Text(number.toString(), style = Qafl.type.bodySmallStrong.copy(fontSize = size, lineHeight = size), color = ink)
    }
}

/** What Create vault shows; strength comes from the Rust core as the user types. */
data class CreateVaultState(
    val quality: PasswordQuality? = null,
    val working: Boolean = false,
    val error: String? = null,
)

/**
 * Create a new vault (MOBILE.md §5.8): a name, a master password with a strength meter. The person
 * builds the lock on the door above (DESIGN.md §14.2): the first pin drops when the password is
 * strong, the second when it was typed again. Creating the vault opens that same door.
 */
@Composable
fun CreateVaultScreen(
    state: CreateVaultState,
    onPasswordChanged: (String) -> Unit,
    onCreate: (name: String, password: ByteArray) -> Unit,
    onBack: () -> Unit,
) {
    val c = Qafl.colors
    val t = Qafl.type
    val m = Qafl.metrics
    var name by rememberSaveable { mutableStateOf("") }
    // Keep master passwords in memory only, never in savedInstanceState.
    var password by remember { mutableStateOf("") }
    var confirm by remember { mutableStateOf("") }
    var show by rememberSaveable { mutableStateOf(false) }
    // Half of the right password is no mistake yet: it is only said to differ once it does, or when
    // the button is pressed.
    var asked by remember { mutableStateOf(false) }
    val mismatch = confirm.isNotEmpty() && confirm != password && (asked || !password.startsWith(confirm))
    val filled = name.isNotBlank() && password.isNotEmpty() && confirm.isNotEmpty() && !state.working

    val lock = rememberDoor()
    val still = Qafl.reducedMotion
    val strong = password.isNotEmpty() && (state.quality == PasswordQuality.GOOD || state.quality == PasswordQuality.EXCELLENT)
    val repeated = strong && confirm == password
    LaunchedEffect(strong, state.working) { if (!state.working) lock.movePin(right = true, home = strong, still = still) }
    LaunchedEffect(repeated, state.working) { if (!state.working) lock.movePin(right = false, home = repeated, still = still) }
    LaunchedEffect(state.working) { if (state.working && !still) lock.waitForKey() }
    DoorShows(lock) { hang() }
    DoorSystemBars(navigation = false)

    Column(Modifier.fillMaxSize().background(c.screen)) {
        // It stays in place while the form scrolls under the keyboard, so the pins can be seen to drop.
        Door(lock, Modifier.fillMaxWidth()) {
            Box(
                Modifier
                    .fillMaxWidth()
                    .windowInsetsPadding(WindowInsets.safeDrawing.only(WindowInsetsSides.Top + WindowInsetsSides.Horizontal))
                    .padding(horizontal = m.screenHorizontal, vertical = m.space12),
            ) {
                GhostIconButton(QaflIcons.Back, stringResource(R.string.back), Qafl.door.text, onBack, size = m.iconBar, directional = true)
                // The back arrow stands on the bolt.
                DoorMarkPlace(lock, m.doorMarkCreate, Modifier.align(Alignment.TopCenter).padding(top = m.space4))
            }
        }
        Column(
            Modifier
                .weight(1f)
                .windowInsetsPadding(WindowInsets.safeDrawing.only(WindowInsetsSides.Bottom + WindowInsetsSides.Horizontal))
                .imePadding()
                .verticalScroll(rememberScrollState())
                .padding(horizontal = m.screenHorizontal, vertical = m.screenVertical),
            verticalArrangement = Arrangement.spacedBy(m.space14),
        ) {
            Text(stringResource(R.string.create_title), style = t.hero, color = c.text, modifier = Modifier.semantics { heading() })
            Text(stringResource(R.string.create_sub), style = t.subtitle, color = c.textSecondary)
            InputField(stringResource(R.string.create_name), name, { name = it }, QaflIcons.Vault)
            InputField(
                stringResource(R.string.unlock_master_password),
                password,
                {
                    password = it
                    asked = false
                    onPasswordChanged(it)
                },
                QaflIcons.Lock,
                secret = !show,
                ltr = true,
                mono = true,
                trailing = {
                    GhostIconButton(
                        if (show) QaflIcons.EyeOff else QaflIcons.Eye,
                        stringResource(if (show) R.string.hide else R.string.show),
                        c.textSecondary,
                        { show = !show },
                    )
                },
            )
            StrengthMeter(state.quality, password.isNotEmpty())
            InputField(
                stringResource(R.string.create_confirm),
                confirm,
                {
                    confirm = it
                    asked = false
                },
                QaflIcons.Lock,
                secret = !show,
                ltr = true,
                mono = true,
                error = mismatch,
            )
            if (mismatch) {
                Text(
                    stringResource(R.string.create_mismatch),
                    style = t.caption,
                    color = c.danger,
                    modifier = Modifier.semantics { liveRegion = LiveRegionMode.Polite },
                )
            }
            if (state.error != null) {
                Text(
                    state.error,
                    style = t.caption,
                    color = c.danger,
                    modifier = Modifier.semantics { liveRegion = LiveRegionMode.Assertive },
                )
            }
            Text(stringResource(R.string.create_note), style = t.bodySmall, color = c.textSecondary)
            QaflButton(
                text = stringResource(R.string.create_choose_place),
                onClick = {
                    if (filled) {
                        if (confirm == password) {
                            onCreate(name.trim(), password.encodeToByteArray())
                        } else {
                            asked = true
                        }
                    }
                },
                modifier = Modifier.fillMaxWidth(),
                icon = QaflIcons.File,
                enabled = filled && !mismatch,
                loading = state.working,
            )
        }
    }
}

@Composable
private fun StrengthMeter(quality: PasswordQuality?, visible: Boolean) {
    val c = Qafl.colors
    val m = Qafl.metrics
    if (!visible || quality == null) return
    val (level, word, color) = when (quality) {
        PasswordQuality.EXCELLENT -> Triple(4, stringResource(R.string.strength_strong), c.accent)
        PasswordQuality.GOOD -> Triple(3, stringResource(R.string.strength_good), c.accent)
        PasswordQuality.WEAK -> Triple(2, stringResource(R.string.strength_weak), c.attentionText)
        PasswordQuality.POOR, PasswordQuality.BAD -> Triple(1, stringResource(R.string.strength_very_weak), c.danger)
    }
    Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(m.space6)) {
        for (i in 1..4) {
            Box(
                Modifier
                    .weight(1f)
                    .height(m.strengthBarHeight)
                    .clip(RoundedCornerShape(m.radiusXs))
                    .background(if (i <= level) color else c.hairline),
            )
        }
        Text(word, style = Qafl.type.label, color = if (color == c.accent) c.tintText else color, modifier = Modifier.padding(start = m.space6))
    }
}

@Composable
internal fun InputField(
    label: String,
    value: String,
    onChange: (String) -> Unit,
    icon: ImageVector,
    secret: Boolean = false,
    ltr: Boolean = false,
    mono: Boolean = false,
    error: Boolean = false,
    imeAction: ImeAction = ImeAction.Next,
    onSubmit: (() -> Unit)? = null,
    trailing: (@Composable () -> Unit)? = null,
) {
    val c = Qafl.colors
    val t = Qafl.type
    val m = Qafl.metrics
    val rtl = LocalLayoutDirection.current == LayoutDirection.Rtl
    val shape = RoundedCornerShape(m.radiusInput)
    var focused by remember { mutableStateOf(false) }
    val borderColor = when {
        error -> c.danger
        focused -> c.accent
        else -> c.inputBorder
    }
    Row(
        Modifier
            .fillMaxWidth()
            .heightIn(min = m.inputHeight)
            .clip(shape)
            .background(c.card)
            .border(if (focused || error) m.borderStrong else m.borderThin, borderColor, shape)
            .padding(start = m.space16, end = if (trailing != null) m.space4 else m.space16),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(m.space10),
    ) {
        QIcon(icon, c.textSecondary)
        Box(Modifier.weight(1f), contentAlignment = Alignment.CenterStart) {
            if (value.isEmpty()) {
                Text(
                    label,
                    style = t.body,
                    color = c.textSecondary,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                    modifier = Modifier.clearAndSetSemantics {},
                )
            }
            BasicTextField(
                value = value,
                onValueChange = onChange,
                singleLine = true,
                textStyle = (if (mono && !secret) t.secret else t.body).copy(
                    color = c.text,
                    textDirection = if (ltr || secret) TextDirection.Ltr else TextDirection.Content,
                    textAlign = if (rtl) TextAlign.Right else TextAlign.Left,
                ),
                cursorBrush = SolidColor(c.accent),
                visualTransformation = if (secret) PasswordVisualTransformation() else VisualTransformation.None,
                keyboardOptions = KeyboardOptions(
                    keyboardType = if (secret) KeyboardType.Password else KeyboardType.Text,
                    imeAction = imeAction,
                    autoCorrectEnabled = !secret && !ltr,
                ),
                keyboardActions = KeyboardActions(
                    onGo = { onSubmit?.invoke() },
                    onDone = { onSubmit?.invoke() },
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
        trailing?.invoke()
    }
}

const val FIRST_RUN_TITLE_TAG = "first-run-title"
