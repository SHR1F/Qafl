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

package app.qafl

import android.content.Context
import android.content.Intent
import androidx.core.content.pm.ShortcutInfoCompat
import androidx.core.content.pm.ShortcutManagerCompat
import androidx.core.graphics.drawable.IconCompat

/**
 * The launcher's long-press shortcuts: search, new item and the generator. Published at
 * start (not in XML, so the debug build's package works too). Each opens the app, which
 * asks for unlock first when it is locked.
 */
object Shortcuts {
    const val ACTION_SEARCH = "app.qafl.action.SEARCH"
    const val ACTION_NEW_ITEM = "app.qafl.action.NEW_ITEM"
    const val ACTION_GENERATOR = "app.qafl.action.GENERATOR"

    fun publish(context: Context) {
        fun shortcut(id: String, action: String, short: Int, long: Int, icon: Int) =
            ShortcutInfoCompat.Builder(context, id)
                .setShortLabel(context.getString(short))
                .setLongLabel(context.getString(long))
                .setIcon(IconCompat.createWithResource(context, icon))
                .setIntent(Intent(context, MainActivity::class.java).setAction(action))
                .build()
        runCatching {
            ShortcutManagerCompat.setDynamicShortcuts(
                context,
                listOf(
                    shortcut("search", ACTION_SEARCH, R.string.shortcut_search, R.string.shortcut_search_long, R.drawable.ic_shortcut_search),
                    shortcut("new_item", ACTION_NEW_ITEM, R.string.shortcut_new_item, R.string.shortcut_new_item, R.drawable.ic_shortcut_new),
                    shortcut("generator", ACTION_GENERATOR, R.string.shortcut_generator, R.string.shortcut_generator_long, R.drawable.ic_shortcut_generator),
                ),
            )
        }
    }
}
