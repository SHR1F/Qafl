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

package app.qafl.ui

import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.size
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.runtime.snapshots.Snapshot
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.test.hasSetTextAction
import androidx.compose.ui.test.junit4.createComposeRule
import androidx.compose.ui.test.onNodeWithTag
import androidx.compose.ui.test.onNodeWithText
import androidx.compose.ui.test.performClick
import androidx.compose.ui.test.performImeAction
import androidx.compose.ui.test.performScrollTo
import androidx.compose.ui.test.performTextInput
import androidx.compose.ui.unit.dp
import app.qafl.core.PasswordQuality
import app.qafl.ui.components.DoorState
import app.qafl.ui.components.LocalDoor
import app.qafl.ui.components.LockMotion
import app.qafl.ui.components.LockPose
import app.qafl.ui.components.doorLogo
import app.qafl.ui.components.outsideDoor
import app.qafl.ui.screens.CreateVaultScreen
import app.qafl.ui.screens.CreateVaultState
import app.qafl.ui.screens.UNLOCK_FIELD_TAG
import app.qafl.ui.screens.UnlockScreen
import app.qafl.ui.screens.UnlockUiState
import app.qafl.ui.theme.LocalReducedMotion
import app.qafl.ui.theme.QaflTheme
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

/** The lock's motion (DESIGN.md §14): what moves, and above all what must not. */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [35])
class DoorTest {
    @get:Rule
    val compose = createComposeRule()

    private val shut = LockPose()
    private val door = DoorState()

    private fun assertPose(expected: LockPose, actual: LockPose) {
        assertEquals("right pin", expected.right, actual.right, 0.01f)
        assertEquals("left pin", expected.left, actual.left, 0.01f)
        assertEquals("bolt", expected.bolt, actual.bolt, 0.001f)
        assertEquals("fold", expected.fold, actual.fold, 0.001f)
    }

    @Test
    fun everyMomentStartsAndEndsWhereItShould() {
        assertPose(shut, LockMotion.waiting(0f))
        assertPose(shut, LockMotion.waiting(LockMotion.WAITING.toFloat()))
        assertPose(shut, LockMotion.refused(0f))
        assertPose(shut, LockMotion.refused(LockMotion.REFUSED.toFloat()))
        assertPose(shut, LockMotion.opening(0f))
        assertPose(LockPose(bolt = 1f, fold = 1f), LockMotion.opening(LockMotion.OPENING.toFloat()))
        assertPose(LockPose(right = LockMotion.RAISED, left = LockMotion.RAISED, bolt = 1f), LockMotion.closing(0f))
        assertPose(shut, LockMotion.closing(LockMotion.CLOSING.toFloat()))
        assertEquals(shut, LockMotion.writing(LockMotion.WRITING.toFloat()))
    }

    @Test
    fun theBoltStaysShutUntilTheVaultIsOpen() {
        for (ms in 0..LockMotion.WAITING step 10) {
            assertEquals(0f, LockMotion.waiting(ms.toFloat()).bolt)
            assertEquals(0f, LockMotion.refused(ms.toFloat()).bolt)
        }
        // The door starts to fold only when the bolt is nearly out.
        for (ms in 0..200) assertEquals(0f, LockMotion.opening(ms.toFloat()).fold)
    }

    /** With the clock stopped, a change reaches the screens only when it is sent on. */
    private fun change(block: () -> Unit) = compose.runOnUiThread {
        block()
        Snapshot.sendApplyNotifications()
    }

    private fun unlockState(working: Boolean = false, errors: Int = 0) =
        UnlockUiState("Personal", null, biometricReady = false, usesKeyFile = false, working = working, error = "Wrong password.".takeIf { errors > 0 }, errorCount = errors)

    @Test
    fun typingThePasswordMovesNothing() {
        compose.setContent {
            CompositionLocalProvider(LocalDoor provides door) { QaflTheme { UnlockScreen(unlockState(), {}, {}, {}, {}) } }
        }
        for (part in listOf("a", "bcd", "efghijkl")) {
            compose.onNodeWithTag(UNLOCK_FIELD_TAG).performTextInput(part)
            compose.mainClock.advanceTimeBy(60)
            assertEquals(shut, door.pose)
        }
    }

