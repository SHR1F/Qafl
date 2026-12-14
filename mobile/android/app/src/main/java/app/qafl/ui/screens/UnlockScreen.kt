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

import app.qafl.ui.theme.trackedFor
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.text.style.TextOverflow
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
import androidx.compose.foundation.layout.fillMaxHeight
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
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.LiveRegionMode
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.liveRegion
import androidx.compose.ui.semantics.password
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.input.KeyboardType
import androidx.compose.ui.text.input.PasswordVisualTransformation
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.IntOffset
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import app.qafl.R
import app.qafl.ui.components.Crest
import app.qafl.ui.components.DirectionalIcon
import app.qafl.ui.components.QIcon
import app.qafl.ui.components.QaflIcons
import app.qafl.ui.components.lattice
import app.qafl.ui.theme.Qafl
import kotlin.math.roundToInt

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
)

@Composable
fun UnlockScreen(
    state: UnlockUiState,
    onPassword: (ByteArray) -> Unit,
    onBiometric: () -> Unit,
    onChooseKeyFile: () -> Unit,
    onSwitchVault: () -> Unit,
) {
    val c = Qafl.colors
    val t = Qafl.type
    var password by rememberSaveable { mutableStateOf("") }
    val shake = remember { Animatable(0f) }
    LaunchedEffect(state.errorCount) {
        if (state.errorCount > 0) {
            password = ""
            for (x in listOf(10f, -8f, 6f, -4f, 0f)) shake.animateTo(x, tween(40))
        }
    }
    val submit = {
        if (!state.working && (password.isNotEmpty() || state.usesKeyFile)) {
            val bytes = password.encodeToByteArray()
            password = ""
            onPassword(bytes)
        }
    }
    Box(Modifier.fillMaxSize().background(c.screen)) {
        Box(Modifier.fillMaxWidth().fillMaxHeight(0.55f).lattice(c.lattice))
        BoxWithConstraints(Modifier.fillMaxSize().safeDrawingPadding()) {
        // The two flexible gaps of the mockup, fixed sizes so the page can scroll at 200 % text.
        val gap = ((maxHeight - 600.dp) / 2).coerceAtLeast(32.dp)
        Column(
            Modifier
                .fillMaxSize()
                .imePadding()
                .verticalScroll(rememberScrollState())
                .padding(horizontal = 28.dp)
                .padding(top = 68.dp, bottom = 20.dp),
            horizontalAlignment = Alignment.CenterHorizontally,
        ) {
            Crest(78.dp)
            // One line: a long name ends in "…" instead of wrapping or breaking a word.
            Text(
                state.vaultName,
                style = t.hero.copy(fontSize = 30.sp, letterSpacing = (-0.5).sp).trackedFor(state.vaultName),
                color = c.text,
                textAlign = TextAlign.Center,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
                modifier = Modifier.fillMaxWidth().padding(top = 26.dp).testTag(UNLOCK_VAULT_NAME_TAG),
            )
            if (state.meta != null) {
                Row(
                    Modifier.padding(top = 6.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(6.dp),
                ) {
                    QIcon(QaflIcons.Sync, c.textSecondary, size = 14.dp)
                    Text(state.meta, style = t.subtitle, color = c.textSecondary, textAlign = TextAlign.Center)
                }
            }
            Spacer(Modifier.height(gap))
            if (state.biometricReady) {
                val label = stringResource(R.string.unlock_touch)
                Box(
                    Modifier
                        .size(162.dp)
                        .clip(CircleShape)
                        .clickable(role = Role.Button, onClickLabel = label, onClick = onBiometric)
                        .semantics { contentDescription = label },
                    contentAlignment = Alignment.Center,
                ) {
                    Box(Modifier.size(162.dp).border(1.dp, c.hairline, CircleShape))
                    Box(Modifier.size(160.dp).clip(CircleShape).background(c.tint))
                    Box(
                        Modifier
                            .size(136.dp)
                            .clip(CircleShape)
                            .background(c.card)
                            .border(1.5.dp, c.hairline, CircleShape),
                        contentAlignment = Alignment.Center,
                    ) {
                        QIcon(QaflIcons.Fingerprint, c.accent, size = 60.dp)
                    }
                }
                Text(label, style = t.bodyStrong.copy(fontSize = 18.sp), color = c.text, modifier = Modifier.padding(top = 18.dp))
            } else {
                Box(
                    Modifier.size(96.dp).clip(CircleShape).background(c.tint),
                    contentAlignment = Alignment.Center,
                ) { QIcon(QaflIcons.Lock, c.tintText, size = 36.dp) }
                Text(
                    stringResource(R.string.unlock_enter_password),
                    style = t.bodyStrong.copy(fontSize = 18.sp),
                    color = c.text,
                    modifier = Modifier.padding(top = 18.dp),
                )
            }
            Text(
                stringResource(R.string.skeleton_line),
                style = t.caption.copy(fontSize = 14.sp, lineHeight = 20.sp),
                color = c.textSecondary,
                textAlign = TextAlign.Center,
                modifier = Modifier.padding(top = 6.dp),
            )
            Spacer(Modifier.height(gap))

            // The master password field, always visible.
            val shakePx = with(LocalDensity.current) { shake.value.dp.roundToPx() }
            val fieldLabel = stringResource(R.string.unlock_master_password)
            Row(
                Modifier
                    .offset { IntOffset(shakePx, 0) }
                    .fillMaxWidth()
                    .heightIn(min = 56.dp)
                    .clip(RoundedCornerShape(18.dp))
                    .background(c.card)
                    .border(1.dp, if (state.error != null) c.danger else c.inputBorder, RoundedCornerShape(18.dp))
                    .padding(start = 18.dp, end = 7.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(10.dp),
            ) {
                QIcon(QaflIcons.Lock, c.textSecondary)
                Box(Modifier.weight(1f), contentAlignment = Alignment.CenterStart) {
                    if (password.isEmpty()) Text(fieldLabel, style = t.body, color = c.textSecondary, maxLines = 1)
                    BasicTextField(
                        value = password,
                        onValueChange = { password = it },
                        enabled = !state.working,
                        singleLine = true,
                        textStyle = t.body.copy(color = c.text, letterSpacing = 2.sp),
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
                            .semantics {
                                contentDescription = fieldLabel
                                password()
                            },
                    )
                }
                val goLabel = stringResource(R.string.unlock_go)
                Box(
                    Modifier
                        .size(42.dp)
                        .clip(RoundedCornerShape(13.dp))
                        .background(c.accent)
                        .clickable(enabled = !state.working, role = Role.Button, onClickLabel = goLabel) { submit() }
                        .semantics { contentDescription = goLabel },
                    contentAlignment = Alignment.Center,
                ) {
                    if (state.working) {
                        CircularProgressIndicator(color = c.onAccent, strokeWidth = 2.dp, modifier = Modifier.size(20.dp))
                    } else {
                        DirectionalIcon(QaflIcons.Arrow, c.onAccent)
                    }
                }
            }
            if (state.working) {
                // Shown at once, so a slow key derivation never looks stuck.
                Text(
                    stringResource(R.string.unlock_opening),
                    style = t.caption.copy(fontSize = 14.sp, lineHeight = 20.sp),
                    color = c.textSecondary,
                    textAlign = TextAlign.Center,
                    modifier = Modifier
                        .padding(top = 10.dp)
                        .semantics { liveRegion = LiveRegionMode.Polite },
                )
            }
            if (state.error != null) {
                Text(
                    state.error,
                    style = t.caption.copy(fontSize = 14.sp, lineHeight = 20.sp),
                    color = c.danger,
                    textAlign = TextAlign.Center,
                    modifier = Modifier
                        .padding(top = 10.dp)
                        .semantics { liveRegion = LiveRegionMode.Assertive },
                )
            }
            if (state.usesKeyFile) {
                Row(
                    Modifier
                        .padding(top = 10.dp)
                        .fillMaxWidth()
                        .heightIn(min = 48.dp)
                        .clip(RoundedCornerShape(16.dp))
                        .clickable(role = Role.Button, onClick = onChooseKeyFile)
                        .padding(horizontal = 18.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(10.dp),
                ) {
                    QIcon(QaflIcons.Key, c.textSecondary)
                    Text(
                        state.keyFileName ?: stringResource(R.string.unlock_choose_key_file),
                        style = t.body,
                        color = if (state.keyFileName != null) c.text else c.tintText,
                        maxLines = 1,
                        modifier = Modifier.weight(1f),
                    )
                }
            }
            Row(Modifier.padding(top = 8.dp), horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                TextLink(stringResource(R.string.unlock_switch_vault), onSwitchVault)
                if (!state.usesKeyFile) TextLink(stringResource(R.string.unlock_use_key_file), onChooseKeyFile)
            }
        }
        }
    }
}

@Composable
internal fun TextLink(text: String, onClick: () -> Unit, modifier: Modifier = Modifier) {
    Text(
        text,
        style = Qafl.type.bodyStrong.copy(fontSize = 15.sp, lineHeight = 20.sp),
        color = Qafl.colors.tintText,
        modifier = modifier
            .clip(RoundedCornerShape(12.dp))
            .clickable(role = Role.Button, onClick = onClick)
            .heightIn(min = 48.dp)
            .padding(horizontal = 12.dp, vertical = 14.dp),
    )
}

const val UNLOCK_VAULT_NAME_TAG = "unlock-vault-name"
