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

import android.net.Uri
import android.util.Log
import androidx.compose.ui.test.junit4.createAndroidComposeRule
import androidx.compose.ui.test.onNodeWithTag
import androidx.compose.ui.test.performClick
import androidx.compose.ui.test.performScrollTo
import androidx.compose.ui.test.performTouchInput
import androidx.compose.ui.test.swipeUp
import androidx.metrics.performance.FrameData
import androidx.metrics.performance.JankStats
import androidx.test.core.app.ApplicationProvider
import androidx.test.ext.junit.runners.AndroidJUnit4
import androidx.test.platform.app.InstrumentationRegistry
import app.qafl.data.UnlockResult
import app.qafl.data.VaultRef
import app.qafl.ui.components.Tab
import app.qafl.ui.screens.SAFETY_LIST_TAG
import app.qafl.ui.screens.SafetyCheck
import app.qafl.ui.screens.VAULT_LIST_TAG
import app.qafl.ui.screens.safetyCheckTag
import java.io.File
import java.util.Collections
import java.util.Locale
import kotlinx.coroutines.runBlocking
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith

/**
 * Frame times while scrolling the 640-item vault and the Safety list of about 360 flagged
 * items (spec §5: no frame over 16 ms on a phone), measured with JankStats and logged as
 * QaflJank. CI runs a software-rendered emulator, so the test reports the numbers and only
 * fails when nothing was drawn; on a real phone read the log against the 16 ms budget.
 */
@RunWith(AndroidJUnit4::class)
class ScrollJankInstrumentedTest {
    @get:Rule
    val compose = createAndroidComposeRule<MainActivity>()

    private val app get() = ApplicationProvider.getApplicationContext<QaflApplication>()

    private fun openLargeVault() {
        val file = File(app.filesDir, "large-640.kdbx")
        InstrumentationRegistry.getInstrumentation().context.assets.open("large/large-640.kdbx").use { input ->
            file.outputStream().use { input.copyTo(it) }
        }
        val ref = VaultRef(Uri.fromFile(file).toString(), file.name, "Large test vault", "This phone")
        app.graph.session.adopt(ref)
        val result = runBlocking { app.graph.session.unlockWithPassword(ref, "large".toByteArray(), null) }
        assertEquals(UnlockResult.Success, result)
        compose.waitUntil(30_000) { app.graph.session.open.value?.safety != null }
    }

    /** Scrolls [tag] [swipes] times while JankStats watches the window; returns the frames. */
    private fun framesWhileScrolling(tag: String, swipes: Int = 12): List<FrameData> {
        val frames = Collections.synchronizedList(mutableListOf<FrameData>())
        var stats: JankStats? = null
        compose.activityRule.scenario.onActivity { activity ->
            stats = JankStats.createAndTrack(activity.window) { frame -> frames += frame.copy() }
        }
        repeat(swipes) {
            compose.onNodeWithTag(tag).performTouchInput { swipeUp(durationMillis = 250) }
        }
        step("swiped $tag")
        compose.waitForIdle()
        compose.activityRule.scenario.onActivity { stats?.isTrackingEnabled = false }
        return frames.toList()
    }

    private fun report(name: String, frames: List<FrameData>) {
        val ms = frames.map { it.frameDurationUiNanos / 1_000_000.0 }.sorted()
        fun pct(p: Int) = if (ms.isEmpty()) 0.0 else ms[(ms.size * p / 100).coerceAtMost(ms.lastIndex)]
        val over16 = ms.count { it > 16.0 }
        // Times and counts only, never anything from the vault.
        Log.i(
            "QaflJank",
            "%s: %d frames, p50 %.1f ms, p90 %.1f ms, p99 %.1f ms, over 16 ms: %d (%.1f%%), janky: %d".format(
                Locale.ROOT,
                name,
                ms.size,
                pct(50),
                pct(90),
                pct(99),
                over16,
                if (ms.isEmpty()) 0.0 else over16 * 100.0 / ms.size,
                frames.count { it.isJank },
            ),
        )
    }

    /** Progress marks, so a hang in CI shows where it stopped. */
    private fun step(name: String) = Log.i("QaflJank", "step: $name")

    @Test
    fun scrollingTheLargeVaultAndSafetyListIsMeasured() {
        openLargeVault()
        step("vault open")
        compose.runOnUiThread { app.controller.tab = Tab.Vault }
        compose.waitForIdle()
        val vault = framesWhileScrolling(VAULT_LIST_TAG)
        report("vault list, 640 items", vault)
        assertTrue("frames were drawn while scrolling the vault", vault.isNotEmpty())

        compose.runOnUiThread { app.controller.tab = Tab.Safety }
        compose.waitForIdle()
        step("safety tab shown")
        compose.onNodeWithTag(safetyCheckTag(SafetyCheck.Reused)).performScrollTo().performClick()
        compose.waitForIdle()
        step("reused list shown")
        val safety = framesWhileScrolling(SAFETY_LIST_TAG)
        report("safety list, reused", safety)
        assertTrue("frames were drawn while scrolling the Safety list", safety.isNotEmpty())
    }

    @After
    fun lock() {
        app.graph.session.lock()
        compose.runOnUiThread { while (app.controller.back()) Unit }
    }
}
