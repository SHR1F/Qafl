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

import java.util.UUID

/** What Android's save prompt captured: who it was for, the user name and the password. */
class PendingSave(val target: FillTarget, val username: String, val password: ByteArray)

/**
 * Hands a captured sign-in from the autofill service to the save sheet in memory, so the
 * password never travels in an intent. Entries are taken once and expire after two minutes.
 */
object PendingSaves {
    private const val LIFETIME_MS = 120_000L
    private val entries = LinkedHashMap<String, Pair<Long, PendingSave>>()

    @Synchronized
    fun put(save: PendingSave, now: Long = System.currentTimeMillis()): String {
        prune(now)
        val token = UUID.randomUUID().toString()
        entries[token] = now to save
        return token
    }

    @Synchronized
    fun take(token: String, now: Long = System.currentTimeMillis()): PendingSave? {
        prune(now)
        return entries.remove(token)?.second
    }

    /** Reads a pending save without consuming it, so activity rotation does not drop it. */
    @Synchronized
    fun peek(token: String, now: Long = System.currentTimeMillis()): PendingSave? {
        prune(now)
        return entries[token]?.second
    }

    /** Removes and wipes a pending save once the sheet finishes saving or is dismissed. */
    @Synchronized
    fun discard(token: String, now: Long = System.currentTimeMillis()) {
        prune(now)
        entries.remove(token)?.second?.password?.fill(0)
    }

    private fun prune(now: Long) {
        val it = entries.entries.iterator()
        while (it.hasNext()) {
            val (time, save) = it.next().value
            if (now - time > LIFETIME_MS) {
                save.password.fill(0)
                it.remove()
            }
        }
    }
}
