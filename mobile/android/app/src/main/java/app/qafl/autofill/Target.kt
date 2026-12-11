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

package app.qafl.autofill

/**
 * Who is asking to be filled (MOBILE.md §6.3). A web domain counts only when a known
 * browser reports it; any other app that reports one is matched by its package instead.
 */
data class FillTarget(val packageName: String, val webHost: String?) {
    val isWeb: Boolean get() = webHost != null

    companion object {
        /** Browsers trusted to report the page's domain truthfully. */
        val KNOWN_BROWSERS = setOf(
            "com.android.chrome",
            "com.chrome.beta",
            "com.chrome.dev",
            "com.chrome.canary",
            "org.chromium.chrome",
            "org.mozilla.firefox",
            "org.mozilla.firefox_beta",
            "org.mozilla.fenix",
            "org.mozilla.focus",
            "org.mozilla.klar",
            "com.sec.android.app.sbrowser",
            "com.sec.android.app.sbrowser.beta",
            "com.microsoft.emmx",
            "com.brave.browser",
            "com.duckduckgo.mobile.android",
            "com.vivaldi.browser",
            "com.opera.browser",
            "com.opera.mini.native",
            "com.kiwibrowser.browser",
            "org.torproject.torbrowser",
            "com.ecosia.android",
            "app.vanadium.browser",
            "us.spotco.mulch",
            "org.bromite.bromite",
            "com.yandex.browser",
            "mark.via.gp",
        )

        fun of(packageName: String, webDomain: String?, browsersAllowed: Boolean): FillTarget? {
            val trustedWeb = packageName in KNOWN_BROWSERS
            if (trustedWeb && !browsersAllowed) return null
            val host = webDomain
                ?.trim()
                ?.lowercase()
                ?.takeIf { trustedWeb && it.isNotEmpty() && '/' !in it && ' ' !in it }
            // A browser with no reported domain has nothing to match.
            if (trustedWeb && host == null) return null
            return FillTarget(packageName, host)
        }
    }
}
