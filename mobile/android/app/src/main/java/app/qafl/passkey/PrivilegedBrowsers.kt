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

package app.qafl.passkey

import android.content.Context

/**
 * The browsers trusted to say which website asks for a passkey: Android's privileged
 * allowlist format, read from `assets/privileged_browsers.json`. A browser not on the
 * list is refused rather than trusted, because only a listed browser's word about the
 * website can be relied on. The list is shipped with the app; nothing is downloaded.
 */
object PrivilegedBrowsers {
    @Volatile private var cached: String? = null

    fun json(context: Context): String =
        cached ?: runCatching { context.assets.open("privileged_browsers.json").bufferedReader().use { it.readText() } }
            .getOrDefault("""{"apps":[]}""")
            .also { cached = it }
}
