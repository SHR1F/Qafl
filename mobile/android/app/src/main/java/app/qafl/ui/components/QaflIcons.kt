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

import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.StrokeJoin
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.graphics.vector.addPathNodes
import androidx.compose.ui.unit.dp

/**
 * The line icons of the mockups (24 × 24 grid, round caps, 1.75 stroke), drawn as
 * vectors so they tint with the theme and need no icon font or network.
 */
object QaflIcons {
    private fun circle(cx: Float, cy: Float, r: Float) =
        "M${cx - r} ${cy}a$r $r 0 1 0 ${2 * r} 0a$r $r 0 1 0 ${-2 * r} 0z"

    private fun rect(x: Float, y: Float, w: Float, h: Float, rx: Float) =
        "M${x + rx} ${y}h${w - 2 * rx}a$rx $rx 0 0 1 $rx ${rx}v${h - 2 * rx}a$rx $rx 0 0 1 ${-rx} ${rx}" +
            "h${-(w - 2 * rx)}a$rx $rx 0 0 1 ${-rx} ${-rx}v${-(h - 2 * rx)}a$rx $rx 0 0 1 $rx ${-rx}z"

    private fun icon(name: String, vararg paths: String, stroke: Float = 1.75f, filled: Boolean = false): ImageVector {
        val builder = ImageVector.Builder(name, 24.dp, 24.dp, 24f, 24f)
        for (d in paths) {
            builder.addPath(
                pathData = addPathNodes(d),
                fill = if (filled) SolidColor(Color.Black) else null,
                stroke = SolidColor(Color.Black),
                strokeLineWidth = stroke,
                strokeLineCap = StrokeCap.Round,
                strokeLineJoin = StrokeJoin.Round,
            )
        }
        return builder.build()
    }

    private const val SHIELD = "M12 3l8 3v6c0 4.5-3.4 8-8 9-4.6-1-8-4.5-8-9V6z"
    private const val EYE = "M2.5 12S6 5.5 12 5.5 21.5 12 21.5 12 18 18.5 12 18.5 2.5 12 2.5 12z"

