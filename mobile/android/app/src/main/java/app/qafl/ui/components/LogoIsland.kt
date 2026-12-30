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

package app.qafl.ui.components

import androidx.compose.animation.core.Animatable
import androidx.compose.animation.core.LinearEasing
import androidx.compose.animation.core.animate
import androidx.compose.animation.core.tween
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.RowScope
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.RoundedCornerShape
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
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.draw.drawWithContent
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Rect
import androidx.compose.ui.geometry.RoundRect
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.drawscope.clipPath
import androidx.compose.ui.graphics.drawscope.clipRect
import androidx.compose.ui.graphics.drawscope.translate
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.layout.Layout
import androidx.compose.ui.layout.layoutId
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.semantics.LiveRegionMode
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.liveRegion
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.LayoutDirection
import androidx.compose.ui.util.lerp
import app.qafl.ui.theme.DefaultQaflMetrics
import app.qafl.ui.theme.Qafl

/** The logo with its bolt open and both pins home: how it stands at rest inside an open vault. */
val OpenLogo = LockPose(bolt = 1f)

/** The logo as a real lock, drawn so that its two dots can move. [pose] is read while drawing. */
@Composable
fun LiveLogo(size: Dp, modifier: Modifier = Modifier, pose: () -> LockPose = { OpenLogo }) {
    val colors = Qafl.door
    Spacer(
        modifier.size(size).drawBehind {
            val tile = Rect(Offset.Zero, this.size)
            val corner = CornerRadius(this.size.minDimension * QaflMarkShape.CORNER)
            val now = pose()
            drawRoundRect(colors.tile, cornerRadius = corner)
            if (now.bolt >= 1f) {
                drawLock(tile, tile, now, colors, colors.tile)
            } else {
                val outline = Path().apply { addRoundRect(RoundRect(tile, corner)) }
                clipPath(outline) { drawLock(tile, tile, now, colors, colors.tile) }
            }
        },
    )
}

/**
 * The logo at the start of a header: the button that locks the vault, and the place where Qafl says
 * one short thing (DESIGN.md §14.2, §23). The bolt slides out of it with the words and covers [rest]
 * for a moment; when something was saved its two pins hop.
 *
 * Without a [lockLabel] the logo is only there while it says something: the header of a page that
 * has a way back in the logo's place.
 */
@Composable
fun LogoIsland(
    lockLabel: String?,
    onLock: () -> Unit,
    modifier: Modifier = Modifier,
    rest: @Composable RowScope.() -> Unit,
) {
    val m = Qafl.metrics
    val toasts = LocalToasts.current
    val still = Qafl.reducedMotion
    // Very large text needs whole lines, so the message stays at the bottom of the screen there.
    val tells = toasts != null && LocalDensity.current.fontScale < MESSAGE_FONT_LIMIT
    if (toasts != null && tells) {
        DisposableEffect(toasts) {
            toasts.logos++
            onDispose { toasts.logos-- }
        }
    }
    val message = if (tells) toasts?.current?.takeIf { it.fitsLogo } else null
    val out = remember { Animatable(0f) }
    var told by remember { mutableStateOf<ToastMessage?>(null) }
    var pose by remember { mutableStateOf(OpenLogo) }
    LaunchedEffect(message?.id) {
        if (message != null) {
            told = message
            if (still) out.snapTo(1f) else out.animateTo(1f, tween(LockMotion.MESSAGE_IN, easing = LockMotion.settle))
        } else if (told != null) {
            if (still) out.snapTo(0f) else out.animateTo(0f, tween(LockMotion.MESSAGE_OUT, easing = LockMotion.settle))
            told = null
        }
    }
    LaunchedEffect(message?.id) {
        if (message?.told == Told.Saved && !still) {
            animate(0f, LockMotion.SAVED.toFloat(), animationSpec = tween(LockMotion.SAVED, easing = LinearEasing)) { ms, _ ->
                pose = LockMotion.saved(ms)
            }
        }
        pose = OpenLogo
    }
    Box(modifier, contentAlignment = Alignment.CenterStart) {
        Row(
            Modifier.padding(start = if (lockLabel != null) m.minTouchTarget else 0.dp).graphicsLayer { alpha = (1f - 3f * out.value).coerceAtLeast(0f) },
            verticalAlignment = Alignment.CenterVertically,
            content = rest,
        )
        told?.let { LogoMessage(it, { out.value }) { toasts?.dismiss() } }
        if (lockLabel != null) {
            Box(
                Modifier
                    .size(m.minTouchTarget)
                    .focusRing(m.radiusIconButton)
                    .clip(RoundedCornerShape(m.radiusIconButton))
                    .clickable(role = Role.Button, onClickLabel = lockLabel, onClick = onLock)
                    .semantics { contentDescription = lockLabel },
                contentAlignment = Alignment.Center,
            ) { LiveLogo(m.logoHeader, Modifier.doorLogo()) { pose } }
        } else if (told != null) {
            Box(
                Modifier.size(m.minTouchTarget).graphicsLayer { alpha = (4f * out.value).coerceAtMost(1f) },
                contentAlignment = Alignment.Center,
            ) { LiveLogo(m.logoHeader) { pose } }
        }
    }
}

