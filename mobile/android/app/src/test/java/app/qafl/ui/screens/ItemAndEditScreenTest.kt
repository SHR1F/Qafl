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

import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.semantics.SemanticsActions
import androidx.compose.ui.semantics.SemanticsProperties
import androidx.compose.ui.semantics.getOrNull
import androidx.compose.ui.test.assertIsEnabled
import androidx.compose.ui.test.assertIsNotEnabled
import androidx.compose.ui.test.hasContentDescription
import androidx.compose.ui.test.hasSetTextAction
import androidx.compose.ui.test.junit4.StateRestorationTester
import androidx.compose.ui.test.junit4.createComposeRule
import androidx.compose.ui.test.longClick
import androidx.compose.ui.test.onNodeWithContentDescription
import androidx.compose.ui.test.onNodeWithTag
import androidx.compose.ui.test.onNodeWithText
import androidx.compose.ui.test.performClick
import androidx.compose.ui.test.performScrollTo
import androidx.compose.ui.test.performTextInput
import androidx.compose.ui.test.performTouchInput
import app.qafl.core.PasswordQuality
import app.qafl.screenshots.SampleData
import app.qafl.ui.theme.LocalReducedMotion
import app.qafl.ui.theme.QaflTheme
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [35])
class ItemAndEditScreenTest {
    @get:Rule
    val compose = createComposeRule()

    private fun item(state: () -> ItemScreenState, copy: (String) -> Unit = {}, large: (String) -> Unit = {}) = compose.setContent {
        QaflTheme {
            CompositionLocalProvider(LocalReducedMotion provides true) {
                ItemScreen(state(), ItemActions({}, copy, { copy(COPIED_CODE) }, {}, large, {}, {}, {}, {}))
            }
        }
    }

    private fun login() = ItemScreenState(
        SampleData.githubDetail(),
        lastUsed = "",
        dates = "",
        code = CodeUi("482 913", "107 556", 18, 30, false),
        health = HealthUi(PasswordQuality.EXCELLENT, reusedWith = 0),
    )

    /** A row is the button that copies it, and TalkBack hears that it worked from the row itself. */
    @Test
    fun aRowCopiesItsFieldAndSaysSo() {
        var state by mutableStateOf(login())
        val copied = mutableListOf<String>()
        item({ state }, copy = {
            copied += it
            state = state.copy(copied = it)
        })
        compose.onNodeWithText("sara.k@mail.com").performClick()
        compose.waitForIdle()
        assertEquals(listOf("UserName"), copied)
        val row = compose.onNodeWithText("sara.k@mail.com").fetchSemanticsNode().config
        assertEquals("Copied", row.getOrNull(SemanticsProperties.StateDescription))
        compose.onNodeWithText("482 913").performScrollTo().performClick()
        compose.waitForIdle()
        assertEquals(COPIED_CODE, copied.last())
        assertNull(compose.onNodeWithText("sara.k@mail.com").fetchSemanticsNode().config.getOrNull(SemanticsProperties.StateDescription))
    }

    /** The dots say what they hide, and a long press (or TalkBack's action) opens large type. */
    @Test
    fun aHiddenSecretIsNamedAndOpensLargeType() {
        var large: String? = null
        item({ login() }, large = { large = it })
        val hidden = compose.onNode(hasContentDescription("Password, hidden", substring = true))
        assertEquals("Large type", hidden.fetchSemanticsNode().config.getOrNull(SemanticsActions.OnLongClick)?.label)
        hidden.performTouchInput { longClick() }
        assertEquals("Password", large)
    }

    private val state = EditState(
        itemId = "1",
        typeId = "login",
        title = "GitHub",
        fields = listOf(EditFieldUi("UserName", "sara", false, ltr = true), EditFieldUi("Password", "secret", true)),
        url = "",
        notes = "",
        otp = "",
        favorite = false,
        folderPath = "",
    )

    /** Turning the phone keeps the words (the controller holds them), the open key field and the place on the page. */
    @Test
    fun turningThePhoneKeepsTheEditor() {
        var edit by mutableStateOf(state)
        val restoration = StateRestorationTester(compose)
        restoration.setContent {
            QaflTheme {
                EditItemScreen(
                    edit,
                    EditActions({}, {}, { edit = edit.copy(title = it, dirty = true) }, { _, _ -> }, {}, {}, {}, {}, { edit = edit.copy(otp = it) }, null, {}, {}, { edit = edit.copy(otpOpen = true) }),
                )
            }
        }
        compose.onNodeWithTag(EDIT_SAVE_TAG).assertIsNotEnabled()
        compose.onNode(hasSetTextAction() and hasContentDescription("Title")).performTextInput("My ")
        compose.onNodeWithTag(EDIT_SAVE_TAG).assertIsEnabled()
        compose.onNodeWithTag(EDIT_OTP_TAG).performScrollTo().performClick()
        compose.onNode(hasSetTextAction() and hasContentDescription("One-time code")).performTextInput("JBSW")

        restoration.emulateSavedInstanceStateRestore()

        assertTrue(edit.title.contains("My "))
        assertEquals("JBSW", edit.otp)
        assertNotNull(compose.onNode(hasSetTextAction() and hasContentDescription("One-time code")).fetchSemanticsNode())
        compose.onNodeWithTag(EDIT_SAVE_TAG).assertIsEnabled()
    }

    /** An item without codes shows one quiet line; one whose key was refused shows the key and why. */
    @Test
    fun theKeyFieldOpensWhenItIsWrong() {
        var edit by mutableStateOf(state.copy(otp = "nonsense"))
        compose.setContent { QaflTheme { EditItemScreen(edit, EditActions({}, {}, {}, { _, _ -> }, {}, {}, {}, {}, {}, null, {}, {}, {})) } }
        compose.onNodeWithTag(EDIT_OTP_TAG).assertExists()
        edit = edit.copy(error = "That code link isn't valid.")
        compose.waitForIdle()
        compose.onNodeWithTag(EDIT_OTP_TAG).assertDoesNotExist()
        compose.onNodeWithContentDescription("One-time code").assertExists()
    }

    @Test
    fun theGeneratorNamesItsStrengthOnTheVaultsOwnSteps() {
        assertEquals(PasswordQuality.EXCELLENT, qualityOf(123))
        assertEquals(PasswordQuality.GOOD, qualityOf(90))
        assertEquals(PasswordQuality.WEAK, qualityOf(64))
        assertEquals(PasswordQuality.POOR, qualityOf(20))
    }
}
