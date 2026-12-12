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

import androidx.compose.ui.test.assertIsDisplayed
import androidx.compose.ui.test.hasScrollAction
import androidx.compose.ui.test.hasTestTag
import androidx.compose.ui.test.junit4.createComposeRule
import androidx.compose.ui.test.onNodeWithTag
import androidx.compose.ui.test.performClick
import androidx.compose.ui.test.performScrollToNode
import app.qafl.core.ItemSummary
import app.qafl.core.QaflVault
import app.qafl.core.SafetyView
import app.qafl.screenshots.ScreenshotVariant
import app.qafl.ui.screens.SafetyCheck
import app.qafl.ui.screens.SafetyListScreen
import app.qafl.ui.screens.safetyRowTag
import app.qafl.ui.theme.QaflTheme
import java.io.File
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Before
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.ParameterizedRobolectricTestRunner
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode

/**
 * Each Safety check opened with the realistic 640-item vault (about 360 items
 * flagged, odd titles, missing fields): the list draws, scrolls to its last row and
 * opens it, in English, Arabic and at font scale 2.0. The owner's phone crashed here
 * with a vault of this size; the small sample vault never did.
 */
@RunWith(ParameterizedRobolectricTestRunner::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
@Config(sdk = [35])
class SafetyLargeVaultTest(private val variant: ScreenshotVariant, private val check: SafetyCheck) {
    @get:Rule
    val compose = createComposeRule()

    @Before
    fun look() = variant.apply()

    /** Opens the made-up vault and returns its list and Safety report, then locks it. */
    private fun openLargeVault(): Pair<List<ItemSummary>, SafetyView> {
        val path = System.getProperty("qafl.largeVault") ?: error("qafl.largeVault is not set")
        val vault = QaflVault.unlock(File(path).readBytes(), "large".toByteArray(), null, 256uL)
        try {
            return vault.items() to vault.safety(System.currentTimeMillis() / 1000)
        } finally {
            vault.lock()
        }
    }

    @Test
    fun opensScrollsToTheEndAndOpensTheLastItem() {
        val (items, safety) = openLargeVault()
        val groups = safetyGroups(items, safety, check)
        assertTrue("the large vault flags items for $check", groups.isNotEmpty())
        var opened: String? = null
        compose.setContent {
            QaflTheme {
                SafetyListScreen("Check", "What this check means.", groups, onBack = {}, onOpen = { opened = it.id })
            }
        }
        val lastTag = safetyRowTag(groups.lastIndex, groups.last().lastIndex)
        compose.onNode(hasScrollAction()).performScrollToNode(hasTestTag(lastTag))
        compose.onNodeWithTag(lastTag).assertIsDisplayed().performClick()
        assertEquals(groups.last().last().id, opened)
    }

    companion object {
        @JvmStatic
        @ParameterizedRobolectricTestRunner.Parameters(name = "{0} {1}")
        fun params(): List<Array<Any>> =
            listOf(ScreenshotVariant.LIGHT, ScreenshotVariant.DARK_AR, ScreenshotVariant.LIGHT_AR_LARGE)
                .flatMap { v -> SafetyCheck.entries.map { arrayOf<Any>(v, it) } }
    }
}
