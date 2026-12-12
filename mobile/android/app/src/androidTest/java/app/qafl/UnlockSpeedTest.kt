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

import android.util.Log
import androidx.test.ext.junit.runners.AndroidJUnit4
import androidx.test.platform.app.InstrumentationRegistry
import app.qafl.core.QaflVault
import java.util.Locale
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith

/**
 * Unlock time by phase on the emulator, with the 640-item vault and a desktop-strength
 * key derivation (Argon2id, 64 MiB, 2 lanes, 3 passes). Reported, not enforced: an
 * emulator on a shared CI machine says little about a phone. Times only.
 */
@RunWith(AndroidJUnit4::class)
class UnlockSpeedTest {
    @Test
    fun reportUnlockPhases() {
        val bytes = InstrumentationRegistry.getInstrumentation().context.assets
            .open("large/large-640-phone.kdbx").use { it.readBytes() }
        repeat(3) { run ->
            val started = System.nanoTime()
            val vault = QaflVault.unlock(bytes, "large".toByteArray(), null, 256uL)
            val t = vault.unlockTimings()
            val listStarted = System.nanoTime()
            val items = vault.items()
            val listMs = (System.nanoTime() - listStarted) / 1e6
            val safetyStarted = System.nanoTime()
            vault.safety(System.currentTimeMillis() / 1000)
            val safetyMs = (System.nanoTime() - safetyStarted) / 1e6
            val totalMs = (System.nanoTime() - started) / 1e6
            assertTrue(items.size >= 640)
            Log.i(
                "QaflSpeed",
                "unlock run %d: key derivation %.1f, decrypt %.1f, parse %.1f, indexes %.1f, item list %.1f, safety %.1f, total %.1f ms".format(
                    Locale.ROOT, run + 1, t.kdfMs, t.decryptMs, t.parseMs, t.indexMs, listMs, safetyMs, totalMs,
                ),
            )
            vault.lock()
        }
    }
}
