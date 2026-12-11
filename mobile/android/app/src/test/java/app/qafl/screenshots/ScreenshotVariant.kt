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

package app.qafl.screenshots

import org.robolectric.RuntimeEnvironment

/**
 * The eight looks every screen is captured in: light and dark, English and Arabic
 * (right to left), at font scale 1.0 and 2.0. The window is a 390 × 844 dp phone at
 * xxhdpi, the size of the mockups.
 */
enum class ScreenshotVariant(val dark: Boolean, val arabic: Boolean, val fontScale: Float) {
    LIGHT(false, false, 1f),
    DARK(true, false, 1f),
    LIGHT_AR(false, true, 1f),
    DARK_AR(true, true, 1f),
    LIGHT_LARGE(false, false, 2f),
    DARK_LARGE(true, false, 2f),
    LIGHT_AR_LARGE(false, true, 2f),
    DARK_AR_LARGE(true, true, 2f),
    ;

    val fileSuffix: String
        get() = buildString {
            append(if (dark) "dark" else "light")
            if (arabic) append("_ar")
            if (fontScale > 1f) append("_x2")
        }

    /** Applies this look to Robolectric before the content is set. */
    fun apply() {
        val locale = if (arabic) "ar-ldrtl" else "en-ldltr"
        val night = if (dark) "night" else "notnight"
        RuntimeEnvironment.setQualifiers("$locale-w390dp-h844dp-port-$night-xxhdpi")
        RuntimeEnvironment.setFontScale(fontScale)
    }

    companion object {
        /** Parameters for a ParameterizedRobolectricTestRunner. */
        fun all(): List<Array<Any>> = entries.map { arrayOf<Any>(it) }
    }
}

/** Where every capture goes; CI uploads this folder. */
fun screenshotPath(screen: String, variant: ScreenshotVariant): String =
    "src/test/screenshots/${screen}_${variant.fileSuffix}.png"
