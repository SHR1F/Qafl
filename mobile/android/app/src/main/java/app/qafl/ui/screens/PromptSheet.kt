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
import androidx.compose.animation.core.LinearEasing
import androidx.compose.animation.core.animate
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.tween
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.widthIn
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyListScope
import androidx.compose.foundation.shape.RoundedCornerShape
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
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.LiveRegionMode
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.liveRegion
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.style.TextOverflow
import app.qafl.R
import app.qafl.ui.components.LetterTile
import app.qafl.ui.components.LiveLogo
import app.qafl.ui.components.LockMotion
import app.qafl.ui.components.LockPose
import app.qafl.ui.components.LtrText
import app.qafl.ui.components.NoteTone
import app.qafl.ui.components.OpenLogo
import app.qafl.ui.components.QIcon
import app.qafl.ui.components.QaflButton
import app.qafl.ui.components.QaflIcons
import app.qafl.ui.components.QaflNote
import app.qafl.ui.theme.Qafl

/** Who asks, in words: the website's host, or an app's package name. [sure] when Qafl could check it. */
data class PromptOrigin(val text: String, val sure: Boolean)

/** A host or a package name inside a sentence of any direction: it can't change the order of the words around it. */
internal fun isolated(name: String): String = "\u2068$name\u2069"

/**
 * The sheet Qafl shows over another app or a browser (MOBILE.md §6.2): filling, saving and
 * passkeys. At its top the logo as the vault stands now (it opens in front of you, DESIGN.md §14),
 * what is asked, and who asks. The list under it scrolls, however many accounts there are.
 */
@Composable
fun PromptSheet(
    title: String,
    origin: PromptOrigin?,
    locked: Boolean,
    working: Boolean,
    /** Changes with every refusal; null while there is none. */
    refusal: Any?,
    onDismiss: () -> Unit,
    content: LazyListScope.() -> Unit,
) {
    val c = Qafl.colors
    val m = Qafl.metrics
    val still = Qafl.reducedMotion
    val away = remember { Animatable(if (still) 0f else 1f) }
    LaunchedEffect(Unit) { away.animateTo(0f, tween(ARRIVE_MS, easing = LockMotion.settle)) }
    Box(
        Modifier
            .fillMaxSize()
            .graphicsLayer { alpha = 1f - away.value * 0.5f }
            .background(c.scrim)
            .clickable(onClick = onDismiss, indication = null, interactionSource = null)
            .statusBarsPadding(),
        contentAlignment = Alignment.BottomCenter,
    ) {
        LazyColumn(
            Modifier
                .graphicsLayer { translationY = away.value * m.space68.toPx() }
                .widthIn(max = m.promptMaxHeight)
                .fillMaxWidth()
                .clip(RoundedCornerShape(topStart = m.radiusSheet, topEnd = m.radiusSheet))
                .background(c.sheet)
                .clickable(enabled = false) {}
                .navigationBarsPadding()
                .imePadding()
                .heightIn(max = m.promptMaxHeight),
            contentPadding = PaddingValues(start = m.sheetHorizontal, end = m.sheetHorizontal, bottom = m.sheetBottom),
        ) {
            item(key = "handle") {
                Box(Modifier.fillMaxWidth(), contentAlignment = Alignment.Center) { SheetHandle() }
            }
            item(key = "header") {
                Row(
                    Modifier.fillMaxWidth().padding(start = m.space6, end = m.space6, bottom = m.space16),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(m.space14),
                ) {
                    PromptLogo(locked, working, refusal)
                    Column(Modifier.weight(1f)) {
                        Text(title, style = Qafl.type.screenTitle, color = c.text, modifier = Modifier.semantics { heading() })
                        if (origin != null) {
                            Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(m.space6)) {
                                QIcon(if (origin.sure) QaflIcons.ShieldOk else QaflIcons.Info, if (origin.sure) c.tintText else c.textSecondary, size = m.space16)
                                Text(origin.text, style = Qafl.type.caption, color = c.textSecondary, maxLines = 3, overflow = TextOverflow.Ellipsis)
                            }
                        }
                    }
                }
            }
            content()
        }
    }
}

/** The lock of the vault in small: closed, trying the key, refused, or opening in front of you. */
@Composable
private fun PromptLogo(locked: Boolean, working: Boolean, refusal: Any?) {
    val still = Qafl.reducedMotion
    var pose by remember { mutableStateOf(if (locked) LockPose() else OpenLogo) }
    LaunchedEffect(locked, working, refusal) {
        suspend fun play(total: Int, at: (Float) -> LockPose) =
            animate(0f, total.toFloat(), animationSpec = tween(total, easing = LinearEasing)) { ms, _ -> pose = at(ms) }
        val from = pose
        when {
            !locked -> {
                if (!still && from.bolt < 1f) play(LockMotion.OPENING) { LockMotion.opening(it, from).copy(fold = 0f) }
                pose = OpenLogo
            }
            working && !still -> animate(
                0f,
                LockMotion.WAITING.toFloat(),
                animationSpec = infiniteRepeatable(tween(LockMotion.WAITING, easing = LinearEasing)),
            ) { ms, _ -> pose = LockMotion.waiting(ms) }
            refusal != null && !still -> play(LockMotion.REFUSED) { LockMotion.refused(it, from) }
            else -> pose = LockPose()
        }
    }
    LiveLogo(Qafl.metrics.logoPrompt) { pose }
}

