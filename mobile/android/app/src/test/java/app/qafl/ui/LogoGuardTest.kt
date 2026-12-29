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

package app.qafl.ui

import androidx.compose.ui.graphics.toArgb
import app.qafl.ui.components.QaflMarkShape
import app.qafl.ui.theme.doorColors
import java.io.File
import javax.xml.parsers.DocumentBuilderFactory
import kotlin.math.hypot
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertTrue
import org.junit.Test

/**
 * The logo is artwork, never the letter ق typed in a font (brief round 2, C). This
 * fails if app code or resources draw the letter on its own again, and checks that
 * the app's logo drawables are the artwork part for part.
 */
class LogoGuardTest {
    private val repo = File(System.getProperty("qafl.repoRoot") ?: "../../..")
    private val app = File(repo, "mobile/android/app/src/main")

    @Test
    fun noCodeOrResourceTypesTheLetterAsALogo() {
        // The letter alone in a Kotlin string, as ق, or as a whole XML text or attribute.
        val kotlin = Regex("\"\\s*(ق|\\\\u0642)\\s*\"")
        val xml = Regex(">\\s*ق\\s*<|\"\\s*ق\\s*\"")
        val offenders = app.walkTopDown().filter { it.isFile }.mapNotNull { file ->
            val text = file.readText()
            val hit = when (file.extension) {
                "kt" -> kotlin.containsMatchIn(text)
                "xml" -> xml.containsMatchIn(text)
                else -> false
            }
            if (hit) file.relativeTo(repo).path else null
        }.toList()
        assertTrue("These files type ق as a logo; use the Crest or R.drawable.qafl_logo instead: $offenders", offenders.isEmpty())
    }

    /** Every drawn part of an SVG or a vector drawable: shape, colour and stroke width, in order. */
    private data class Part(val kind: String, val numbers: List<Double>, val color: String, val stroke: Double)

    private fun numbers(text: String) = Regex("-?\\d+(?:\\.\\d+)?").findAll(text).map { it.value.toDouble() }.toList()

    private fun svgParts(file: File): List<Part> {
        val doc = DocumentBuilderFactory.newInstance().newDocumentBuilder().parse(file)
        val nodes = doc.documentElement.childNodes
        return (0 until nodes.length).mapNotNull { nodes.item(it) as? org.w3c.dom.Element }.map { e ->
            fun n(name: String) = e.getAttribute(name).ifEmpty { "0" }.toDouble()
            val stroke = n("stroke-width")
            val color = (if (stroke > 0) e.getAttribute("stroke") else e.getAttribute("fill")).uppercase()
            when (e.tagName) {
                "circle" -> Part("disc", listOf(n("cx"), n("cy"), n("r")), color, stroke)
                "rect" -> Part("pill", listOf(n("x"), n("y"), n("width"), n("height"), n("rx")), color, stroke)
                else -> Part("line", numbers(e.getAttribute("d")), color, stroke)
            }
        }
    }

    private fun drawableParts(file: File): List<Part> {
        val doc = DocumentBuilderFactory.newInstance().newDocumentBuilder().parse(file)
        val nodes = doc.getElementsByTagName("path")
        return (0 until nodes.length).map { nodes.item(it) as org.w3c.dom.Element }.map { e ->
            val data = e.getAttribute("android:pathData")
            val n = numbers(data)
            val stroke = e.getAttribute("android:strokeWidth").ifEmpty { "0" }.toDouble()
            val color = (if (stroke > 0) e.getAttribute("android:strokeColor") else e.getAttribute("android:fillColor")).uppercase()
            when {
                // M(x-r),y a(r)...   the generator's circle
                Regex("^M[\\d.]+,[\\d.]+ a").containsMatchIn(data) -> Part("disc", listOf(n[0] + n[2], n[1], n[2]), color, stroke)
                // M(x+r),y H(x+w-r) A(r),(r) .. (x+w),(y+r) V(y+h-r)   the generator's rounded rectangle
                Regex("^M[\\d.]+,[\\d.]+ H").containsMatchIn(data) -> {
                    val r = n[3]
                    Part("pill", listOf(n[0] - r, n[1], n[2] - n[0] + 2 * r, n[10] - n[1] + r, r), color, stroke)
                }
                else -> Part("line", n, color, stroke)
            }
        }
    }

