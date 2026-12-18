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

import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.IntentFilter
import android.os.Handler
import android.os.Looper
import android.os.SystemClock
import androidx.core.content.ContextCompat
import androidx.lifecycle.DefaultLifecycleObserver
import androidx.lifecycle.LifecycleOwner
import androidx.lifecycle.ProcessLifecycleOwner

/**
 * Auto-lock (MOBILE.md §7): when the phone locks, and after the chosen minutes outside
 * Qafl. Leaving the app does not lock it by itself; the timer does.
 */
class AutoLock(
    private val context: Context,
    private val session: VaultSession,
    private val settings: () -> AppSettings,
) : DefaultLifecycleObserver {
    private val handler = Handler(Looper.getMainLooper())
    @Volatile
    private var leftAt = 0L
    private val lockNow = Runnable { session.lock() }

    private val screenOff = object : BroadcastReceiver() {
        override fun onReceive(context: Context, intent: Intent) {
            if (intent.action == Intent.ACTION_SCREEN_OFF && settings().lockOnScreenOff) session.lock()
        }
    }

    fun start() {
        ProcessLifecycleOwner.get().lifecycle.addObserver(this)
        ContextCompat.registerReceiver(
            context,
            screenOff,
            IntentFilter(Intent.ACTION_SCREEN_OFF),
            ContextCompat.RECEIVER_NOT_EXPORTED,
        )
    }

    override fun onStop(owner: LifecycleOwner) {
        leftAt = SystemClock.elapsedRealtime()
        handler.removeCallbacks(lockNow)
        handler.postDelayed(lockNow, settings().autoLockMinutes * MINUTE)
    }

    /**
     * Checks whether the auto-lock timeout has already elapsed while the app was
     * backgrounded or frozen (for services like Autofill/Passkeys that wake without
     * triggering [ProcessLifecycleOwner] `onStart`).
     */
    fun enforceTimeout() {
        val left = leftAt
        if (left != 0L && SystemClock.elapsedRealtime() - left >= settings().autoLockMinutes * MINUTE) {
            handler.removeCallbacks(lockNow)
            session.lock()
            leftAt = 0L
        }
    }

    override fun onStart(owner: LifecycleOwner) {
        handler.removeCallbacks(lockNow)
        // The handler may not have run while the process slept; check the elapsed time too.
        enforceTimeout()
        leftAt = 0L
    }

    private companion object {
        const val MINUTE = 60_000L
    }
}
