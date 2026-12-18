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

package app.qafl.data

import android.content.ClipData
import android.content.ClipDescription
import android.content.ClipboardManager
import android.content.Context
import android.os.Build
import android.os.Handler
import android.os.Looper
import android.os.PersistableBundle

/**
 * Copies values for the user (MOBILE.md §7): secrets are marked sensitive so Android 13+
 * hides them in the clipboard preview, and Qafl clears the clipboard after the chosen time
 * if it still holds Qafl's copy. If Android stops the app first, Android's own clipboard
 * expiry is the fallback.
 */
class SecureClipboard(context: Context) {
    private val manager = context.getSystemService(ClipboardManager::class.java)
    private val handler = Handler(Looper.getMainLooper())
    private var ours = false
    /** Change notices still to come for Qafl's own copies (they arrive after setPrimaryClip). */
    private var ownChanges = 0
    private val clear = Runnable {
        if (ours) {
            ours = false
            ownChanges = 0
            runCatching { manager.clearPrimaryClip() }
        }
    }

    init {
        manager.addPrimaryClipChangedListener {
            // Anything copied after Qafl's value (by the user or another app) is left alone.
            if (ownChanges > 0) ownChanges-- else ours = false
        }
    }

    /**
     * Copies [value]. A secret arrives as bytes and is wiped here; the clipboard itself
     * can only hold text, which Android keeps until it is cleared.
     */
    fun copy(value: ByteArray, sensitive: Boolean, clearAfterSeconds: Int) {
        val text = value.decodeToString()
        value.fill(0)
        copyText(text, sensitive, clearAfterSeconds)
    }

    fun copyText(text: String, sensitive: Boolean, clearAfterSeconds: Int) {
        val action = Runnable {
            val clip = ClipData.newPlainText("Qafl", text)
            if (sensitive) {
                val extras = PersistableBundle()
                if (Build.VERSION.SDK_INT >= 33) {
                    extras.putBoolean(ClipDescription.EXTRA_IS_SENSITIVE, true)
                } else {
                    extras.putBoolean("android.content.extra.IS_SENSITIVE", true)
                }
                clip.description.extras = extras
            }
            // Cap at 1 so missed callbacks on backgrounded/unfocused windows never drift upward.
            ownChanges = 1
            manager.setPrimaryClip(clip)
            ours = true
            handler.removeCallbacks(clear)
            handler.postDelayed(clear, clearAfterSeconds * 1000L)
        }
        if (Looper.myLooper() == Looper.getMainLooper()) action.run() else handler.post(action)
    }

    /** Clears Qafl's copy now (when the vault locks). */
    fun clearNow() {
        val action = Runnable {
            handler.removeCallbacks(clear)
            clear.run()
        }
        if (Looper.myLooper() == Looper.getMainLooper()) action.run() else handler.post(action)
    }
}
