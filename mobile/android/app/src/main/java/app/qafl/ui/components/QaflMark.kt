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

import androidx.compose.animation.core.CubicBezierEasing
import androidx.compose.animation.core.RepeatMode
import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.core.animateFloatAsState
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.rememberInfiniteTransition
import androidx.compose.animation.core.snap
import androidx.compose.animation.core.tween
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.layout.size
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Rect
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.drawscope.scale
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.unit.Dp
import app.qafl.ui.theme.Qafl

/** The master ق of docs/design/qafl-logo/qafl-app.svg, in its 256-unit box (LogoGuardTest compares them). */
object QaflMarkShape {
    const val STROKE = 28f
    const val RING_X = 165f
    const val RING_Y = 119f
    const val RING_RADIUS = 27f
    const val BOWL_RADIUS = 64f
    const val BOWL_BOTTOM = 146f
    const val BOWL_TIP = 127f
    const val PIN_NEAR_X = 189f
    const val PIN_FAR_X = 141f
    const val PIN_Y = 51f
    const val PIN_RADIUS = 17f
    const val BOLT_X = 106f
    const val BOLT_Y = 32f
    const val BOLT_WIDTH = 118f
    const val BOLT_HEIGHT = 38f
    const val HOLE_RADIUS = 8.5f
}

/** Where the bolt is: pulled back, over one pin, or closed over both. */
enum class Bolt(val position: Float) { Open(0f), Half(0.5f), Closed(1f) }

/**
 * The big ق on the door, without its tile: a white letter whose two mint dots are lock pins with a
 * bolt over them. The bolt slides when [bolt] changes, and breathes while [busy]; both hold still
 * when animations are off. Decorative: the words beside it say the state.
 */
@Composable
fun DoorMark(bolt: Bolt, height: Dp, modifier: Modifier = Modifier, busy: Boolean = false) {
    val door = Qafl.door
    val m = Qafl.metrics
    val still = Qafl.reducedMotion
    val position by animateFloatAsState(
        bolt.position,
        animationSpec = if (still) snap() else tween(m.motionBoltMs, easing = Settle),
        label = "bolt",
    )
    val breath = if (busy && !still) {
        val beat by rememberInfiniteTransition(label = "busy").animateFloat(
            1f,
            0.55f,
            infiniteRepeatable(tween(m.motionBreathMs), RepeatMode.Reverse),
            label = "breath",
        )
        beat
    } else {
        1f
    }
    Canvas(modifier.size(height).clearAndSetSemantics { }) {
        with(QaflMarkShape) {
            scale(size.minDimension / 256f, pivot = Offset.Zero) {
                val line = Stroke(STROKE, cap = StrokeCap.Round)
                drawCircle(door.text, RING_RADIUS, Offset(RING_X, RING_Y), style = line)
                val right = RING_X + RING_RADIUS
                val left = right - 2 * BOWL_RADIUS
                val bowl = Path().apply {
                    moveTo(right, RING_Y)
                    lineTo(right, BOWL_BOTTOM)
                    arcTo(Rect(left, BOWL_BOTTOM - BOWL_RADIUS, right, BOWL_BOTTOM + BOWL_RADIUS), 0f, 180f, false)
                    lineTo(left, BOWL_TIP)
                }
                drawPath(bowl, door.text, style = line)

                drawCircle(door.pin, PIN_RADIUS, Offset(PIN_FAR_X, PIN_Y))
                drawCircle(door.pin, PIN_RADIUS, Offset(PIN_NEAR_X, PIN_Y))
                if (position > 0f) {
                    // First half: a short bolt comes in over the near pin. Second half: it reaches the far one.
                    val end = BOLT_X + BOLT_WIDTH
                    val short = 2 * (end - PIN_NEAR_X)
                    val first = (position * 2f).coerceAtMost(1f)
                    val second = (position * 2f - 1f).coerceAtLeast(0f)
                    val x = end - short + second * (BOLT_X - (end - short)) + (1f - first) * (256f - (end - short))
                    val width = if (second > 0f) end - x else short
                    drawRoundRect(
                        door.bolt.copy(alpha = first * breath),
                        Offset(x, BOLT_Y),
                        Size(width, BOLT_HEIGHT),
                        CornerRadius(BOLT_HEIGHT / 2),
                    )
                    for (pin in floatArrayOf(PIN_NEAR_X, PIN_FAR_X)) {
                        if (pin - PIN_RADIUS >= x && first >= 1f) drawCircle(door.surface, HOLE_RADIUS, Offset(pin, PIN_Y))
                    }
                }
            }
        }
    }
}

/** Starts quickly and settles without bouncing, like a bolt reaching its end. */
private val Settle = CubicBezierEasing(0.2f, 0.9f, 0.25f, 1f)
