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

import android.content.pm.ActivityInfo
import android.content.res.Configuration
import android.net.Uri
import android.util.Log
import androidx.compose.ui.test.hasText
import androidx.compose.ui.test.isRoot
import androidx.compose.ui.test.junit4.createAndroidComposeRule
import androidx.compose.ui.test.onNodeWithTag
import androidx.compose.ui.test.performClick
import androidx.compose.ui.test.performScrollToIndex
import androidx.compose.ui.test.performScrollToKey
import androidx.compose.ui.test.performScrollToNode
import androidx.test.core.app.ApplicationProvider
import androidx.test.ext.junit.runners.AndroidJUnit4
import androidx.test.platform.app.InstrumentationRegistry
import app.qafl.data.UnlockResult
import app.qafl.data.VaultRef
import app.qafl.ui.Route
import app.qafl.ui.components.Tab
import app.qafl.ui.safetyGroups
import app.qafl.ui.screens.SAFETY_LIST_TAG
import app.qafl.ui.screens.SafetyCheck
import app.qafl.ui.screens.safetyCheckTag
import app.qafl.ui.screens.safetyRowKey
import app.qafl.ui.screens.safetyRowTag
import java.io.File
import kotlinx.coroutines.runBlocking
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith

/**
 * The owner's crash, end to end in the real app: open the realistic 640-item vault
 * (about 360 items flagged), tap each Safety check, scroll to the last row, open an
 * item, go back, and do it again after rotating. Only counts and times are logged.
 */
@RunWith(AndroidJUnit4::class)
class SafetyLargeVaultInstrumentedTest {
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

    private fun checkTitle(check: SafetyCheck) = app.getString(
        when (check) {
            SafetyCheck.Reused -> R.string.check_reused
            SafetyCheck.Weak -> R.string.check_weak
            SafetyCheck.Old -> R.string.check_old
            SafetyCheck.NoCode -> R.string.check_no_code
            SafetyCheck.Expiring -> R.string.check_expiring
        },
    )

    private fun walkEveryCheck(round: String) {
        val open = app.graph.session.open.value!!
        for (check in SafetyCheck.entries) {
            val groups = safetyGroups(open.items, open.safety, check)
            assertTrue("the large vault flags items for $check", groups.isNotEmpty())
            compose.runOnUiThread { app.controller.tab = Tab.Safety }
            compose.waitForIdle()
            val start = System.nanoTime()
            compose.onNodeWithTag(safetyCheckTag(check)).performClick()
            compose.waitForIdle()
            assertEquals("$round: a tap on a pin opens its items", check, app.controller.safetyCheck)
            compose.onNodeWithTag(SAFETY_LIST_TAG).performScrollToNode(hasText(checkTitle(check)))
            val openMs = (System.nanoTime() - start) / 1_000_000
            Log.i("QaflSafety", "$round $check: ${groups.sumOf { it.size }} rows in ${groups.size} groups, opened in $openMs ms")
            val lastTag = safetyRowTag(groups.lastIndex, groups.last().lastIndex)
            compose.onNodeWithTag(SAFETY_LIST_TAG).performScrollToKey(safetyRowKey(groups.lastIndex, groups.last().lastIndex, groups.last().last().id))
            compose.onNodeWithTag(lastTag).performClick()
            compose.waitForIdle()
            assertTrue("$round $check: the last row opens its item", app.controller.routes.lastOrNull() is Route.Item)
            compose.runOnUiThread { app.controller.back() }
            compose.waitForIdle()
            assertTrue(app.controller.routes.isEmpty())
            compose.onNodeWithTag(SAFETY_LIST_TAG).performScrollToIndex(0)
        }
    }

    @Test
    fun everySafetyCheckOpensWithALargeVault() {
        openLargeVault()
        walkEveryCheck("portrait")
        compose.activityRule.scenario.onActivity { it.requestedOrientation = ActivityInfo.SCREEN_ORIENTATION_LANDSCAPE }
        // The rotation recreates the activity; idle can come before the new window is composed.
        compose.waitUntil(10_000) {
            var landscape = false
            compose.activityRule.scenario.onActivity {
                landscape = it.resources.configuration.orientation == Configuration.ORIENTATION_LANDSCAPE
            }
            landscape && runCatching { compose.onAllNodes(isRoot()).fetchSemanticsNodes().isNotEmpty() }.getOrDefault(false)
        }
        compose.waitForIdle()
        walkEveryCheck("landscape")
        compose.activityRule.scenario.onActivity { it.requestedOrientation = ActivityInfo.SCREEN_ORIENTATION_UNSPECIFIED }
    }

    @After
    fun lock() {
        app.graph.session.lock()
        compose.runOnUiThread { while (app.controller.back()) Unit }
    }
}