    @Test
    fun everyLogoDrawableIsTheArtworkPartForPart() {
        for ((svg, xml) in listOf(
            "qafl-app.svg" to "qafl_logo.xml",
            "qafl-app-small.svg" to "qafl_logo_small.xml",
            "qafl-app-locked.svg" to "qafl_logo_locked.xml",
        )) {
            assertEquals(xml, svgParts(File(repo, "docs/design/qafl-logo/$svg")), drawableParts(File(app, "res/drawable/$xml")))
        }
        val tile = svgParts(File(repo, "docs/design/qafl-logo/qafl-app.svg")).first().color
        assertTrue("launcher plate $tile", File(app, "res/values/launcher.xml").readText().contains(tile, ignoreCase = true))
    }

    @Test
    fun theLiveMarkIsTheArtworkPartForPart() {
        val m = QaflMarkShape
        val stroke = m.STROKE.toDouble()
        val door = "#%06X".format(0xFFFFFF and doorColors(dark = false).surface.toArgb())
        fun disc(x: Float, y: Float, r: Float, color: String, width: Double = 0.0) =
            Part("disc", listOf(x, y, r).map { it.toDouble() }, color, width)
        val right = m.RING_X + m.RING_RADIUS
        val left = right - 2 * m.BOWL_RADIUS
        val letter = listOf(
            disc(m.RING_X, m.RING_Y, m.RING_RADIUS, "#FFFFFF", stroke),
            Part(
                "line",
                listOf(right, m.RING_Y, m.BOWL_BOTTOM, m.BOWL_RADIUS, m.BOWL_RADIUS, 0f, 0f, 1f, left, m.BOWL_BOTTOM, m.BOWL_TIP).map { it.toDouble() },
                "#FFFFFF",
                stroke,
            ),
        )
        val artwork = File(repo, "docs/design/qafl-logo")
        val open = letter + disc(m.PIN_FAR_X, m.PIN_Y, m.PIN_RADIUS, "#7CF0D0") + disc(m.PIN_NEAR_X, m.PIN_Y, m.PIN_RADIUS, "#7CF0D0")
        assertEquals(svgParts(File(artwork, "qafl-app.svg")).drop(1), open)
        val bolt = listOf(m.BOLT_X, m.BOLT_Y, m.BOLT_WIDTH, m.BOLT_HEIGHT, m.BOLT_HEIGHT / 2).map { it.toDouble() }
        val locked = letter + Part("pill", bolt, "#5FE0BD", 0.0) +
            disc(m.PIN_FAR_X, m.PIN_Y, m.HOLE_RADIUS, door) + disc(m.PIN_NEAR_X, m.PIN_Y, m.HOLE_RADIUS, door)
        assertEquals(svgParts(File(artwork, "qafl-app-locked.svg")).drop(1), locked)
    }

