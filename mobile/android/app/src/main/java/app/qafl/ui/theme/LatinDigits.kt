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

import android.content.Context
import android.content.ContextWrapper
import android.content.res.Configuration
import android.content.res.Resources
import android.os.LocaleList
import java.util.Locale

/**
 * Western digits (0–9) by default in every language, unless the system locale explicitly
 * specifies a numbering system (Unicode `nu` keyword, redesign-spec-2026-12.md §4). The
 * language and right-to-left layout are unchanged.
 */
class LatinDigitsContext(base: Context) : ContextWrapper(base) {
    private var cachedFor: LocaleList? = null
    private var cached: Resources? = null

    override fun getResources(): Resources {
        val baseResources = super.getResources()
        val locales = baseResources.configuration.locales
        val hit = cached
        if (hit != null && locales == cachedFor) return hit
        val config = Configuration(baseResources.configuration).apply { setLocales(withLatinDigits(locales)) }
        val made = baseContext.createConfigurationContext(config).resources
        cachedFor = locales
        cached = made
        return made
    }

    companion object {
        fun withLatinDigits(locales: LocaleList): LocaleList =
            LocaleList(*Array(locales.size()) { i -> latin(locales[i]) })

        fun latin(locale: Locale): Locale =
            if (!locale.getUnicodeLocaleType("nu").isNullOrEmpty()) {
                locale
            } else {
                Locale.Builder().setLocale(locale).setUnicodeLocaleKeyword("nu", "latn").build()
            }
    }
}
