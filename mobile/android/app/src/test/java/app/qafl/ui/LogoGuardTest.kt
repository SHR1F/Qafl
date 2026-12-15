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
}
