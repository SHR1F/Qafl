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
import androidx.compose.ui.test.assertIsFocused
import androidx.compose.ui.test.junit4.createComposeRule
import androidx.compose.ui.test.onNodeWithTag
import androidx.compose.ui.test.performImeAction
import androidx.compose.ui.test.performTextInput
import app.qafl.ui.theme.QaflTheme
import org.junit.Assert.assertEquals
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

/** Unlock keeps what was typed after a wrong password and shows the error under the field (spec §1.2). */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [35])
class UnlockScreenTest {
    @get:Rule
    val compose = createComposeRule()

    private fun typedLength(): Int {
        val node = compose.onNodeWithTag(UNLOCK_FIELD_TAG).fetchSemanticsNode()
        val config = node.config
        return if (config.contains(SemanticsProperties.EditableText)) config[SemanticsProperties.EditableText].text.length else 0
    }

    @Test
    fun aWrongPasswordKeepsTheTypedTextAndShowsTheError() {
        var state by mutableStateOf(UnlockUiState(vaultName = "Personal", meta = null, biometricReady = false, usesKeyFile = false))
        val submitted = mutableListOf<String>()
        compose.setContent {
            QaflTheme { UnlockScreen(state, { submitted += it.decodeToString() }, {}, {}, {}) }
        }
        compose.onNodeWithTag(UNLOCK_FIELD_TAG).performTextInput("hunter2")
        compose.onNodeWithTag(UNLOCK_FIELD_TAG).performImeAction()
        assertEquals(listOf("hunter2"), submitted)

        state = state.copy(error = "Wrong password. Check Caps Lock and try again.", errorCount = 1)
        compose.waitForIdle()
        assertEquals(7, typedLength())
        val message = compose.onNodeWithTag(UNLOCK_MESSAGE_TAG).fetchSemanticsNode()
            .config[SemanticsProperties.Text].joinToString { it.text }
        assertEquals("Wrong password. Check Caps Lock and try again.", message)
    }

    @Test
    fun theFieldKeepsTheKeyboardWhileTheKeyIsWorkedOut() {
        var state by mutableStateOf(UnlockUiState(vaultName = "Personal", meta = null, biometricReady = false, usesKeyFile = false))
        val submitted = mutableListOf<String>()
        compose.setContent {
            QaflTheme { UnlockScreen(state, { submitted += it.decodeToString() }, {}, {}, {}) }
        }
        val field = compose.onNodeWithTag(UNLOCK_FIELD_TAG)
        field.performTextInput("hunter2")
        state = state.copy(working = true)
        compose.mainClock.advanceTimeBy(100)
        field.assertIsFocused()
        // What is typed meanwhile is dropped, and a second Go does nothing.
        field.performTextInput("x")
        field.performImeAction()
        assertEquals(7, typedLength())
        assertEquals(emptyList<String>(), submitted)
    }
}
