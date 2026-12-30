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

import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Rect
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.PathMeasure
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.DrawScope
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.drawscope.scale
import androidx.compose.ui.graphics.drawscope.translate
import app.qafl.ui.theme.DoorColors

/** The master ق of docs/design/qafl-logo/qafl-app.svg, in its 256-unit box (LogoGuardTest compares them). */
object QaflMarkShape {
    const val STROKE = 28f
    const val RING_X = 165f
    const val RING_Y = 119f
    const val RING_RADIUS = 27f
    const val BOWL_RADIUS = 64f
    const val BOWL_BOTTOM = 146f
    const val BOWL_TIP = 127f
    const val PIN_RIGHT_X = 189f
    const val PIN_LEFT_X = 141f
    const val PIN_Y = 51f
    const val PIN_RADIUS = 17f

    /** The tile's corner, as a share of its side. */
    const val CORNER = 58f / 256f

    /** The bolt on the door is a band as wide as the door, with two sockets for the pins (DESIGN.md §14.1). */
    const val BAND_TOP = 25f
    const val BAND_BOTTOM = 77f
    const val SOCKET_RADIUS = 19f
}

/**
 * How the lock stands. [right] and [left] are how high each pin is above its place, in the 256-unit
 * box; [bolt] is 0 over the pins and 1 out of the door; [fold] is 0 for the whole door and 1 when it
 * has become the logo. [ring] and [bowl] are how much of the letter has been written.
 */
data class LockPose(
    val right: Float = 0f,
    val left: Float = 0f,
    val bolt: Float = 0f,
    val fold: Float = 0f,
    val ring: Float = 1f,
    val bowl: Float = 1f,
    val rightDot: Boolean = true,
    val leftDot: Boolean = true,
)

/**
 * Draws the ق of the door as a lock in [box]: a white letter whose two mint dots are pins, and the
 * bolt they drop into, which crosses the whole [door]. [behind] shows through the empty sockets.
 * The logo is never mirrored, so the bolt leaves to the right in Arabic too.
 */
internal fun DrawScope.drawLock(box: Rect, door: Rect, pose: LockPose, colors: DoorColors, behind: Color) = with(QaflMarkShape) {
    val unit = box.width / 256f
    translate(box.left, box.top) {
        scale(unit, unit, pivot = Offset.Zero) {
            if (pose.bolt < 1f) {
                // Round where it ends; the other end is always outside the door.
                val start = (door.left - box.left) / unit - BAND_OUTSIDE
                val width = door.width / unit + 2 * BAND_OUTSIDE
                translate(left = pose.bolt * width) {
                    val height = BAND_BOTTOM - BAND_TOP
                    drawRoundRect(colors.raised, Offset(start, BAND_TOP), Size(width, height), CornerRadius(height / 2))
                    drawCircle(behind, SOCKET_RADIUS, Offset(PIN_RIGHT_X, PIN_Y))
                    drawCircle(behind, SOCKET_RADIUS, Offset(PIN_LEFT_X, PIN_Y))
                }
            }
            drawLetter(pose.ring, pose.bowl, colors.text)
            if (pose.rightDot) drawCircle(colors.pin, PIN_RADIUS, Offset(PIN_RIGHT_X, PIN_Y - pose.right))
            if (pose.leftDot) drawCircle(colors.pin, PIN_RADIUS, Offset(PIN_LEFT_X, PIN_Y - pose.left))
        }
    }
}

/** The ring and the bowl, or the part of them that has been written so far. */
private fun DrawScope.drawLetter(ring: Float, bowl: Float, color: Color) = with(QaflMarkShape) {
    val line = Stroke(STROKE, cap = StrokeCap.Round)
    val right = RING_X + RING_RADIUS
    val left = right - 2 * BOWL_RADIUS
    if (ring >= 1f) {
        drawCircle(color, RING_RADIUS, Offset(RING_X, RING_Y), style = line)
    } else if (ring > 0f) {
        // From the letter's right side, over the top and round, the way it is written.
        drawArc(
            color,
            startAngle = 0f,
            sweepAngle = -360f * ring,
            useCenter = false,
            topLeft = Offset(RING_X - RING_RADIUS, RING_Y - RING_RADIUS),
            size = Size(2 * RING_RADIUS, 2 * RING_RADIUS),
            style = line,
        )
    }
    if (bowl > 0f) {
        val path = Path().apply {
            moveTo(right, RING_Y)
            lineTo(right, BOWL_BOTTOM)
            arcTo(Rect(left, BOWL_BOTTOM - BOWL_RADIUS, right, BOWL_BOTTOM + BOWL_RADIUS), 0f, 180f, false)
            lineTo(left, BOWL_TIP)
        }
        drawPath(if (bowl >= 1f) path else path.upTo(bowl), color, style = line)
    }
}

private fun Path.upTo(share: Float): Path {
    val measure = PathMeasure().apply { setPath(this@upTo, false) }
    return Path().also { measure.getSegment(0f, measure.length * share, it, true) }
}

/** How far the band reaches past each side of the door, in the 256-unit box. */
private const val BAND_OUTSIDE = 60f
