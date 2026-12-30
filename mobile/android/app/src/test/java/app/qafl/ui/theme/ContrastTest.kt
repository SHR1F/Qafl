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

package app.qafl.ui.theme

import androidx.compose.ui.graphics.Color
import androidx.compose.ui.text.font.FontFamily
import androidx.compose.ui.unit.sp
import java.util.Locale
import kotlin.math.max
import kotlin.math.min
import kotlin.math.pow
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * Every colour pair the phone uses, for every theme and accent, against WCAG 2.1 with the
 * formula of `docs/design/contrast_check.py`: text ≥ 4.5:1, borders and icons ≥ 3:1.
 */
class ContrastTest {
    private fun channel(c: Float): Double {
        val v = c.toDouble()
        return if (v <= 0.04045) v / 12.92 else ((v + 0.055) / 1.055).pow(2.4)
    }

    private fun luminance(color: Color, over: Color): Double {
        // Blend a translucent colour over its background first.
        val a = color.alpha
        val r = color.red * a + over.red * (1 - a)
        val g = color.green * a + over.green * (1 - a)
        val b = color.blue * a + over.blue * (1 - a)
        return 0.2126 * channel(r) + 0.7152 * channel(g) + 0.0722 * channel(b)
    }

    private fun ratio(fg: Color, bg: Color): Double {
        val l1 = luminance(fg, bg)
        val l2 = luminance(bg, bg)
        return (max(l1, l2) + 0.05) / (min(l1, l2) + 0.05)
    }

    private val failures = mutableListOf<String>()

    private fun check(name: String, fg: Color, bg: Color, minimum: Double) {
        val r = ratio(fg, bg)
        if (r < minimum) failures += "%s: %.2f < %.1f".format(name, r, minimum)
    }

    @Test
    fun everyPairPasses() {
        for (dark in listOf(false, true)) {
            for (accent in QaflAccent.entries) {
                val c = qaflColors(dark, accent)
                val t = "${if (dark) "dark" else "light"}/$accent"
                for ((surface, bg) in listOf("screen" to c.screen, "card" to c.card, "sheet" to c.sheet)) {
                    check("$t text on $surface", c.text, bg, 4.5)
                    check("$t secondary on $surface", c.textSecondary, bg, 4.5)
                    check("$t input border on $surface", c.inputBorder, bg, 3.0)
                    check("$t accent (icons, rings) on $surface", c.accent, bg, 3.0)
                    check("$t tint text on $surface", c.tintText, bg, 4.5)
                    check("$t danger on $surface", c.danger, bg, 4.5)
                    check("$t brass star on $surface", c.brass, bg, 3.0)
                }
                check("$t on-accent on accent", c.onAccent, c.accent, 4.5)
                check("$t tint text on tint", c.tintText, c.tint, 4.5)
                check("$t text on tint", c.text, c.tint, 4.5)
                check("$t attention text on attention", c.attentionText, c.attention, 4.5)
                check("$t text on attention", c.text, c.attention, 4.5)
                check("$t count on the lamp", c.onLamp, c.lamp, 4.5)
                check("$t secondary on tint", c.textSecondary, c.tint, 4.5)
                check("$t secondary on attention", c.textSecondary, c.attention, 4.5)
                check("$t toast text on toast", c.toastText, c.toast, 4.5)
                check("$t toast detail on toast", c.toastDetail, c.toast, 4.5)
                check("$t on-danger on danger", c.onDanger, c.danger, 4.5)
                check("$t on-camera on camera backdrop", c.onCamera, c.cameraBackdrop, 4.5)
                check("$t on-camera secondary on camera backdrop", c.onCameraSecondary, c.cameraBackdrop, 4.5)
                check("$t qr module on qr background", c.qrModule, c.qrBackground, 4.5)
                check("$t chip label on a chip that is off", c.text, c.card, 4.5)
                check("$t text on search pill", c.text, c.field, 4.5)
                check("$t secondary on search pill", c.textSecondary, c.field, 4.5)
                check("$t secondary on bottom bar", c.textSecondary, c.container, 4.5)
                check("$t active tab label on bottom bar", c.tintText, c.container, 4.5)
            }
            for ((i, tile) in allTileColors(dark).withIndex()) {
                check("${if (dark) "dark" else "light"} tile $i letter", tile.letter, tile.background, 4.5)
            }
        }
        assertTrue(failures.joinToString("\n"), failures.isEmpty())
    }

