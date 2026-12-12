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

import androidx.compose.ui.test.junit4.createComposeRule
import androidx.test.platform.app.InstrumentationRegistry
import app.qafl.core.ItemSummary
import app.qafl.core.QaflVault
import app.qafl.ui.safetyGroups
import app.qafl.ui.screens.SafetyCheck
import app.qafl.ui.screens.SafetyListScreen
import app.qafl.ui.theme.QaflTheme
import org.junit.Assert.fail
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.junit.runners.Parameterized

/** Temporary: where the memory goes when a Safety list opens with the large vault. */
@RunWith(Parameterized::class)
class SafetyMemoryDiagTest(private val variant: String) {
    @get:Rule
    val compose = createComposeRule()

    private fun usedMb(): Long {
        val r = Runtime.getRuntime()
        repeat(3) { System.gc(); Runtime.getRuntime().runFinalization() }
        return (r.totalMemory() - r.freeMemory()) / (1024 * 1024)
    }

    @Test
    fun measure() {
        val m0 = usedMb()
        val bytes = InstrumentationRegistry.getInstrumentation().context.assets.open("large/large-640.kdbx").use { it.readBytes() }
        val vault = QaflVault.unlock(bytes, "large".toByteArray(), null, 256uL)
        val items = vault.items()
        val m1 = usedMb()
        val report = vault.safety(System.currentTimeMillis() / 1000)
        vault.lock()
        var groups = safetyGroups(items, report, SafetyCheck.Weak)
        val m2 = usedMb()
        groups = when (variant) {
            "short" -> groups.map { g -> g.mapIndexed { i, it -> it.copy(title = "Item $i", subtitle = "user$i") } }
            "twenty" -> groups.map { it.take(20) }
            "odd" -> groups.map { g -> g.filter { it.title.length > 60 || it.title.any { c -> c.code == 0x0301 || c.code == 0x202E || c == '\n' } } }
            else -> groups
        }
        val rows = groups.sumOf { it.size }
        val longest = groups.flatten().maxOfOrNull { it.title.length } ?: 0
        val start = System.nanoTime()
        compose.setContent { QaflTheme { SafetyListScreen("Check", "Why.", groups, onBack = {}, onOpen = {}) } }
        compose.waitForIdle()
        val ms = (System.nanoTime() - start) / 1_000_000
        val m3 = usedMb()
        fail("DIAG $variant: rows=$rows longestTitle=$longest heapMB start=$m0 afterItems=$m1 afterSafety=$m2 afterCompose=$m3 composeMs=$ms max=${Runtime.getRuntime().maxMemory() / 1048576}")
    }

    companion object {
        @JvmStatic
        @Parameterized.Parameters(name = "{0}")
        fun params(): List<Array<Any>> = listOf("odd", "twenty", "short", "real").map { arrayOf<Any>(it) }
    }
}
