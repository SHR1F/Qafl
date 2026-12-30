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

package app.qafl.ui.vault

/*
 * The same keys on an English and on an Arabic keyboard, for a search typed with the wrong one
 * switched on: "lum" and "معة" are the same three keys.
 */
private const val ENGLISH = "qwertyuiop[]asdfghjkl;'zxcvnm,./`"
private const val ARABIC = "ضصثقفغعهخحجدشسيبلاتنمكطئءؤرىةوزظذ"

/** The b key writes two letters on an Arabic keyboard. */
private const val LAM_ALEF = "لا"

/** What [text] would have been with the other language's keyboard, or null when nothing in it would change. */
fun otherLayout(text: String): String? {
    val lower = text.lowercase()
    val toEnglish = lower.any { it in ARABIC }
    val out = StringBuilder(lower.length)
    var i = 0
    while (i < lower.length) {
        val ch = lower[i]
        when {
            toEnglish && lower.startsWith(LAM_ALEF, i) -> {
                out.append('b')
                i++
            }
            toEnglish -> out.append(ARABIC.indexOf(ch).let { if (it >= 0) ENGLISH[it] else ch })
            ch == 'b' -> out.append(LAM_ALEF)
            else -> out.append(ENGLISH.indexOf(ch).let { if (it >= 0) ARABIC[it] else ch })
        }
        i++
    }
    return out.toString().takeIf { it != lower }
}
