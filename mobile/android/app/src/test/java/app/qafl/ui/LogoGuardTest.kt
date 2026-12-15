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
 * the app's logo drawable still matches the master file's colour, corner and scale.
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

    @Test
    fun theLogoDrawableMatchesTheMaster() {
        val master = File(repo, "docs/design/qafl-logo/qafl-app.svg").readText()
        val drawable = File(app, "res/drawable/qafl_logo.xml").readText()
        val fill = Regex("fill=\"(#[0-9A-Fa-f]{6})\"").find(master)!!.groupValues[1]
        val corner = Regex("rx=\"(\\d+)\"").find(master)!!.groupValues[1]
        val scale = Regex("scale\\(([0-9.]+)\\)").find(master)!!.groupValues[1]
        assertTrue("tile colour $fill", drawable.contains("android:fillColor=\"$fill\"", ignoreCase = true))
        assertTrue("tile corner $corner", drawable.contains("M$corner,0 "))
        assertTrue("mark scale $scale", drawable.contains("android:scaleX=\"$scale\""))
        for (part in listOf("A66,66 0 0,1 62,146 V128", "a28,28 0 1,0 56,0", "M124,44", "M168,44")) {
            assertTrue("mark part $part", drawable.contains(part))
        }
        val launcher = File(app, "res/values/launcher.xml").readText()
        assertTrue("launcher plate $fill", launcher.contains(fill, ignoreCase = true))
    }

    @Test
    fun theSmallLogoDrawableMatchesTheSmallMaster() {
        val master = File(repo, "docs/design/qafl-logo/qafl-app-small.svg").readText()
        val drawable = File(app, "res/drawable/qafl_logo_small.xml").readText()
        val fill = Regex("fill=\"(#[0-9A-Fa-f]{6})\"").find(master)!!.groupValues[1]
        val corner = Regex("rx=\"(\\d+)\"").find(master)!!.groupValues[1]
        val scale = Regex("scale\\(([0-9.]+)\\)").find(master)!!.groupValues[1]
        assertTrue("small tile colour $fill", drawable.contains("android:fillColor=\"$fill\"", ignoreCase = true))
        assertTrue("small tile corner $corner", drawable.contains("M$corner,0 "))
        assertTrue("small mark scale $scale", drawable.contains("android:scaleX=\"$scale\""))
        for (part in listOf("A66,66 0 0,1 62,146 V128", "a28,28 0 1,0 56,0", "strokeWidth=\"32\"", "strokeWidth=\"34\"", "M120,44", "M166,44")) {
            assertTrue("small mark part $part", drawable.contains(part))
        }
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

        val paths = doc.getElementsByTagName("path")
        assertEquals("foreground must contain only the 4 white mark paths (no background tile)", 4, paths.length)
        for (i in 0 until paths.length) {
            val attrs = paths.item(i).attributes
            val data = attrs.getNamedItem("android:pathData")?.nodeValue.orEmpty()
            val fill = attrs.getNamedItem("android:fillColor")?.nodeValue
            val stroke = attrs.getNamedItem("android:strokeColor")?.nodeValue
            assertFalse("no tile background path in foreground: $data", data.startsWith("M58,0") || data.startsWith("M56,0") || data.startsWith("M0,0"))
            assertTrue("foreground path $i must be white", fill.equals("#FFFFFF", ignoreCase = true) || stroke.equals("#FFFFFF", ignoreCase = true))
            if (fill != null) assertTrue("foreground fill must be white, was $fill", fill.equals("#FFFFFF", ignoreCase = true))
        }

        // Verify the foreground outer group keeps the mark inside the 66 dp safe zone (radius 33 around 54,54).
        val outerGroup = doc.getElementsByTagName("group").item(0).attributes
        val scale = outerGroup.getNamedItem("android:scaleX").nodeValue.toDouble()
        val tx = outerGroup.getNamedItem("android:translateX").nodeValue.toDouble()
        val ty = outerGroup.getNamedItem("android:translateY").nodeValue.toDouble()
        // Farthest point of the 0.86-scaled mark in 256 space: top-right dot center (176.16, 56.60) + r=13.76.
        val dotX = tx + scale * (128.0 + 0.86 * (184.0 - 128.0))
        val dotY = ty + scale * (134.0 + 0.86 * (44.0 - 134.0))
        val dotR = scale * 0.86 * 16.0
        val maxRadius = hypot(dotX - 54.0, dotY - 54.0) + dotR
        assertTrue("foreground mark exceeds 66dp safe zone (radius $maxRadius > 33)", maxRadius <= 33.0)
    }
}