    @Test
    fun inAppLogoCornerRatioMatchesMasterAndNeverClippedToCircle() {
        val master = File(repo, "docs/design/qafl-logo/qafl-app.svg").readText()
        val masterSize = Regex("viewBox=\"0 0 (\\d+) (\\d+)\"").find(master)!!.groupValues[1].toDouble()
        val masterRx = Regex("rx=\"(\\d+)\"").find(master)!!.groupValues[1].toDouble()
        val expectedRatio = masterRx / masterSize // 58 / 256 = 22.65625%

        val logoFile = File(app, "res/drawable/qafl_logo.xml")
        val doc = DocumentBuilderFactory.newInstance().newDocumentBuilder().parse(logoFile)
        val vector = doc.documentElement
        val vpW = vector.getAttribute("android:viewportWidth").toDouble()
        val vpH = vector.getAttribute("android:viewportHeight").toDouble()
        val widthDp = vector.getAttribute("android:width").removeSuffix("dp").toDouble()
        val heightDp = vector.getAttribute("android:height").removeSuffix("dp").toDouble()
        assertEquals("square viewport", vpW, vpH, 1e-6)
        assertEquals("master viewport size", masterSize, vpW, 1e-6)
        assertTrue("intrinsic size >= 78dp so hero crests never upscale: ${widthDp}dp", widthDp >= 78.0 && heightDp >= 78.0)

        val tilePath = doc.getElementsByTagName("path").item(0).attributes
            .getNamedItem("android:pathData").nodeValue
        val cornerMatch = Regex("""M(\d+(?:\.\d+)?),0\s+H(\d+(?:\.\d+)?)\s+A(\d+(?:\.\d+)?),(\d+(?:\.\d+)?)""").find(tilePath)
        assertNotNull("rounded-square tile path expected in qafl_logo.xml", cornerMatch)
        val rx = cornerMatch!!.groupValues[1].toDouble()
        val topEnd = cornerMatch.groupValues[2].toDouble()
        val arcRx = cornerMatch.groupValues[3].toDouble()
        val arcRy = cornerMatch.groupValues[4].toDouble()
        assertEquals("symmetric corner", vpW - rx, topEnd, 1e-4)
        assertEquals("circular arc rx", rx, arcRx, 1e-4)
        assertEquals("circular arc ry", rx, arcRy, 1e-4)
        assertEquals("corner ratio 58/256", expectedRatio, rx / vpW, 1e-4)

        // No composable may wrap Crest(...) inside a CircleShape clip.
        val circleCrest = Regex("""\.clip\(\s*CircleShape\s*\)[^{}]{0,260}\{\s*Crest\(""", setOf(RegexOption.DOT_MATCHES_ALL))
        val clippedOffenders = File(app, "java").walkTopDown()
            .filter { it.isFile && it.extension == "kt" }
            .filter { circleCrest.containsMatchIn(it.readText()) }
            .map { it.relativeTo(repo).path }
            .toList()
        assertTrue("Crest must never be clipped to CircleShape: $clippedOffenders", clippedOffenders.isEmpty())
    }

    @Test
    fun launcherAdaptiveIconHasNoBackgroundShapeInForeground() {
        val master = File(repo, "docs/design/qafl-logo/qafl-app.svg").readText()
        val brandFill = Regex("fill=\"(#[0-9A-Fa-f]{6})\"").find(master)!!.groupValues[1]

        val adaptiveXml = File(app, "res/mipmap-anydpi-v26/ic_launcher.xml").readText()
        assertTrue("adaptive background layer", adaptiveXml.contains("@color/qafl_launcher_background"))
        assertTrue("adaptive foreground layer", adaptiveXml.contains("@drawable/ic_launcher_foreground"))
        assertTrue("adaptive monochrome layer", adaptiveXml.contains("<monochrome"))

        val manifestXml = File(app, "AndroidManifest.xml").readText()
        assertTrue("manifest icon", manifestXml.contains("android:icon=\"@mipmap/ic_launcher\""))
        assertTrue("manifest roundIcon matches", manifestXml.contains("android:roundIcon=\"@mipmap/ic_launcher\""))

        val fgFile = File(app, "res/drawable/ic_launcher_foreground.xml")
        val fgText = fgFile.readText()
        assertFalse("foreground must not draw brand teal tile", fgText.contains(brandFill, ignoreCase = true))

        val doc = DocumentBuilderFactory.newInstance().newDocumentBuilder().parse(fgFile)
        val vector = doc.documentElement
        assertEquals("108", vector.getAttribute("android:viewportWidth"))
        assertEquals("108", vector.getAttribute("android:viewportHeight"))

        // Only the mark: everything the artwork draws on its tile, in the same colours.
        val mark = svgParts(File(repo, "docs/design/qafl-logo/qafl-app.svg")).drop(1)
        assertEquals("foreground is the mark without the tile", mark, drawableParts(fgFile))

        // The outer group keeps the whole mark inside the 66 dp safe zone (radius 33 around 54,54).
        val outerGroup = doc.getElementsByTagName("group").item(0).attributes
        val scale = outerGroup.getNamedItem("android:scaleX").nodeValue.toDouble()
        val tx = outerGroup.getNamedItem("android:translateX").nodeValue.toDouble()
        val ty = outerGroup.getNamedItem("android:translateY").nodeValue.toDouble()
        for (disc in mark.filter { it.kind == "disc" }) {
            val (x, y, r) = disc.numbers
            val reach = hypot(tx + scale * x - 54.0, ty + scale * y - 54.0) + scale * (r + disc.stroke / 2)
            assertTrue("the mark exceeds the 66 dp safe zone ($reach > 33)", reach <= 33.0)
        }
    }
}
