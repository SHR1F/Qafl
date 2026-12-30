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

import androidx.compose.foundation.lazy.LazyListState
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.semantics.SemanticsProperties
import androidx.compose.ui.semantics.getOrNull
import androidx.compose.ui.test.assertIsDisplayed
import androidx.compose.ui.test.junit4.createComposeRule
import androidx.compose.ui.test.onNodeWithTag
import androidx.compose.ui.test.onNodeWithText
import androidx.compose.ui.test.performClick
import androidx.compose.ui.test.performTextInput
import androidx.compose.ui.unit.dp
import app.qafl.core.ItemSummary
import app.qafl.ui.components.LocalToasts
import app.qafl.ui.components.LogoIsland
import app.qafl.ui.components.ToastAction
import app.qafl.ui.components.ToastState
import app.qafl.ui.theme.LocalReducedMotion
import app.qafl.ui.theme.QaflTheme
import app.qafl.ui.vault.ListSection
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

/** The vault's list, its search and the logo that speaks (DESIGN.md §23, MOBILE.md §5.2). */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [35])
class VaultScreenTest {
    @get:Rule
    val compose = createComposeRule()

    private fun item(n: Int) = ItemSummary(
        id = "id-$n", title = "Item $n", subtitle = "", subtitleIsLtr = true, host = null, typeId = "login", tileLetter = "I", tileHue = 0u,
        favorite = false, hasCode = false, hasPasskey = false, copyKey = "Password", folder = "", tags = emptyList(), modifiedUnix = 0, usedUnix = 0,
    )

    private val items = List(40, ::item)
    private fun vault(safety: SafetyNote? = null) = VaultTabState(
        vaultName = "Personal", itemCount = items.size, recent = emptyList(), favorites = emptyList(), all = items,
        safety = safety, sections = listOf(ListSection("all", null, items)),
    )

    private val nothing = VaultTabActions({}, {}, {}, {}, {}, {}, {}, {})

    @Test
    fun aSafetyNoteThatComesLateIsNotHiddenAboveTheList() {
        var state by mutableStateOf(vault())
        val list = LazyListState()
        compose.setContent { QaflTheme { VaultTab(state, nothing, 0.dp, list) } }
        compose.runOnIdle { state = vault(SafetyNote(SafetyCheck.Reused, 2)) }
        compose.onNodeWithTag(VAULT_SAFETY_TAG).assertIsDisplayed()
        assertEquals(0, compose.runOnIdle { list.firstVisibleItemIndex })
    }

    /** Rows with the same key would stop the app, so a vault that repeats an id could never be opened. */
    @Test
    fun aVaultThatRepeatsAnIdStillOpens() {
        val twice = listOf(item(1), item(1).copy(title = "Its twin"), item(2))
        val state = VaultTabState(
            vaultName = "Personal", itemCount = 3, recent = emptyList(), favorites = emptyList(), all = twice,
            sections = listOf(ListSection("all", null, twice)),
        )
        compose.setContent { QaflTheme { VaultTab(state, nothing, 0.dp) } }
        compose.onNodeWithText("Item 1").assertIsDisplayed()
        compose.onNodeWithText("Its twin").assertIsDisplayed()
        assertEquals(listOf("a", "a#1", "b", "a#2"), rowKeys(listOf("a", "a", "b", "a")))
    }

    @Test
    fun aShortMessageComesOutOfTheLogoAndAnErrorDoesNot() {
        val toasts = ToastState(CoroutineScope(Job()))
        var undone = 0
        compose.setContent {
            QaflTheme {
                CompositionLocalProvider(LocalToasts provides toasts, LocalReducedMotion provides true) { LogoIsland("Lock", {}) { } }
            }
        }
        compose.runOnIdle { toasts.show("Deleted", action = ToastAction("Undo") { undone++ }) }
        compose.onNodeWithText("Deleted").assertIsDisplayed()
        assertNull("not at the bottom as well", compose.runOnIdle { toasts.atBottom })
        compose.onNodeWithText("Undo").performClick()
        assertEquals(1, compose.runOnIdle { undone })
        compose.onNodeWithText("Deleted").assertDoesNotExist()

        compose.runOnIdle { toasts.show("The change couldn't be saved", isError = true) }
        assertEquals("The change couldn't be saved", compose.runOnIdle { toasts.atBottom?.text })
        compose.onNodeWithText("The change couldn't be saved").assertDoesNotExist()
    }

    @Test
    fun aMessageIsReadOutByTalkBack() {
        val toasts = ToastState(CoroutineScope(Job()))
        compose.setContent {
            QaflTheme {
                CompositionLocalProvider(LocalToasts provides toasts, LocalReducedMotion provides true) { LogoIsland("Lock", {}) { } }
            }
        }
        compose.runOnIdle { toasts.show("Code copied", "clears in 30 s") }
        val node = compose.onNodeWithText("Code copied").fetchSemanticsNode()
        assertTrue(generateSequence(node) { it.parent }.any { it.config.getOrNull(SemanticsProperties.LiveRegion) != null })
    }

    @Test
    fun withNoLogoOnTheScreenTheMessageIsAtTheBottom() {
        val toasts = ToastState(CoroutineScope(Job()))
        toasts.show("Code copied")
        assertEquals("Code copied", toasts.atBottom?.text)
    }

    @Test
    fun whatWasTypedBecomesTheTitleOfANewLogin() {
        var query by mutableStateOf("")
        var added: String? = null
        compose.setContent {
            QaflTheme {
                SearchScreen(
                    SearchState(query, if (query.isEmpty()) null else emptyList(), recent = listOf(item(1))),
                    SearchActions(onQuery = { query = it }, onBack = {}, onOpen = {}, onLongPress = {}, onCopy = {}, onAdd = { added = it }),
                )
            }
        }
        compose.onNodeWithText("Item 1").assertIsDisplayed()
        compose.onNodeWithTag(SEARCH_FIELD_TAG).performTextInput(" falafel ")
        compose.onNodeWithText("Item 1").assertDoesNotExist()
        compose.onNodeWithText("Add it").performClick()
        assertEquals("falafel", added)
    }
}
