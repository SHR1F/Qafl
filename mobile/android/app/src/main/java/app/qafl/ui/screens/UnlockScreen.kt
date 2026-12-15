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

import androidx.compose.animation.core.Animatable
import androidx.compose.animation.core.tween
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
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
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.LiveRegionMode
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.liveRegion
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
import app.qafl.R
import app.qafl.ui.components.Crest
import app.qafl.ui.components.DirectionalIcon
import app.qafl.ui.components.QIcon
import app.qafl.ui.components.QaflButton
import app.qafl.ui.components.QaflHaptic
import app.qafl.ui.components.QaflIcons
import app.qafl.ui.components.focusRing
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
 * Unlock (redesign spec §1.2, polish guide C): the logo, "Unlock Qafl", the vault, and one
 * password field with the unlock arrow inside it. The keyboard opens at once; a wrong
 * password shakes the field once and keeps what was typed; the key derivation shows as a
 * spinner in the arrow, so nothing else on the screen moves.
 */
@Composable
fun UnlockScreen(
    state: UnlockUiState,
    onPassword: (ByteArray) -> Unit,
    onBiometric: () -> Unit,
    onChooseKeyFile: () -> Unit,
    onSwitchVault: () -> Unit,
    onFindAgain: () -> Unit = {},
) {
    val c = Qafl.colors
    val t = Qafl.type
    val m = Qafl.metrics
    val reducedMotion = Qafl.reducedMotion
    val haptic = rememberQaflHaptics()
    // Keep the master password in memory only; never persist it into savedInstanceState.
    var password by remember { mutableStateOf("") }
    var focused by remember { mutableStateOf(false) }
    val focus = remember { FocusRequester() }
    val shake = remember { Animatable(0f) }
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

    Box(Modifier.fillMaxSize().background(c.screen)) {
        BoxWithConstraints(Modifier.fillMaxSize().safeDrawingPadding()) {
            // The logo sits in the top third; a fixed minimum lets the page scroll at 200 % text.
            val top: Dp = (maxHeight * 0.1f).coerceIn(m.space32, m.space68)
            Column(
                Modifier
                    .fillMaxSize()
                    .imePadding()
                    .verticalScroll(rememberScrollState())
                    .padding(horizontal = m.space24)
                    .padding(top = top, bottom = m.space20),
                horizontalAlignment = Alignment.CenterHorizontally,
            ) {
                Crest(m.crestHero)
                Text(
                    stringResource(R.string.unlock_title),
                    style = t.hero,
                    color = c.text,
                    textAlign = TextAlign.Center,
                    modifier = Modifier.padding(top = m.space28).semantics { heading() },
                )
                // One line: a long name ends in "…" instead of wrapping or breaking a word.
                Text(
                    state.vaultName,
                    style = t.subtitle.trackedFor(state.vaultName),
                    color = c.textSecondary,
                    textAlign = TextAlign.Center,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                    modifier = Modifier.fillMaxWidth().padding(top = m.space6).testTag(UNLOCK_VAULT_NAME_TAG),
                )
                if (state.meta != null) {
                    Row(
                        Modifier.padding(top = m.space4),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(m.space6),
                    ) {
                        QIcon(QaflIcons.Sync, c.textSecondary, size = m.iconSmall)
                        Text(state.meta, style = t.caption, color = c.textSecondary, textAlign = TextAlign.Center)
                    }
                }
                Spacer(Modifier.height(m.space40))

                // The master password field, with the unlock arrow inside it.
                val shakePx = with(LocalDensity.current) { shake.value.dp.roundToPx() }
                val fieldLabel = stringResource(R.string.unlock_master_password)
                val fieldShape = RoundedCornerShape(m.radiusField)
                val borderColor = when {
                    state.error != null -> c.danger
                    focused -> c.accent
                    else -> c.inputBorder
                }
                Row(
                    Modifier
                        .offset { IntOffset(shakePx, 0) }
                        .fillMaxWidth()
                        .heightIn(min = m.editBoxHeight)
                        .clip(fieldShape)
                        .background(c.card)
                        .border(if (focused || state.error != null) m.focusRingWidth else m.borderThin, borderColor, fieldShape)
                        .padding(start = m.space18, end = m.space6),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(m.space10),
                ) {
                    Box(Modifier.weight(1f), contentAlignment = Alignment.CenterStart) {
                        if (password.isEmpty()) {
                            Text(fieldLabel, style = t.body, color = c.textSecondary, maxLines = 1, overflow = TextOverflow.Ellipsis)
                        }
                        BasicTextField(
                            value = password,
                            onValueChange = { password = it },
                            enabled = !state.working,
                            singleLine = true,
                            textStyle = t.secretDots.copy(color = c.text, textDirection = TextDirection.Ltr),
                            cursorBrush = SolidColor(c.accent),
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
                                .onFocusChanged { focused = it.isFocused || it.hasFocus }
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
                            .focusRing(m.radiusSquareButton)
                            .clip(RoundedCornerShape(m.radiusSquareButton))
                            .background(if (canSubmit || state.working) c.accent else c.disabledContainer)
                            .clickable(enabled = canSubmit, role = Role.Button, onClickLabel = goLabel) { submit() }
                            .semantics { contentDescription = goLabel },
                        contentAlignment = Alignment.Center,
                    ) {
                        if (state.working) {
                            CircularProgressIndicator(color = c.onAccent, strokeWidth = m.progressStroke, modifier = Modifier.size(m.icon))
                        } else {
                            DirectionalIcon(QaflIcons.Arrow, if (canSubmit) c.onAccent else c.disabledContent)
                        }
                    }
                }
                // One line under the field that never changes height: the label, the progress
                // note, or the error.
                val (line, lineColor, mode) = when {
                    state.error != null -> Triple(state.error, c.danger, LiveRegionMode.Assertive)
                    state.working -> Triple(stringResource(R.string.unlock_opening), c.textSecondary, LiveRegionMode.Polite)
                    state.permissionLost -> Triple(stringResource(R.string.error_permission_lost), c.danger, LiveRegionMode.Polite)
                    else -> Triple(stringResource(R.string.skeleton_line), c.textSecondary, LiveRegionMode.Polite)
                }
                Text(
                    line,
                    style = t.caption,
                    color = lineColor,
                    modifier = Modifier
                        .fillMaxWidth()
                        .heightIn(min = m.space40)
                        .padding(start = m.space4, end = m.space4, top = m.space8)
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
                    )
                }

                if (state.usesKeyFile) {
                    Row(
                        Modifier
                            .fillMaxWidth()
                            .heightIn(min = m.minTouchTarget)
                            .focusRing(m.radiusInput)
                            .clip(RoundedCornerShape(m.radiusInput))
                            .background(c.card)
                            .border(m.borderThin, c.hairline, RoundedCornerShape(m.radiusInput))
                            .clickable(role = Role.Button, onClick = onChooseKeyFile)
                            .padding(horizontal = m.space18),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(m.space10),
                    ) {
                        QIcon(QaflIcons.Key, c.textSecondary)
                        Text(
                            state.keyFileName ?: stringResource(R.string.unlock_choose_key_file),
                            style = t.body,
                            color = if (state.keyFileName != null) c.text else c.tintText,
                            maxLines = 1,
                            overflow = TextOverflow.Ellipsis,
                            modifier = Modifier.weight(1f),
                        )
                    }
                }

                if (state.biometricReady) {
                    val label = stringResource(R.string.unlock_use_fingerprint)
                    Column(
                        Modifier
                            .padding(top = m.space24)
                            .focusRing(m.radiusCard)
                            .clip(RoundedCornerShape(m.radiusCard))
                            .clickable(role = Role.Button, onClickLabel = label, onClick = onBiometric)
                            .padding(horizontal = m.space16, vertical = m.space10)
                            .semantics { contentDescription = label },
                        horizontalAlignment = Alignment.CenterHorizontally,
                        verticalArrangement = Arrangement.spacedBy(m.space10),
                    ) {
                        Box(
                            Modifier.size(m.tileSizeHero).clip(CircleShape).background(c.tint),
                            contentAlignment = Alignment.Center,
                        ) { QIcon(QaflIcons.Fingerprint, c.tintText, size = m.space32) }
                        Text(label, style = t.bodySmallStrong, color = c.tintText)
                    }
                }

                Spacer(Modifier.height(m.space24))
                Row(horizontalArrangement = Arrangement.spacedBy(m.space8)) {
                    TextLink(stringResource(R.string.unlock_switch_vault), onSwitchVault)
                    if (!state.usesKeyFile) TextLink(stringResource(R.string.unlock_use_key_file), onChooseKeyFile)
                }
            }
        }
    }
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
