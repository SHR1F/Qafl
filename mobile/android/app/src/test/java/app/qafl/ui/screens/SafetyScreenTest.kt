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

import androidx.compose.foundation.layout.Column
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.semantics.SemanticsProperties
import androidx.compose.ui.semantics.getOrNull
import androidx.compose.ui.test.assertIsNotEnabled
import androidx.compose.ui.test.assertIsSelected
import androidx.compose.ui.test.hasTestTag
import androidx.compose.ui.test.hasText
import androidx.compose.ui.test.junit4.createComposeRule
import androidx.compose.ui.test.longClick
import androidx.compose.ui.test.onNodeWithContentDescription
import androidx.compose.ui.test.onNodeWithTag
import androidx.compose.ui.test.onNodeWithText
import androidx.compose.ui.test.performClick
import androidx.compose.ui.test.performScrollToNode
import androidx.compose.ui.test.performTouchInput
import androidx.compose.ui.unit.dp
import app.qafl.core.ItemSummary
import app.qafl.ui.theme.QaflTheme
import org.junit.Assert.assertEquals
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [35])
class SafetyScreenTest {
    @get:Rule
    val compose = createComposeRule()

    private fun item(n: Int) = ItemSummary(
        "id$n", "Site $n", "user$n@example.com", true, "example.com", "login", "S", 0u,
        false, false, false, "Password", "", emptyList(), 1_000L, 1_000L,
    )

    private val pressed = mutableListOf<String>()

    private fun show(state: () -> SafetyTabState) = compose.setContent {
        QaflTheme {
            SafetyTab(
                state(),
                SafetyActions(
                    onCheck = { pressed += "check ${it.name}" },
                    onOpen = { pressed += "open ${it.title}" },
                    onLongPress = { pressed += "more ${it.title}" },
                    onChange = { pressed += "change ${it.title}" },
                    onAddCode = { pressed += "code ${it.title}" },
                ),
                0.dp,
            )
        }
    }

    private val found = SafetyTabState(
        counts = mapOf(SafetyCheck.Reused to 2, SafetyCheck.NoCode to 1),
        toFix = 2,
        check = SafetyCheck.Reused,
        groups = listOf(listOf(item(1), item(2))),
    )

    @Test
    fun aPinSaysWhatItFoundAndOpensItsItems() {
        show({ found })
        compose.onNodeWithText("2 places to close").assertExists()
        compose.onNodeWithContentDescription("Reused, 2 items").assertIsSelected()
        compose.onNodeWithContentDescription("Weak, nothing found").assertExists()
        compose.onNodeWithTag(safetyCheckTag(SafetyCheck.NoCode)).performClick()
        assertEquals(listOf("check NoCode"), pressed)
    }

    /** The row opens the item, a long press its actions, and the button is the way to close the hole. */
    @Test
    fun aRowOpensItsItemAndItsButtonStartsTheChange() {
        show({ found })
        compose.onNodeWithTag(SAFETY_LIST_TAG).performScrollToNode(hasTestTag(safetyRowTag(0, 0)))
        compose.onNodeWithTag(safetyRowTag(0, 0)).performClick()
        compose.onNodeWithTag(safetyRowTag(0, 0)).performTouchInput { longClick() }
        compose.onNodeWithContentDescription("Change it, Site 1").performClick()
        assertEquals(listOf("open Site 1", "more Site 1", "change Site 1"), pressed)
    }

    @Test
    fun aMissingCodeIsAdded() {
        show({ found.copy(check = SafetyCheck.NoCode, groups = listOf(listOf(item(3)))) })
        compose.onNodeWithTag(SAFETY_LIST_TAG).performScrollToNode(hasTestTag(safetyRowTag(0, 0)))
        compose.onNodeWithContentDescription("Add a code, Site 3").performClick()
        assertEquals(listOf("code Site 3"), pressed)
    }

    /** Old passwords and missing codes are worth a look; they are not places left open. */
    @Test
    fun theHeadlineSaysHowThingsStand() {
        var state by mutableStateOf(SafetyTabState(checking = true))
        show({ state })
        compose.onNodeWithText("Checking…").assertExists()
        compose.onNodeWithTag(safetyCheckTag(SafetyCheck.Weak)).assertIsNotEnabled()
        state = SafetyTabState(counts = mapOf(SafetyCheck.Old to 4), check = SafetyCheck.Old, groups = listOf(List(4) { item(it) }))
        compose.waitForIdle()
        compose.onNodeWithText("Nothing urgent").assertExists()
        state = SafetyTabState()
        compose.waitForIdle()
        compose.onNodeWithText("Closed tight").assertExists()
        compose.onNodeWithTag(SAFETY_LIST_TAG).performScrollToNode(hasText("Everything is locked down"))
        state = SafetyTabState(nothingToCheck = true)
        compose.waitForIdle()
        compose.onNodeWithText("Nothing to check yet").assertExists()
    }

    @Test
    fun aChangeThatWaitsIsAskedAbout() {
        show({ found.copy(changing = listOf(item(7))) })
        compose.onNodeWithTag(SAFETY_LIST_TAG).performScrollToNode(hasText("Did the new password for Site 7 work?"))
        compose.onNodeWithText("Did the new password for Site 7 work?").performClick()
        assertEquals(listOf("change Site 7"), pressed)
    }

    /** Before the person leaves nothing is asked; after it, the two answers and the step they are at. */
    @Test
    fun theStepsOfAChangeFollowThePerson() {
        var state by mutableStateOf(ChangeUi("id1", "Site 1", hasSite = true, newPassword = "n3w-Pass"))
        val actions = ChangeActions(
            { pressed += "leave" }, { pressed += "copy" }, { pressed += "other" }, { pressed += "confirm" }, { pressed += "drop" }, { pressed += "close" },
        )
        compose.setContent { QaflTheme { Column { ChangeContent(state, actions) } } }
        compose.onNodeWithText("It worked, save it").assertDoesNotExist()
        compose.onNodeWithContentDescription("Copy the new password").assertDoesNotExist()
        compose.onNodeWithText("Open site").performClick()
        state = state.copy(left = true)
        compose.waitForIdle()
        compose.onNodeWithContentDescription("Copy the new password").performClick()
        state = state.copy(copied = true)
        compose.waitForIdle()
        compose.onNodeWithText("It worked, save it").performClick()
        compose.onNodeWithText("It didn't, drop it").performClick()
        assertEquals(listOf("leave", "copy", "confirm", "drop"), pressed)
        val first = compose.onNodeWithText("Open the site and sign in").fetchSemanticsNode().config
        assertEquals("Done", first.getOrNull(SemanticsProperties.StateDescription))
    }
}