/** Unlock inside a prompt: the master password, or the fingerprint while nothing is typed. */
@Composable
fun SheetUnlock(
    vaultName: String,
    biometricReady: Boolean,
    working: Boolean,
    error: String?,
    onPassword: (ByteArray) -> Unit,
    onBiometric: () -> Unit,
) {
    val c = Qafl.colors
    val m = Qafl.metrics
    // In memory only, never in the saved state. It stays after a mistake, to be corrected.
    var password by remember { mutableStateOf("") }
    fun submit() {
        if (password.isNotEmpty() && !working) {
            onPassword(password.encodeToByteArray())
        }
    }
    Column(verticalArrangement = Arrangement.spacedBy(m.space12)) {
        Text(
            error ?: stringResource(R.string.autofill_locked, vaultName),
            style = Qafl.type.subtitle,
            color = if (error != null) c.danger else c.textSecondary,
            modifier = Modifier
                .padding(horizontal = m.space6)
                .then(if (error != null) Modifier.semantics { liveRegion = LiveRegionMode.Assertive } else Modifier),
        )
        InputField(
            stringResource(R.string.unlock_master_password),
            password,
            { password = it },
            QaflIcons.Lock,
            secret = true,
            error = error != null,
            imeAction = ImeAction.Go,
            onSubmit = ::submit,
        )
        val touch = biometricReady && password.isEmpty()
        QaflButton(
            stringResource(if (touch) R.string.unlock_touch else R.string.unlock_go),
            { if (touch) onBiometric() else submit() },
            Modifier.fillMaxWidth(),
            icon = if (touch) QaflIcons.FingerprintSmall else null,
            enabled = !working && (touch || password.isNotEmpty()),
            loading = working,
        )
    }
}

/** An account in a prompt: its tile, two lines, and what stands at the end. */
@Composable
internal fun PromptRow(
    letter: String,
    hue: Int,
    title: String,
    detail: String,
    modifier: Modifier = Modifier,
    titleLtr: Boolean = false,
    /** A new item, which has no tile yet. */
    fresh: Boolean = false,
    end: (@Composable () -> Unit)? = null,
) {
    val c = Qafl.colors
    val t = Qafl.type
    val m = Qafl.metrics
    Row(
        modifier
            .fillMaxWidth()
            .heightIn(min = m.lineHeight)
            .padding(horizontal = m.space16, vertical = m.space10),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(m.space14),
    ) {
        if (fresh) {
            Box(Modifier.clip(RoundedCornerShape(m.radiusInput)).background(c.tint).padding(m.space10)) { QIcon(QaflIcons.Plus, c.tintText) }
        } else {
            LetterTile(letter, hue)
        }
        Column(Modifier.weight(1f)) {
            if (titleLtr) LtrText(title, t.bodyStrong, c.text) else Text(title, style = t.bodyStrong, color = c.text, maxLines = 2, overflow = TextOverflow.Ellipsis)
            if (detail.isNotEmpty()) Text(detail, style = t.caption, color = c.textSecondary, maxLines = 1, overflow = TextOverflow.Ellipsis)
        }
        end?.invoke()
    }
}

/** The account the site or app gave, by itself above the choices. */
internal fun LazyListScope.promptAccount(label: Int, value: String) = item(key = "account") {
    val m = Qafl.metrics
    Column(
        Modifier
            .fillMaxWidth()
            .padding(bottom = m.space14)
            .clip(RoundedCornerShape(m.radiusCard))
            .background(Qafl.colors.card)
            .padding(horizontal = m.space18, vertical = m.space12),
    ) {
        Text(stringResource(label), style = Qafl.type.caption, color = Qafl.colors.textSecondary)
        LtrText(value, Qafl.type.bodyStrong, Qafl.colors.text)
    }
}

/** Why a request can't go ahead, and the only way on. */
internal fun LazyListScope.promptStop(message: String, onDismiss: () -> Unit) = item(key = "stop") {
    val m = Qafl.metrics
    Column(Modifier.fillMaxWidth(), verticalArrangement = Arrangement.spacedBy(m.space16)) {
        QaflNote(QaflIcons.ShieldWarn, message, null, tone = NoteTone.Attention)
        QaflButton(stringResource(R.string.close), onDismiss, Modifier.fillMaxWidth(), primary = false)
    }
}

private const val ARRIVE_MS = 240
