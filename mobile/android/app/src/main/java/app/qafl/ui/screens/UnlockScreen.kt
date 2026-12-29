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

import android.app.Activity
import android.content.ContextWrapper
import androidx.compose.animation.core.Animatable
import androidx.compose.animation.core.tween
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawingPadding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.focus.onFocusChanged
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalView
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.LiveRegionMode
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.liveRegion
import androidx.compose.ui.semantics.paneTitle
import androidx.compose.ui.semantics.password
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextDirection
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.dp
import androidx.core.view.WindowCompat
import app.qafl.R
import app.qafl.ui.components.Bolt
import app.qafl.ui.components.DirectionalIcon
import app.qafl.ui.components.DoorMark
import app.qafl.ui.components.QIcon
import app.qafl.ui.components.QaflButton
import app.qafl.ui.components.QaflHaptic
import app.qafl.ui.components.QaflIcons
import app.qafl.ui.components.boltShape
import app.qafl.ui.components.focusRing
import app.qafl.ui.components.lattice
import app.qafl.ui.components.rememberQaflHaptics
import app.qafl.ui.theme.Qafl
import app.qafl.ui.theme.trackedFor

/** What Unlock shows (MOBILE.md §5.1). Strings are already translated. */
data class UnlockUiState(
    val vaultName: String,
    /** "Updated 2 min ago · Google Drive", or null. */
    val meta: String?,
    val biometricReady: Boolean,
    val usesKeyFile: Boolean,
    val keyFileName: String? = null,
    val working: Boolean = false,
    val error: String? = null,
    /** Changes on every failed attempt, so the field shakes each time. */
    val errorCount: Int = 0,
    /** True when Android no longer holds a persisted read permission for this file. */
    val permissionLost: Boolean = false,
    /** File name shown in the one-tap relink action when [permissionLost] is true. */
    val fileName: String = "",
)

/**
 * Unlock (DESIGN.md §18): the closed door. The vault's name, the big ق with its bolt over the two
 * dots, and one password field with the arrow inside it. The keyboard opens at once and the mark
 * gives way to it; a wrong password shakes the field once and keeps what was typed; while the key
 * is worked out the bolt is half drawn, so nothing else on the screen moves.
 */
