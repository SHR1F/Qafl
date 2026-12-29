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

import androidx.compose.ui.semantics.SemanticsActions
import androidx.compose.ui.test.junit4.createComposeRule
import androidx.compose.ui.test.onNodeWithTag
import androidx.compose.ui.test.onNodeWithText
import app.qafl.screenshots.SampleData
import androidx.compose.ui.text.TextLayoutResult
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.unit.sp
import app.qafl.ui.theme.QaflTheme
import app.qafl.ui.theme.trackedFor
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode

/**
 * Big Arabic titles stay whole. The unlock screen showed the vault name شخصي on two
 * lines, split in the middle of the word, and the first-run title wrapped though it fit:
 * the titles' negative letter spacing made Arabic measure narrower than it draws.
 */
@RunWith(RobolectricTestRunner::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
@Config(sdk = [35], qualifiers = "ar-ldrtl-w390dp-h844dp-port-xxhdpi")
class ArabicTitleLayoutTest {
    @get:Rule
    val compose = createComposeRule()

    private fun layoutOf(tag: String): TextLayoutResult {
        val results = mutableListOf<TextLayoutResult>()
        val action = compose.onNodeWithTag(tag, useUnmergedTree = true).fetchSemanticsNode().config[SemanticsActions.GetTextLayoutResult].action
        assertTrue("$tag reports its text layout", action?.invoke(results) == true)
        return results.first()
    }

    private fun unlock(name: String) {
        compose.setContent {
            QaflTheme {
                UnlockScreen(UnlockUiState(vaultName = name, meta = null, biometricReady = true, usesKeyFile = false), {}, {}, {}, {})
            }
        }
        compose.waitForIdle()
    }

    @Test
    fun aShortArabicVaultNameStaysOnOneLine() {
        unlock("شخصي")
        val layout = layoutOf(UNLOCK_VAULT_NAME_TAG)
        assertEquals(1, layout.lineCount)
        assertFalse(layout.isLineEllipsized(0))
    }

    @Test
    fun aLongVaultNameEndsInAnEllipsis() {
        unlock("خزنة العمل المشتركة لفريق التصميم والتطوير والدعم والمبيعات والتسويق والموارد البشرية والمالية 2026")
        val layout = layoutOf(UNLOCK_VAULT_NAME_TAG)
        assertEquals(1, layout.lineCount)
        assertTrue(layout.isLineEllipsized(0))
    }

    @Test
    fun theArabicFirstRunTitleFitsOnOneLine() {
        compose.setContent { QaflTheme { FirstRunScreen({}, {}, {}) } }
        compose.waitForIdle()
        assertEquals(1, layoutOf(FIRST_RUN_TITLE_TAG).lineCount)
    }

    /** "482 913" once read "913 482" inside a right-to-left line; a code must keep its order. */
    @Test
    fun codesReadLeftToRightInsideArabic() {
        val actions = ItemActions({}, {}, {}, {}, {}, {}, {}, {}, {})
        compose.setContent {
            QaflTheme {
                ItemScreen(
                    ItemScreenState(
                        detail = SampleData.githubDetail(true),
                        lastUsed = "",
                        dates = "",
                        code = CodeUi("482 913", "107 556", 18, 30, false),
                    ),
                    actions,
                )
            }
        }
        compose.waitForIdle()
        val results = mutableListOf<TextLayoutResult>()
        compose.onNodeWithText("482 913", useUnmergedTree = true)
            .fetchSemanticsNode().config[SemanticsActions.GetTextLayoutResult].action?.invoke(results)
        val layout = results.first()
        val first = layout.getBoundingBox(0).left
        val second = layout.getBoundingBox(4).left
        assertTrue("the first half ($first) must be left of the second ($second)", first < second)
    }

    @Test
    fun arabicIsNeverTrackedLatinKeepsItsSpacing() {
        val style = TextStyle(letterSpacing = (-0.5).sp)
        assertEquals(0f, style.trackedFor("شخصي").letterSpacing.value)
        assertEquals(0f, style.trackedFor("Vault شخصي").letterSpacing.value)
        assertEquals(-0.5f, style.trackedFor("Personal").letterSpacing.value)
    }
}