    /** The door (DESIGN.md §18) in both themes: words, field, button, bolt, pins and the error. */
    @Test
    fun everyDoorPairPasses() {
        for (dark in listOf(false, true)) {
            val d = doorColors(dark)
            val t = if (dark) "dark door" else "light door"
            check("$t text", d.text, d.surface, 4.5)
            check("$t soft words", d.soft, d.surface, 4.5)
            check("$t error", d.error, d.surface, 4.5)
            check("$t text on raised", d.text, d.raised, 4.5)
            check("$t soft words on raised", d.soft, d.raised, 4.5)
            check("$t words on bolt", d.onBolt, d.bolt, 4.5)
            check("$t typed text", d.fieldText, d.field, 4.5)
            check("$t field hint", d.fieldHint, d.field, 4.5)
            check("$t arrow", d.onGo, d.go, 4.5)
            check("$t bolt", d.bolt, d.surface, 3.0)
            check("$t pins", d.pin, d.surface, 3.0)
            check("$t error ring", d.errorRing, d.surface, 3.0)
        }
        assertTrue(failures.joinToString("\n"), failures.isEmpty())
    }

    @Test
    fun designTableValuesAreUnchanged() {
        val light = qaflColors(false)
        val dark = qaflColors(true)
        val table = mapOf(
            "screen" to Pair(light.screen, dark.screen) to (0xFFF7F4EE to 0xFF0D1919),
            "card" to Pair(light.card, dark.card) to (0xFFFFFDF9 to 0xFF122121),
            "sheet" to Pair(light.sheet, dark.sheet) to (0xFFF7F4EE to 0xFF0D1919),
            "hairline" to Pair(light.hairline, dark.hairline) to (0xFFE8E1D5 to 0xFF223737),
            "input" to Pair(light.inputBorder, dark.inputBorder) to (0xFF857B6C to 0xFF6F837F),
            "accent" to Pair(light.accent, dark.accent) to (0xFF007866 to 0xFF2CC9A0),
            "tint" to Pair(light.tint, dark.tint) to (0xFFDDF1E9 to 0xFF16382F),
            "attention" to Pair(light.attention, dark.attention) to (0xFFFBEFD3 to 0xFF33290F),
            "toast" to Pair(light.toast, dark.toast) to (0xFF1F1B16 to 0xFFE6EEEC),
        )
        for ((named, expected) in table) {
            val (name, actual) = named
            assertTrue(name, actual.first == Color(expected.first) && actual.second == Color(expected.second))
        }
    }

    @Test
    fun latinDigitsRespectsExplicitLocalePreference() {
        val defaultArabic = LatinDigitsContext.latin(Locale.forLanguageTag("ar-EG"))
        assertEquals("latn", defaultArabic.getUnicodeLocaleType("nu"))

        val explicitArab = LatinDigitsContext.latin(Locale.forLanguageTag("ar-EG-u-nu-arab"))
        assertEquals("arab", explicitArab.getUnicodeLocaleType("nu"))
    }

    @Test
    fun reducedMotionMakesDurationsInstant() {
        val m = DefaultQaflMetrics
        assertEquals(m.motionToastMs, motionDurationMs(m.motionToastMs, reducedMotion = false))
        assertEquals(0, motionDurationMs(m.motionToastMs, reducedMotion = true))
        assertEquals(0, motionDurationMs(m.motionScreenMs, reducedMotion = true))
    }

    @Test
    fun arabicTextDropsLetterSpacing() {
        val base = qaflTypeFor(FontFamily.SansSerif, FontFamily.Monospace, FontFamily.SansSerif)
        assertEquals(0.sp, base.largeTitle.letterSpacing)
        assertEquals(0.sp, base.hero.letterSpacing)
        assertEquals(0.sp, base.label.trackedFor("المفضلة").letterSpacing)
        assertEquals(0.1.sp, base.label.trackedFor("Favorites").letterSpacing)
    }
}