@OptIn(ExperimentalLayoutApi::class)
@Composable
fun UnlockScreen(
    state: UnlockUiState,
    onPassword: (ByteArray) -> Unit,
    onBiometric: () -> Unit,
    onChooseKeyFile: () -> Unit,
    onSwitchVault: () -> Unit,
    onFindAgain: () -> Unit = {},
) {
    val door = Qafl.door
    val t = Qafl.type
    val m = Qafl.metrics
    val reducedMotion = Qafl.reducedMotion
    val haptic = rememberQaflHaptics()
    // Keep the master password in memory only; never persist it into savedInstanceState.
    var password by remember { mutableStateOf("") }
    var focused by remember { mutableStateOf(false) }
    val focus = remember { FocusRequester() }
    val shake = remember { Animatable(0f) }
    DoorSystemBars(navigation = true)
    LaunchedEffect(Unit) { runCatching { focus.requestFocus() } }
    LaunchedEffect(state.errorCount) {
        if (state.errorCount > 0 && state.error != null) {
            haptic(QaflHaptic.Reject)
            if (!reducedMotion) {
                for (x in listOf(10f, -8f, 6f, -4f, 0f)) shake.animateTo(x, tween(m.motionShakeStepMs))
            }
        }
    }
    val canSubmit = !state.working && (password.isNotEmpty() || state.usesKeyFile)
    val submit = { if (canSubmit) onPassword(password.encodeToByteArray()) }
    val screenTitle = stringResource(R.string.unlock_title)

    Box(Modifier.fillMaxSize().background(door.surface).semantics { paneTitle = screenTitle }) {
        // Its own layer, so the breathing bolt never redraws it.
        Box(Modifier.matchParentSize().lattice(door.text.copy(alpha = 0.05f)))
        BoxWithConstraints(Modifier.fillMaxSize().safeDrawingPadding().imePadding()) {
            // The mark takes what the keyboard leaves; below its smallest size the page scrolls.
            val mark: Dp = (maxHeight * 0.28f).coerceIn(m.doorMarkMin, m.doorMarkMax)
            Column(
                Modifier
                    .fillMaxSize()
                    .verticalScroll(rememberScrollState())
                    .heightIn(min = maxHeight)
                    .padding(horizontal = m.space24)
                    .padding(top = m.space12, bottom = m.space12),
                horizontalAlignment = Alignment.CenterHorizontally,
                verticalArrangement = Arrangement.SpaceBetween,
            ) {
                Column(horizontalAlignment = Alignment.CenterHorizontally) {
                    val switchLabel = stringResource(R.string.unlock_switch_vault)
                    val nameShape = RoundedCornerShape(m.radiusIconButton)
                    Row(
                        Modifier
                            .heightIn(min = m.minTouchTarget)
                            .focusRing(nameShape)
                            .clip(nameShape)
                            .clickable(role = Role.Button, onClickLabel = switchLabel, onClick = onSwitchVault)
                            .padding(horizontal = m.space12),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(m.space6),
                    ) {
                        // One line: a long name ends in "…" instead of wrapping or breaking a word.
                        Text(
                            state.vaultName,
                            style = t.screenTitle.trackedFor(state.vaultName),
                            color = door.text,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis,
                            modifier = Modifier.weight(1f, fill = false).semantics { heading() }.testTag(UNLOCK_VAULT_NAME_TAG),
                        )
                        QIcon(QaflIcons.Down, door.soft, size = m.iconSmall)
                    }
                    if (state.meta != null) {
                        Text(state.meta, style = t.caption, color = door.soft, textAlign = TextAlign.Center)
                    }
                }

                DoorMark(
                    bolt = if (state.working) Bolt.Half else Bolt.Closed,
                    height = mark,
                    busy = state.working,
                    modifier = Modifier.padding(vertical = m.space12),
                )

                Column(horizontalAlignment = Alignment.CenterHorizontally) {
                    PasswordField(
                        password = password,
                        onChange = { password = it },
                        state = state,
                        focused = focused,
                        onFocused = { focused = it },
                        focus = focus,
                        shake = shake.value,
                        canSubmit = canSubmit,
                        submit = submit,
                    )
                    // One line under the field that never changes height: the label, the progress
                    // note, or the error.
                    val (line, lineColor, mode) = when {
                        state.error != null -> Triple(state.error, door.error, LiveRegionMode.Assertive)
                        state.working -> Triple(stringResource(R.string.unlock_opening), door.soft, LiveRegionMode.Polite)
                        state.permissionLost -> Triple(stringResource(R.string.error_permission_lost), door.error, LiveRegionMode.Polite)
                        else -> Triple(stringResource(R.string.skeleton_line), door.soft, LiveRegionMode.Polite)
                    }
                    Text(
                        line,
                        style = t.bodySmall,
                        color = lineColor,
                        textAlign = TextAlign.Center,
                        modifier = Modifier
                            .fillMaxWidth()
                            .heightIn(min = m.space40)
                            .padding(start = m.space4, end = m.space4, top = m.space10)
                            .testTag(UNLOCK_MESSAGE_TAG)
                            .semantics { liveRegion = mode },
                    )

                    if (state.permissionLost) {
                        val targetName = state.fileName.ifBlank { state.vaultName }
                        QaflButton(
                            text = stringResource(R.string.unlock_find_again, targetName),
                            onClick = onFindAgain,
                            modifier = Modifier
                                .fillMaxWidth()
                                .padding(top = m.space8, bottom = m.space8)
                                .testTag(UNLOCK_FIND_AGAIN_TAG),
                            icon = QaflIcons.File,
                            enabled = !state.working,
                            onDoor = true,
                        )
                    }

                    FlowRow(
                        horizontalArrangement = Arrangement.spacedBy(m.space6, Alignment.CenterHorizontally),
                        verticalArrangement = Arrangement.spacedBy(m.space6),
                    ) {
                        if (state.biometricReady) {
                            DoorAction(QaflIcons.Fingerprint, stringResource(R.string.unlock_use_fingerprint), onBiometric)
                        }
                        val keyFile = state.keyFileName.takeIf { state.usesKeyFile }
                        DoorAction(
                            QaflIcons.Key,
                            keyFile ?: stringResource(if (state.usesKeyFile) R.string.unlock_choose_key_file else R.string.unlock_use_key_file),
                            onChooseKeyFile,
                        )
                    }
                }
            }
        }
    }
}