    @Test
    fun aWrongPasswordLiftsThePinsAndLeavesTheBolt() {
        var state by mutableStateOf(unlockState())
        compose.setContent {
            CompositionLocalProvider(LocalDoor provides door) {
                QaflTheme { CompositionLocalProvider(LocalReducedMotion provides false) { UnlockScreen(state, {}, {}, {}, {}) } }
            }
        }
        compose.onNodeWithTag(UNLOCK_FIELD_TAG).performTextInput("hunter2")
        compose.onNodeWithTag(UNLOCK_FIELD_TAG).performImeAction()
        compose.mainClock.autoAdvance = false
        change { state = unlockState(errors = 1) }
        compose.mainClock.advanceTimeUntil(timeoutMillis = 400) { door.pose.right > 5f && door.pose.left > 5f }
        assertEquals(0f, door.pose.bolt)
        compose.mainClock.advanceTimeBy(500)
        assertPose(shut, door.pose)
    }

    @Test
    fun theFirstTouchEndsTheOpeningAndStillDoesItsJob() {
        var open by mutableStateOf(false)
        var taps = 0
        compose.setContent {
            CompositionLocalProvider(LocalDoor provides door) {
                QaflTheme {
                    CompositionLocalProvider(LocalReducedMotion provides false) {
                        UnlockScreen(unlockState(), {}, {}, {}, {}, leaving = open)
                        if (open) {
                            Box(Modifier.fillMaxSize().outsideDoor(door)) {
                                Box(Modifier.size(48.dp).doorLogo().testTag("logo").clickable { taps++ })
                            }
                        }
                    }
                }
            }
        }
        compose.waitForIdle()
        compose.mainClock.autoAdvance = false
        change {
            assertTrue(door.beginOpening(still = false))
            open = true
        }
        compose.mainClock.advanceTimeByFrame()
        compose.mainClock.advanceTimeByFrame()
        assertTrue(door.opening)
        compose.onNodeWithTag("logo").performClick()
        compose.mainClock.advanceTimeByFrame()
        assertEquals(1, taps)
        assertFalse(door.opening)
    }

    @Test
    fun reducedMotionOpensAtOnce() {
        compose.setContent {
            CompositionLocalProvider(LocalDoor provides door) { QaflTheme { UnlockScreen(unlockState(), {}, {}, {}, {}) } }
        }
        compose.runOnIdle {
            assertTrue("there was a door", door.beginOpening(still = true))
            assertFalse("and nothing of it moves", door.opening)
        }
    }

    @Test
    fun aNewVaultDropsOnePinForAStrongPasswordAndOneForTypingItAgain() {
        var state by mutableStateOf(CreateVaultState())
        compose.setContent {
            CompositionLocalProvider(LocalDoor provides door) { QaflTheme { CreateVaultScreen(state, {}, { _, _ -> }, {}) } }
        }
        val fields = compose.onAllNodes(hasSetTextAction())
        fields[1].performTextInput("hunter2")
        state = CreateVaultState(quality = PasswordQuality.WEAK)
        compose.waitForIdle()
        assertPose(LockPose(right = LockMotion.RAISED, left = LockMotion.RAISED), door.pose)
        fields[1].performTextInput("-battery-staple")
        state = CreateVaultState(quality = PasswordQuality.GOOD)
        compose.waitForIdle()
        assertPose(LockPose(left = LockMotion.RAISED), door.pose)
        fields[2].performTextInput("hunter2-battery")
        compose.waitForIdle()
        assertPose(LockPose(left = LockMotion.RAISED), door.pose)
        fields[2].performTextInput("-staple")
        compose.waitForIdle()
        assertPose(shut, door.pose)
    }

    /** Half of the right password is not a wrong one, but the button always answers. */
    @Test
    fun aHalfTypedPasswordIsNotCalledDifferent() {
        var made = 0
        compose.setContent {
            CompositionLocalProvider(LocalDoor provides door) { QaflTheme { CreateVaultScreen(CreateVaultState(PasswordQuality.GOOD), {}, { _, _ -> made++ }, {}) } }
        }
        val differ = "The two passwords are different."
        val fields = compose.onAllNodes(hasSetTextAction())
        fields[0].performTextInput("Personal")
        fields[1].performTextInput("hunter2")
        fields[2].performTextInput("hunt")
        compose.onNodeWithText(differ).assertDoesNotExist()
        compose.onNodeWithText("Choose where to save it").performScrollTo().performClick()
        compose.onNodeWithText(differ).assertExists()
        fields[2].performTextInput("er")
        compose.onNodeWithText(differ).assertDoesNotExist()
        fields[2].performTextInput("x")
        compose.onNodeWithText(differ).assertExists()
        assertEquals(0, made)
    }
}
