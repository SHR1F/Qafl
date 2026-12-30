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

import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.test.assertIsDisplayed
import androidx.compose.ui.test.hasScrollAction
import androidx.compose.ui.test.hasTestTag
import androidx.compose.ui.test.junit4.createComposeRule
import androidx.compose.ui.test.onNodeWithTag
import androidx.compose.ui.test.performClick
import androidx.compose.ui.test.performScrollToNode
import androidx.compose.ui.unit.Density
import androidx.compose.ui.unit.LayoutDirection
import androidx.compose.ui.unit.dp
import androidx.test.platform.app.InstrumentationRegistry
import app.qafl.core.QaflVault
import app.qafl.ui.safetyGroups
import app.qafl.ui.screens.SafetyActions
import app.qafl.ui.screens.SafetyCheck
import app.qafl.ui.screens.SafetyTab
import app.qafl.ui.screens.SafetyTabState
import app.qafl.ui.screens.safetyRowTag
import app.qafl.ui.theme.QaflTheme
import app.qafl.ui.theme.ThemeMode
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.junit.runners.Parameterized

/**
 * Each Safety check's list with the realistic 640-item vault (about 360 items flagged,
 * odd titles, missing fields): it draws, scrolls to its last row and opens it, left to
 * right and right to left, light and dark, at font scale 1.0 and 2.0.
 */
@RunWith(Parameterized::class)
class SafetyListLargeVaultTest(
    private val check: SafetyCheck,
    private val rtl: Boolean,
    private val dark: Boolean,
    private val fontScale: Float,
) {
    @get:Rule
    val compose = createComposeRule()

    @Test
    fun opensScrollsToTheEndAndOpensTheLastItem() {
        val bytes = InstrumentationRegistry.getInstrumentation().context.assets
            .open("large/large-640.kdbx").use { it.readBytes() }
        val vault = QaflVault.unlock(bytes, "large".toByteArray(), null, 256uL)
        val groups = try {
            safetyGroups(vault.items(), vault.safety(System.currentTimeMillis() / 1000), check)
        } finally {
            vault.lock()
        }
        assertTrue("the large vault flags items for $check", groups.isNotEmpty())
        var opened: String? = null
        compose.setContent {
            val density = LocalDensity.current
            CompositionLocalProvider(
                LocalDensity provides Density(density.density, fontScale),
                LocalLayoutDirection provides if (rtl) LayoutDirection.Rtl else LayoutDirection.Ltr,
            ) {
                QaflTheme(mode = if (dark) ThemeMode.Dark else ThemeMode.Light) {
                    SafetyTab(
                        SafetyTabState(counts = mapOf(check to groups.sumOf { it.size }), check = check, groups = groups),
                        SafetyActions({}, { opened = it.id }, {}, {}, {}),
                        0.dp,
                    )
                }
            }
        }
        val lastTag = safetyRowTag(groups.lastIndex, groups.last().lastIndex)
        compose.onNode(hasScrollAction()).performScrollToNode(hasTestTag(lastTag))
        compose.onNodeWithTag(lastTag).assertIsDisplayed().performClick()
        assertEquals(groups.last().last().id, opened)
    }

    companion object {
        @JvmStatic
        @Parameterized.Parameters(name = "{0} rtl={1} dark={2} x{3}")
        fun params(): List<Array<Any>> = SafetyCheck.entries.flatMap { check ->
            listOf(
                arrayOf<Any>(check, false, false, 1f),
                arrayOf<Any>(check, true, true, 1f),
                arrayOf<Any>(check, true, false, 2f),
            )
        }
    }
}
