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
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Test
import org.junit.runner.RunWith

/**
 * MOBILE.md §10 speed budgets for the work Rust does, on a 10,000-item vault, with the
 * design's 2× allowance for an emulator. The timings are written to the log as numbers
 * only. Drawing time is not included: that needs Macrobenchmark on a real phone.
 */
@RunWith(AndroidJUnit4::class)
class SpeedBudgetTest {
    private lateinit var vault: QaflVault

    private fun fixture(): ByteArray =
        InstrumentationRegistry.getInstrumentation().context.assets.open("speed/speed-10000.kdbx").use { it.readBytes() }

    private inline fun millis(block: () -> Unit): Double {
        val start = System.nanoTime()
        block()
        return (System.nanoTime() - start) / 1_000_000.0
    }

    private fun report(name: String, value: Double, budget: Double) {
        Log.i("QaflSpeed", "$name: ${"%.2f".format(value)} ms (budget ${"%.0f".format(budget)} ms)")
        assertTrue("$name took $value ms, budget $budget ms", value < budget)
    }

    @Before
    fun open() {
        vault = QaflVault.unlock(fixture(), "speed".toByteArray(), null, 256uL)
    }

    @After
    fun close() = vault.lock()

    @Test
    fun theVaultTabDataIsReadyFast() {
        // Warm up once (class loading, first JNA call), then measure.
        vault.items()
        val list = millis { assertEquals(10_000, vault.items().size) }
        report("items for the Vault tab, 10,000 items", list, BUDGET_UNLOCK_TO_LIST)
    }

    @Test
    fun oneSearchKeystrokeIsOneFrame() {
        val typing = listOf("l", "lu", "lum", "lume", "lumen", "lumen b", "lumen ba", "lumen ban", "ب", "بن", "بنك", "site4", "site42", "user9", "00042")
        repeat(2) { typing.forEach { vault.search(it, 50u) } }
        val times = mutableListOf<Double>()
        repeat(4) { typing.forEach { q -> times += millis { vault.search(q, 50u) } } }
        times.sort()
        val p95 = times[(times.size * 95 / 100).coerceAtMost(times.lastIndex)]
        report("search keystroke p95, 10,000 items", p95, BUDGET_KEYSTROKE)
    }

    @Test
    fun autofillMatchingIsFast() {
        vault.matchesForHost("login.site1.example")
        val times = (0 until 20).map { i ->
            millis { assertTrue(vault.matchesForHost("login.site${i * 37 % 997}.example").isNotEmpty()) }
        }.sorted()
        report("autofill matching, slowest of 20", times.last(), BUDGET_AUTOFILL)
    }

    private companion object {
        // MOBILE.md §10 budgets × 2 for an emulator.
        const val BUDGET_UNLOCK_TO_LIST = 200.0
        const val BUDGET_KEYSTROKE = 32.0
        const val BUDGET_AUTOFILL = 200.0
    }
}