    val Search = icon("search", circle(11f, 11f, 6.5f), "M16 16l4.5 4.5")
    val Lock = icon("lock", rect(5f, 11f, 14f, 10f, 2.5f), "M8 11V8a4 4 0 0 1 8 0v3")
    val Down = icon("down", "M6 9l6 6 6-6")
    val Chevron = icon("chevron", "M9 6l6 6-6 6")
    val Back = icon("back", "M15 5l-7 7 7 7", stroke = 2f)
    val Copy = icon(
        "copy",
        rect(8f, 8f, 12f, 12f, 2.5f),
        "M16 8V6.5A2.5 2.5 0 0 0 13.5 4h-7A2.5 2.5 0 0 0 4 6.5v7A2.5 2.5 0 0 0 6.5 16H8",
    )
    val Eye = icon("eye", EYE, circle(12f, 12f, 3f))
    val EyeOff = icon("eye_off", EYE, circle(12f, 12f, 3f), "M4 4l16 16")
    val Open = icon("open", "M14 4h6v6M20 4l-9 9M18 14v4.5a1.5 1.5 0 0 1-1.5 1.5h-11A1.5 1.5 0 0 1 4 18.5v-11A1.5 1.5 0 0 1 5.5 6H10")
    private const val STAR = "M12 3.5l2.6 5.3 5.9.9-4.3 4.1 1 5.8L12 16.9l-5.2 2.7 1-5.8-4.3-4.1 5.9-.9z"
    val Star = icon("star", STAR)
    val StarFilled = icon("star_filled", STAR, filled = true)
    val Shield = icon("shield", SHIELD)
    val ShieldOk = icon("shield_ok", SHIELD, "M9 12l2 2 4-4")
    val ShieldWarn = icon("shield_warn", SHIELD, "M12 8v5M12 16.5v.3")
    val Vault = icon("vault", rect(4f, 4f, 16f, 16f, 3.5f), circle(12f, 12f, 3f), "M12 9V7M12 17v-2")
    val Timer = icon("timer", circle(12f, 13f, 8f), "M12 9v4l2.5 2M10 2.5h4")
    val Gear = icon(
        "gear",
        circle(12f, 12f, 3f),
        "M12 2.8v2.4M12 18.8v2.4M2.8 12h2.4M18.8 12h2.4M5.5 5.5l1.7 1.7M16.8 16.8l1.7 1.7M5.5 18.5l1.7-1.7M16.8 7.2l1.7-1.7",
    )
    val Plus = icon("plus", "M12 5v14M5 12h14", stroke = 2.2f)
    val Arrow = icon("arrow", "M5 12h14M13 6l6 6-6 6", stroke = 2f)
    val Refresh = icon("refresh", "M20 7v5h-5m5 0a8 8 0 1 0-2 6")
    val Sync = icon("sync", "M20 12a8 8 0 0 1-14.3 4.9M4 12A8 8 0 0 1 18.3 7.1", "M18 3v4.5h-4.5M6 21v-4.5h4.5")
    val Fingerprint = icon(
        "fingerprint",
        "M6.8 5.2A8.5 8.5 0 0 1 20.5 12v1.2M3.5 12a8.5 8.5 0 0 1 1.4-4.7M7.8 20.5A13 13 0 0 1 6.5 14.5V12a5.5 5.5 0 0 1 11 0v1.6a14 14 0 0 1-.7 4.3M12 12v2.2a12 12 0 0 0 2 6.6M9.5 12.2a2.5 2.5 0 0 1 5 0v1.4a17 17 0 0 1-.4 3.5",
        stroke = 1.4f,
    )
    val FingerprintSmall = icon(
        "fingerprint_small",
        "M6.8 5.2A8.5 8.5 0 0 1 20.5 12v1.2M3.5 12a8.5 8.5 0 0 1 1.4-4.7M7.8 20.5A13 13 0 0 1 6.5 14.5V12a5.5 5.5 0 0 1 11 0v1.6a14 14 0 0 1-.7 4.3M12 12v2.2a12 12 0 0 0 2 6.6M9.5 12.2a2.5 2.5 0 0 1 5 0v1.4a17 17 0 0 1-.4 3.5",
    )
    val Scan = icon("scan", "M4 8V5.5A1.5 1.5 0 0 1 5.5 4H8M16 4h2.5A1.5 1.5 0 0 1 20 5.5V8M20 16v2.5a1.5 1.5 0 0 1-1.5 1.5H16M8 20H5.5A1.5 1.5 0 0 1 4 18.5V16M4 12h16")
    val Check = icon("check", "M5 12.5l4.5 4.5L19 7.5", stroke = 2.2f)
    val Folder = icon("folder", "M3.5 7a1.5 1.5 0 0 1 1.5-1.5h4.2l2 2.2H19a1.5 1.5 0 0 1 1.5 1.5v8.3a1.5 1.5 0 0 1-1.5 1.5H5a1.5 1.5 0 0 1-1.5-1.5z")
    val Passkey = icon(
        "passkey",
        circle(8f, 8f, 4f),
        "M2.5 20c.6-3.4 2.8-5.5 5.5-5.5 1.3 0 2.5.4 3.4 1.2",
        circle(17f, 14f, 2.5f),
        "M17 16.5V22l1.5-1.2L20 22v-2",
    )
    val Repeat = icon("repeat", "M17 2.5L20.5 6 17 9.5", "M3.5 11V9.5A3.5 3.5 0 0 1 7 6h13.5M7 21.5L3.5 18 7 14.5", "M20.5 13v1.5A3.5 3.5 0 0 1 17 18H3.5")
    val Weak = icon("weak", "M4 18h3v-4H4zM10.5 18h3V10h-3zM17 18h3V6h-3z")
    val Clock = icon("clock", circle(12f, 12f, 8.5f), "M12 7.5V12l3 2")
    val Key = icon("key", circle(8f, 15f, 4f), "M11 12l8.5-8.5M16 7l2.5 2.5M14 9l2 2")
    val File = icon("file", "M14 3.5H7.5A1.5 1.5 0 0 0 6 5v14a1.5 1.5 0 0 0 1.5 1.5h9A1.5 1.5 0 0 0 18 19V7.5z", "M14 3.5v4h4")
    val Wifi = icon("wifi", "M3 9.5a13 13 0 0 1 18 0M6 13a8.5 8.5 0 0 1 12 0M9 16.4a4 4 0 0 1 6 0", "M12 19.5v.3")
    val Card = icon("card", rect(3f, 6f, 18f, 12f, 2.5f), "M3 10h18M7 14.5h3")
    val Note = icon("note", rect(5f, 3.5f, 14f, 17f, 2.5f), "M8.5 8h7M8.5 12h7M8.5 16h4")
    val Login = icon("login", circle(12f, 9f, 3.5f), "M5.5 20c.8-3.6 3.3-5.5 6.5-5.5s5.7 1.9 6.5 5.5")
    val Identity = icon("identity", rect(3f, 5f, 18f, 14f, 2.5f), circle(9f, 11f, 2f), "M6 16c.5-1.5 1.6-2.3 3-2.3s2.5.8 3 2.3M14.5 10h3.5M14.5 13.5h3.5")
    val Code = icon("code", "M8.5 7.5L4 12l4.5 4.5M15.5 7.5L20 12l-4.5 4.5")
    val Bank = icon("bank", "M3.5 9.5L12 4.5l8.5 5M5 9.5v8M9.5 9.5v8M14.5 9.5v8M19 9.5v8M3.5 19.5h17")
    val Server = icon("server", rect(4f, 4f, 16f, 7f, 2f), rect(4f, 13f, 16f, 7f, 2f), "M8 7.5h.3M8 16.5h.3")
    val More = icon("more", "M6 12h.3M12 12h.3M18 12h.3", stroke = 2.6f)
    val Close = icon("close", "M6 6l12 12M18 6L6 18", stroke = 2f)
    val Qr = icon(
        "qr",
        rect(4f, 4f, 6f, 6f, 1f),
        rect(14f, 4f, 6f, 6f, 1f),
        rect(4f, 14f, 6f, 6f, 1f),
        "M14 14h2.5v2.5H14zM17.5 17.5H20V20h-2.5zM14 20h.3M20 14h.3",
    )
    val Globe = icon("globe", circle(12f, 12f, 8.5f), "M3.5 12h17M12 3.5c2.4 2.4 3.5 5.2 3.5 8.5s-1.1 6.1-3.5 8.5c-2.4-2.4-3.5-5.2-3.5-8.5s1.1-6.1 3.5-8.5z")
    val Attachment = icon("attachment", "M19 11.5l-7.3 7.3a4.5 4.5 0 0 1-6.4-6.4l7.8-7.8a3 3 0 0 1 4.2 4.2l-7.6 7.6a1.5 1.5 0 0 1-2.1-2.1l6.9-6.9")
    val Info = icon("info", circle(12f, 12f, 8.5f), "M12 11v5M12 8v.3")
    val Palette = icon("palette", "M12 3.5a8.5 8.5 0 0 0 0 17c1.2 0 1.8-.8 1.8-1.7 0-1.2-1-1.6-1-2.6 0-.9.7-1.6 1.6-1.6h2.1a4 4 0 0 0 4-4c0-4-3.8-7.1-8.5-7.1z", circle(8f, 11f, 1.2f), circle(11f, 7.5f, 1.2f), circle(15.5f, 8.5f, 1.2f))
    val Clipboard = icon("clipboard", rect(5f, 5f, 14f, 16f, 2.5f), "M9 5V4.5A1.5 1.5 0 0 1 10.5 3h3A1.5 1.5 0 0 1 15 4.5V5")
    val Layers = icon("layers", "M12 3.5l8.5 4.5-8.5 4.5-8.5-4.5z", "M3.5 12l8.5 4.5 8.5-4.5M3.5 16l8.5 4.5 8.5-4.5")
    val Download = icon("download", "M12 3.5v12", "M7.5 11l4.5 4.5 4.5-4.5", "M4.5 19.5h15")
    /** What the list shows and in which order. */
    val Tune = icon("tune", "M4 7h16M7 12h10M10 17h4", stroke = 1.9f)
    val Edit = icon("edit", "M12 4.5H6.5A2 2 0 0 0 4.5 6.5v11a2 2 0 0 0 2 2h11a2 2 0 0 0 2-2V12", "M17.8 3.9a1.6 1.6 0 0 1 2.3 2.3l-8 8-3.1.8.8-3.1z")
    val Trash = icon("trash", "M4 6.5h16M9 6.5V5a1.5 1.5 0 0 1 1.5-1.5h3A1.5 1.5 0 0 1 15 5v1.5M6 6.5l.7 12.1a2 2 0 0 0 2 1.9h6.6a2 2 0 0 0 2-1.9l.7-12.1M10 10.5v6M14 10.5v6")
    val PasswordBox = icon("password", rect(3f, 6.5f, 18f, 11f, 2.5f), "M8 12h.3M12 12h.3M16 12h.3", stroke = 1.9f)
    val Dice = icon("dice", rect(4f, 4f, 16f, 16f, 3f), "M8.5 8.5h.3M15.3 8.5h.3M12 12h.3M8.5 15.5h.3M15.3 15.5h.3", stroke = 1.9f)
    val Keyboard = icon("keyboard", rect(2.5f, 6f, 19f, 12f, 2.5f), "M7 10h.3M10.3 10h.3M13.6 10h.3M17 10h.3M8.5 14.2h7")
    val Cloud = icon("cloud", "M17.5 18.5H9a6.5 6.5 0 1 1 6.2-8.4h2.3a4.2 4.2 0 1 1 0 8.4z")
    val Sun = icon("sun", circle(12f, 12f, 4f), "M12 2.8v1.9M12 19.3v1.9M2.8 12h1.9M19.3 12h1.9M5.5 5.5l1.3 1.3M17.2 17.2l1.3 1.3M5.5 18.5l1.3-1.3M17.2 6.8l1.3-1.3")
    val Monitor = icon("monitor", rect(3f, 4f, 18f, 12.5f, 2.5f), "M12 16.5v3.5M8.5 20h7")
}
