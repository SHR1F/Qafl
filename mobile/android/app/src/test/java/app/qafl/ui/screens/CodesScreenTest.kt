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

package app.qafl.ui.screens

import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.semantics.SemanticsProperties
import androidx.compose.ui.semantics.getOrNull
import androidx.compose.ui.test.junit4.createComposeRule
import androidx.compose.ui.test.onAllNodesWithText
import androidx.compose.ui.test.onNodeWithContentDescription
import androidx.compose.ui.test.onNodeWithTag
import androidx.compose.ui.test.onNodeWithText
import androidx.compose.ui.test.performClick
import androidx.compose.ui.unit.dp
import app.qafl.ui.theme.QaflTheme
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [35])
class CodesScreenTest {
    @get:Rule
    val compose = createComposeRule()

    private fun row(n: Int, period: Int = 30, remaining: Int = 12) =
        CodeRowUi("$n", "Site $n", "S", 0, CodeUi("10$n 20$n", "30$n 40$n", remaining, period, false))

    private fun show(state: () -> CodesTabState, onCopy: (CodeRowUi) -> Unit = {}, onScan: () -> Unit = {}) =
        compose.setContent { QaflTheme { CodesTab(state(), {}, onCopy, onScan, 0.dp) } }

    /** One line of time stands for the period most codes have; another period counts for itself. */
    @Test
    fun aCodeWithAnotherPeriodHasItsOwnCount() {
        assertEquals(30, sharedPeriod(emptyList()))
        assertEquals(30, sharedPeriod(listOf(row(1), row(2), row(3, period = 60))))
        assertEquals(60, sharedPeriod(listOf(row(1, period = 60))))
        show({ CodesTabState(listOf(row(1), row(2), row(3, period = 60, remaining = 47))) })
        compose.onNodeWithText("New in 12 s").assertExists()
        compose.onAllNodesWithText("New in 47 s", useUnmergedTree = true).fetchSemanticsNodes().let { assertEquals(1, it.size) }
    }

    @Test
    fun aRowCopiesItsCodeAndSaysSo() {
        var state by mutableStateOf(CodesTabState(listOf(row(1), row(2))))
        show({ state }, onCopy = { state = state.copy(copied = it.id) })
        compose.onNodeWithTag(codeCardTag("2")).performClick()
        compose.waitForIdle()
        assertEquals("2", state.copied)
        assertEquals("Copied", compose.onNodeWithTag(codeCardTag("2")).fetchSemanticsNode().config.getOrNull(SemanticsProperties.StateDescription))
        assertEquals(null, compose.onNodeWithTag(codeCardTag("1")).fetchSemanticsNode().config.getOrNull(SemanticsProperties.StateDescription))
    }

    /** The first codes take a moment to work out: until then the page doesn't say that there are none. */
    @Test
    fun anEmptyListIsOnlyCalledEmptyWhenItIs() {
        var state by mutableStateOf(CodesTabState(emptyList(), canScan = true, loading = true))
        var scans = 0
        show({ state }, onScan = { scans++ })
        compose.onNodeWithText("No codes yet").assertDoesNotExist()
        state = state.copy(loading = false)
        compose.waitForIdle()
        compose.onNodeWithText("No codes yet").assertExists()
        compose.onNodeWithText("Scan a QR code").performClick()
        assertEquals(1, scans)
    }

    @Test
    fun searchComesWithALongList() {
        var state by mutableStateOf(CodesTabState(List(7) { row(it) }))
        show({ state })
        compose.onNodeWithContentDescription("Search codes").assertDoesNotExist()
        state = CodesTabState(List(8) { row(it) })
        compose.waitForIdle()
        compose.onNodeWithContentDescription("Search codes").assertExists()
        // Typing makes the list short, and the field stays.
        state = CodesTabState(listOf(row(1)), query = "Site 1")
        compose.waitForIdle()
        val field = compose.onNodeWithContentDescription("Search codes")
        field.assertExists()
        // Nor does it move when nothing matches and there is no time to count.
        val top = field.fetchSemanticsNode().boundsInRoot.top
        state = CodesTabState(emptyList(), query = "Site 100")
        compose.waitForIdle()
        assertEquals(top, field.fetchSemanticsNode().boundsInRoot.top, 0.5f)
    }

    /** Refused for good, Android shows nothing when it is asked again: the button leads to its settings. */
    @Test
    fun theScanPageAlwaysHasAWayOn() {
        var access by mutableStateOf(CameraAccess.Ask)
        val pressed = mutableListOf<String>()
        compose.setContent {
            QaflTheme { ScanFrame(access, null, ScanActions({}, { pressed += "camera" }, { pressed += "picture" }, { pressed += "key" })) }
        }
        compose.onNodeWithText("Allow the camera").performClick()
        access = CameraAccess.Blocked
        compose.waitForIdle()
        compose.onNodeWithText("Open settings").performClick()
        compose.onNodeWithText("Use a picture").performClick()
        compose.onNodeWithText("Type the key").performClick()
        assertTrue(pressed == listOf("camera", "camera", "picture", "key"))
    }
}