/** The bolt with the words on it. It carries them out of the logo: [out] is 0 inside it and 1 when all of it shows. */
@Composable
private fun LogoMessage(message: ToastMessage, out: () -> Float, onDismiss: () -> Unit) {
    val m = Qafl.metrics
    val t = Qafl.type
    val door = Qafl.door
    val words: @Composable () -> Unit = {
        Text(
            message.text,
            style = t.bodySmallStrong,
            color = door.text,
            maxLines = 1,
            overflow = TextOverflow.Ellipsis,
            modifier = Modifier.layoutId(MessagePart.Text),
        )
        if (message.detail != null) Text(message.detail, style = t.bodySmall, color = door.pin, maxLines = 1, modifier = Modifier.layoutId(MessagePart.Detail))
        val action = message.action
        if (action != null) {
            Text(
                action.label,
                style = t.bodySmallStrong,
                color = door.pin,
                maxLines = 1,
                modifier = Modifier
                    .layoutId(MessagePart.Action)
                    .focusRing(DefaultQaflMetrics.radiusIconButton)
                    .clip(RoundedCornerShape(m.radiusIconButton))
                    .clickable(role = Role.Button) {
                        onDismiss()
                        action.onClick()
                    }
                    .heightIn(min = m.toastHeight)
                    .padding(horizontal = m.space8, vertical = m.space12),
            )
        }
    }
    Layout(
        words,
        Modifier
            .heightIn(min = m.toastHeight)
            .drawWithContent {
                val share = out()
                val rtl = layoutDirection == LayoutDirection.Rtl
                val logo = m.logoHeader.toPx()
                val inset = (m.minTouchTarget.toPx() - logo) / 2f
                val width = lerp(logo + inset, size.width, share)
                val side = lerp(inset, 0f, (4f * share).coerceAtMost(1f))
                val left = if (rtl) size.width - width else side
                val right = if (rtl) size.width - side else width
                val start = CornerRadius(m.radiusBolt.toPx())
                val end = CornerRadius(lerp(m.radiusBolt.toPx(), size.height / 2f, share))
                val bolt = Path().apply {
                    addRoundRect(
                        if (rtl) RoundRect(left, side, right, size.height - side, end, start, start, end)
                        else RoundRect(left, side, right, size.height - side, start, end, end, start),
                    )
                }
                drawPath(bolt, door.surface)
                // The words come from behind the logo, so nothing of them shows on its other side.
                val edge = inset + logo
                clipPath(bolt) {
                    clipRect(left = if (rtl) 0f else edge, right = if (rtl) size.width - edge else size.width) {
                        translate(left = (size.width - width) * if (rtl) 1f else -1f) { this@drawWithContent.drawContent() }
                    }
                }
            }
            .clickable(enabled = message.action == null, onClick = onDismiss)
            .padding(start = m.minTouchTarget + m.space4, end = m.space18)
            .semantics(mergeDescendants = message.action == null) { liveRegion = LiveRegionMode.Polite },
    ) { parts, constraints ->
        // What happened is always there in full; the detail after it gives way when both don't fit.
        val gap = m.space8.roundToPx()
        val loose = constraints.copy(minWidth = 0, minHeight = 0)
        fun part(which: MessagePart) = parts.firstOrNull { it.layoutId == which }
        val action = part(MessagePart.Action)?.measure(loose)
        val room = constraints.maxWidth - if (action != null) action.width + gap else 0
        val text = part(MessagePart.Text)!!.measure(loose.copy(maxWidth = room.coerceAtLeast(0)))
        val detail = part(MessagePart.Detail)?.takeIf { text.width + gap + it.maxIntrinsicWidth(constraints.maxHeight) <= room }?.measure(loose)
        val placed = listOfNotNull(text, detail, action)
        val height = placed.maxOf { it.height }.coerceIn(constraints.minHeight, constraints.maxHeight)
        layout(placed.sumOf { it.width } + gap * (placed.size - 1), height) {
            var x = 0
            for (p in placed) {
                p.placeRelative(x, (height - p.height) / 2)
                x += p.width + gap
            }
        }
    }
}

private enum class MessagePart { Text, Detail, Action }

private const val MESSAGE_FONT_LIMIT = 1.5f
