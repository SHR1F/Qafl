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
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.snap
import androidx.compose.animation.core.tween
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.size
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableFloatStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.draw.drawWithContent
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.drawscope.clipRect
import androidx.compose.ui.graphics.drawscope.translate
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.AnnotatedString
import androidx.compose.ui.text.SpanStyle
import androidx.compose.ui.text.TextLayoutResult
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.buildAnnotatedString
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextDirection
import androidx.compose.ui.unit.LayoutDirection
import androidx.compose.ui.unit.dp
import app.qafl.ui.theme.Qafl

/** A hidden secret: five pairs of dots, the two pins of the lock over and over. The number says nothing about its length. */
@Composable
fun SecretDots(description: String, modifier: Modifier = Modifier) {
    val color = Qafl.colors.text
    val scale = LocalDensity.current.fontScale
    val pair = 23.dp * scale
    Spacer(
        modifier
            .semantics { contentDescription = description }
            .size(width = pair * PAIRS, height = Qafl.metrics.space24 * scale)
            .drawBehind {
                val radius = 2.8.dp.toPx() * scale
                for (i in 0 until PAIRS) {
                    val x = (pair * i).toPx()
                    for (pin in 0..1) {
                        val at = x + radius + pin * 8.5.dp.toPx() * scale
                        drawCircle(color, radius, Offset(if (layoutDirection == LayoutDirection.Rtl) size.width - at else at, size.height / 2f))
                    }
                }
            },
    )
}

private const val PAIRS = 5

/** A shown secret with its digits and signs in their own colours, so 0 is not O and l is not 1. */
@Composable
fun secretText(value: String): AnnotatedString {
    val c = Qafl.colors
    return remember(value, c) {
        buildAnnotatedString {
            append(value)
            var start = 0
            fun paint(from: Int, to: Int, color: Color?) {
                if (color != null) addStyle(SpanStyle(color = color), from, to)
            }
            fun colorOf(char: Char): Color? = when {
                char.isDigit() -> c.tintText
                char.isLetter() || char.isWhitespace() || char.isSurrogate() -> null
                else -> c.attentionText
            }
            for (i in 1..value.length) {
                val ends = i == value.length || colorOf(value[i]) != colorOf(value[start])
                if (ends) {
                    paint(start, i, colorOf(value[start]))
                    start = i
                }
            }
        }
    }
}

/**
 * The one code a person has opened. A new one falls into place digit by digit from the right
 * (DESIGN.md §14.2); a list changes its codes at once and does not use this.
 */
@Composable
fun LiveCode(code: String, style: TextStyle, color: Color, modifier: Modifier = Modifier) {
    val rtl = LocalLayoutDirection.current == LayoutDirection.Rtl
    val still = Qafl.reducedMotion
    var layout by remember { mutableStateOf<TextLayoutResult?>(null) }
    var shown by remember { mutableStateOf(code) }
    val clock = remember { Animatable(CODE_MS.toFloat()) }
    LaunchedEffect(code, still) {
        if (shown == code) return@LaunchedEffect
        clock.snapTo(if (still) CODE_MS.toFloat() else 0f)
        shown = code
        if (!still) clock.animateTo(CODE_MS.toFloat(), tween(CODE_MS, easing = LinearEasing))
    }
    val waiting = shown != code && !still
    Text(
        code,
        style = style.copy(textDirection = TextDirection.Ltr, textAlign = if (rtl) TextAlign.Right else TextAlign.Left),
        color = color,
        maxLines = 2,
        onTextLayout = { layout = it },
        modifier = modifier.drawWithContent {
            val ms = if (waiting) 0f else clock.value
            val placed = layout
            if (ms >= CODE_MS || placed == null || placed.layoutInput.text.length != code.length) {
                drawContent()
                return@drawWithContent
            }
            for (i in code.indices) {
                val box = placed.getBoundingBox(i)
                val share = LockMotion.settle.transform(((ms - (code.lastIndex - i) * CODE_STEP_MS) / CODE_DIGIT_MS).coerceIn(0f, 1f))
                if (share <= 0f) continue
                val drop = -box.height * 0.6f * (1f - share)
                // The digit comes out from under the top edge of its own place.
                clipRect(box.left, box.top, box.right, box.bottom) { translate(top = drop) { this@drawWithContent.drawContent() } }
            }
        },
    )
}

private const val CODE_MS = 320
private const val CODE_STEP_MS = 24f
private const val CODE_DIGIT_MS = 176f

/** The seconds a code has left, as a thin line that gets shorter towards the start of the row. */
@Composable
fun TimeBar(share: Float, color: Color, modifier: Modifier = Modifier) {
    var last by remember { mutableFloatStateOf(share) }
    val falls = share < last && !Qafl.reducedMotion
    if (last != share) last = share
    val width = animateFloatAsState(share, if (falls) tween(1000, easing = LinearEasing) else snap(), label = "time")
    TimeBar({ width.value }, color, modifier)
}

/** The same line for a clock that runs by itself: [share] is read while drawing. */
@Composable
fun TimeBar(share: () -> Float, color: Color, modifier: Modifier = Modifier) {
    val track = Qafl.colors.hairline
    Spacer(
        modifier.fillMaxWidth().height(Qafl.metrics.timeBarHeight).drawBehind {
            val corner = CornerRadius(size.height / 2f)
            drawRoundRect(track, cornerRadius = corner)
            val w = size.width * share().coerceIn(0f, 1f)
            val left = if (layoutDirection == LayoutDirection.Rtl) size.width - w else 0f
            drawRoundRect(color, Offset(left, 0f), Size(w, size.height), corner)
        },
    )
}