/** The master password field: cream paper on the door, shaped like the bolt, with the arrow at its round end. */
@Composable
private fun PasswordField(
    password: String,
    onChange: (String) -> Unit,
    state: UnlockUiState,
    focused: Boolean,
    onFocused: (Boolean) -> Unit,
    focus: FocusRequester,
    shake: Float,
    canSubmit: Boolean,
    submit: () -> Unit,
) {
    val door = Qafl.door
    val t = Qafl.type
    val m = Qafl.metrics
    val shakePx = with(LocalDensity.current) { shake.dp.roundToPx() }
    val fieldLabel = stringResource(R.string.unlock_master_password)
    val shape = boltShape(m.radiusBoltField)
    val ring = when {
        state.error != null -> door.errorRing
        focused -> door.pin
        else -> Color.Transparent
    }
    Row(
        Modifier
            .offset { IntOffset(shakePx, 0) }
            .fillMaxWidth()
            .heightIn(min = m.editBoxHeight)
            .clip(shape)
            .background(door.field)
            .border(m.borderStrong, ring, shape)
            .padding(start = m.space18, end = m.space6),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(m.space10),
    ) {
        Box(Modifier.weight(1f), contentAlignment = Alignment.CenterStart) {
            if (password.isEmpty()) {
                Text(fieldLabel, style = t.body, color = door.fieldHint, maxLines = 1, overflow = TextOverflow.Ellipsis)
            }
            BasicTextField(
                value = password,
                onValueChange = onChange,
                enabled = !state.working,
                singleLine = true,
                textStyle = t.secretDots.copy(color = door.fieldText, textDirection = TextDirection.Ltr),
                cursorBrush = SolidColor(door.go),
                visualTransformation = PasswordVisualTransformation(),
                keyboardOptions = KeyboardOptions(
                    keyboardType = KeyboardType.Password,
                    imeAction = ImeAction.Go,
                    autoCorrectEnabled = false,
                ),
                keyboardActions = KeyboardActions(onGo = { submit() }),
                modifier = Modifier
                    .fillMaxWidth()
                    .focusRequester(focus)
                    .onFocusChanged { onFocused(it.isFocused || it.hasFocus) }
                    .testTag(UNLOCK_FIELD_TAG)
                    .semantics {
                        contentDescription = fieldLabel
                        password()
                    },
            )
        }
        val goLabel = stringResource(R.string.unlock_go)
        Box(
            Modifier
                .size(m.minTouchTarget)
                .focusRing(CircleShape)
                .clip(CircleShape)
                .background(door.go.copy(alpha = if (canSubmit || state.working) 1f else 0.18f))
                .clickable(enabled = canSubmit, role = Role.Button, onClickLabel = goLabel) { submit() }
                .semantics { contentDescription = goLabel },
            contentAlignment = Alignment.Center,
        ) {
            if (state.working) {
                CircularProgressIndicator(color = door.onGo, strokeWidth = m.progressStroke, modifier = Modifier.size(m.icon))
            } else {
                DirectionalIcon(QaflIcons.Arrow, if (canSubmit) door.onGo else door.fieldHint)
            }
        }
    }
}

/** A quiet action at the bottom of the door. */
@Composable
private fun DoorAction(icon: ImageVector, text: String, onClick: () -> Unit) {
    val door = Qafl.door
    val m = Qafl.metrics
    val shape = RoundedCornerShape(m.radiusSquareButton)
    Row(
        Modifier
            .heightIn(min = m.minTouchTarget)
            .focusRing(shape)
            .clip(shape)
            .clickable(role = Role.Button, onClick = onClick)
            .padding(horizontal = m.space14),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(m.space8),
    ) {
        QIcon(icon, door.soft)
        Text(text, style = Qafl.type.bodySmallStrong, color = door.soft, maxLines = 1, overflow = TextOverflow.Ellipsis)
    }
}

/**
 * Light clock and battery over the door, and the theme's own again when it is gone. [navigation]
 * covers the bottom bar too, for a door that fills the screen.
 */
@Composable
internal fun DoorSystemBars(navigation: Boolean) {
    val view = LocalView.current
    val dark = Qafl.colors.isDark
    fun paint(light: Boolean) {
        val window = generateSequence(view.context) { (it as? ContextWrapper)?.baseContext }
            .filterIsInstance<Activity>().firstOrNull()?.window ?: return
        WindowCompat.getInsetsController(window, view).apply {
            isAppearanceLightStatusBars = light
            if (navigation) isAppearanceLightNavigationBars = light
        }
    }
    // After the activity has set the theme's bars, which it does in an effect of its own.
    LaunchedEffect(view, dark, navigation) { paint(light = false) }
    DisposableEffect(view, dark, navigation) { onDispose { paint(light = !dark) } }
}

@Composable
internal fun TextLink(text: String, onClick: () -> Unit, modifier: Modifier = Modifier) {
    val m = Qafl.metrics
    Text(
        text,
        style = Qafl.type.bodySmallStrong,
        color = Qafl.colors.tintText,
        modifier = modifier
            .focusRing(m.radiusIconButton)
            .clip(RoundedCornerShape(m.radiusIconButton))
            .clickable(role = Role.Button, onClick = onClick)
            .heightIn(min = m.minTouchTarget)
            .padding(horizontal = m.space12, vertical = m.space14),
    )
}

const val UNLOCK_VAULT_NAME_TAG = "unlock-vault-name"
const val UNLOCK_FIELD_TAG = "unlock-field"
const val UNLOCK_MESSAGE_TAG = "unlock-message"
const val UNLOCK_FIND_AGAIN_TAG = "unlock-find-again"
