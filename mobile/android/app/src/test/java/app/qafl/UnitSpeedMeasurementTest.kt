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
import androidx.compose.ui.test.onNodeWithTag
import androidx.compose.ui.test.performScrollToKey
import androidx.compose.ui.unit.dp
import app.qafl.core.EditField
import app.qafl.core.ItemEdit
import app.qafl.core.QaflVault
import app.qafl.ui.buildVaultIndex
import app.qafl.ui.screens.VaultTab
import app.qafl.ui.screens.VaultTabActions
import app.qafl.ui.screens.VaultTabState
import app.qafl.ui.theme.QaflTheme
import java.util.Locale
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode

/**
 * Unit-level speed measurements (matching SpeedBudgetTest / UnlockSpeedTest style) on a
 * 640-item vault so timings can be gathered directly with `testDebugUnitTest` without an
 * emulator: unlock-to-first-list-frame, search keystroke to results, open item, and Safety
 * running while scrolling/reading concurrently.
 */
@RunWith(RobolectricTestRunner::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
@Config(sdk = [35])
class UnitSpeedMeasurementTest {
    @get:Rule
    val compose = createComposeRule()

    private inline fun millis(block: () -> Unit): Double {
        val started = System.nanoTime()
        block()
        return (System.nanoTime() - started) / 1_000_000.0
    }

    private fun buildTestVaultBytes(count: Int = 640): ByteArray {
        val vault = QaflVault.create("Speed640", "speed".encodeToByteArray(), 8u, 1u)
        val enWords = listOf("Lumen", "Harbor", "Cedar", "Atlas", "Nova", "Pixel", "Orbit", "Maple")
        val arWords = listOf("بنك", "متجر", "بريد", "سفر", "عمل", "حساب", "أحمد", "إبراهيم")
        try {
            for (i in 0 until count) {
                val title = if (i % 3 == 0) "${arWords[i % arWords.size]} $i" else "${enWords[i % enWords.size]} Site $i"
                val pw = when (i % 10) {
                    0 -> "123456"
                    1 -> "Shared-Reused-Pass-2026!"
                    else -> "Qx%04x-Zr%04x-%d!".format(i * 37, i * 91, i % 97)
                }
                val url = if (i % 5 == 0) "https://github.com/account/$i" else "https://login.site${i % 200}.example/$i"
                val otp = if (i % 10 == 0) "otpauth://totp/Site:u?secret=JBSWY3DPEHPK3PXP".encodeToByteArray() else ByteArray(0)
                vault.createItem(
                    "login",
                    null,
                    ItemEdit(
                        title = title,
                        fields = listOf(
                            EditField("UserName", "user$i@site${i % 200}.example".encodeToByteArray(), false),
                            EditField("Password", pw.encodeToByteArray(), true),
                        ),
                        url = url,
                        notes = ByteArray(0),
                        otp = otp,
                        favorite = i % 15 == 0,
                    ),
                )
            }
            return vault.save()
        } finally {
            vault.lock()
        }
    }

    @Test
    fun measureUnlockSearchOpenAndConcurrentSafety() {
        val bytes = buildTestVaultBytes(640)
        val noActions = VaultTabActions({}, {}, {}, {}, {}, {}, {}, {}, {})

        // 1. Unlock-to-first-list-frame.
        lateinit var vault: QaflVault
        lateinit var index: app.qafl.ui.VaultIndex
        val unlockToFirstFrameMs = millis {
            vault = QaflVault.unlock(bytes, "speed".encodeToByteArray(), null, 256uL)
            val items = vault.items()
            index = buildVaultIndex(items, Locale.US)
            compose.setContent {
                QaflTheme {
                    VaultTab(
                        state = VaultTabState(
                            vaultName = "Speed640",
                            itemCount = items.size,
                            recent = index.recent,
                            favorites = index.favorites,
                            all = index.all,
                            chips = index.chips,
                            canCreate = true,
                            sections = app.qafl.ui.vault.sectionedList(index.all, app.qafl.ui.vault.VaultSort.Name, Locale.US, neverUsedLabel = ""),
                        ),
                        actions = noActions,
                        bottomPadding = 0.dp,
                    )
                }
            }
            compose.waitForIdle()
        }

        try {
            val t = vault.unlockTimings()
            assertEquals(640, index.all.size)

            // 2. Search keystroke to results (using cached byId map, warm + measured).
            val keystrokes = listOf("l", "lu", "lum", "lumen", "ب", "بن", "بنك", "site4", "site42", "user9")
            keystrokes.forEach { q -> vault.search(q, 200u).mapNotNull { index.byId[it] } }
            val searchTimes = mutableListOf<Double>()
            repeat(3) {
                for (q in keystrokes) {
                    searchTimes += millis {
                        val found = vault.search(q, 200u).mapNotNull { index.byId[it] }
                        assertTrue(found.isNotEmpty())
                    }
                }
            }
            searchTimes.sort()
            val searchP95 = searchTimes[(searchTimes.size * 95 / 100).coerceAtMost(searchTimes.lastIndex)]

            // 3. Open item (detail + health BEFORE Safety runs, verifying no full-vault stall).
            val sampleId = index.all.first().id
            val openBeforeSafetyMs = millis {
                val detail = vault.item(sampleId)
                val health = vault.itemHealth(sampleId, 1_800_000_000L)
                assertEquals(sampleId, detail.summary.id)
                assertNotNull(health)
            }

            // 4. Safety running on background thread while scrolling/reading concurrently.
            var safetyMs = 0.0
            var safetyError: Throwable? = null
            val safetyThread = Thread {
                try {
                    safetyMs = millis { vault.safety(1_800_000_000L) }
                } catch (e: Throwable) {
                    safetyError = e
                }
            }
            safetyThread.start()

            val concurrentReadTimes = mutableListOf<Double>()
            repeat(10) { i ->
                concurrentReadTimes += millis {
                    val id = index.all[i * 50].id
                    assertNotNull(vault.item(id))
                    assertTrue(vault.search("Lumen", 50u).isNotEmpty())
                    val pw = vault.fieldValue(id, "Password")
                    assertTrue(pw.isNotEmpty())
                    pw.fill(0)
                    vault.matchesForHost("login.site1.example")
                }
            }
            safetyThread.join(60_000)
            assertNull(safetyError)
            concurrentReadTimes.sort()
            val concurrentReadP95 = concurrentReadTimes[(concurrentReadTimes.size * 95 / 100).coerceAtMost(concurrentReadTimes.lastIndex)]

            // Cached open item (AFTER Safety populated the per-item cache).
            val openAfterSafetyMs = millis {
                val detail = vault.item(sampleId)
                val health = vault.itemHealth(sampleId, 1_800_000_000L)
                assertEquals(sampleId, detail.summary.id)
                assertNotNull(health)
            }

            println(
                (
                    "QaflUnitSpeed(640 items): unlock->firstFrame=%.2f ms (kdf=%.2f, decrypt=%.2f, parse=%.2f, index=%.2f), " +
                        "searchP95=%.2f ms, openItem(preSafety)=%.2f ms, openItem(cached)=%.2f ms, " +
                        "safetyBg=%.2f ms, concurrentReadP95=%.2f ms"
                    ).format(
                        Locale.ROOT,
                        unlockToFirstFrameMs,
                        t.kdfMs,
                        t.decryptMs,
                        t.parseMs,
                        t.indexMs,
                        searchP95,
                        openBeforeSafetyMs,
                        openAfterSafetyMs,
                        safetyMs,
                        concurrentReadP95,
                    ),
            )
            // Generous unit-level sanity gates (avoid CI flakiness while catching real regressions).
            assertTrue("search p95 $searchP95 ms", searchP95 < 100.0)
            assertTrue("open item cached $openAfterSafetyMs ms", openAfterSafetyMs < 50.0)
        } finally {
            vault.lock()
        }
    }
}
