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

import androidx.compose.ui.test.hasText
import androidx.compose.ui.test.junit4.createComposeRule
import androidx.compose.ui.test.onNodeWithTag
import androidx.compose.ui.test.onNodeWithText
import androidx.compose.ui.test.performClick
import androidx.compose.ui.test.performScrollToNode
import app.qafl.ui.theme.QaflTheme
import org.junit.Assert.assertEquals
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode

/**
 * A bottom sheet's rows stay reachable when they do not fit on the screen: a vault with
 * many folders, a long password history, big text or a phone on its side. The sheet body
 * did not scroll, so the last rows sat below the screen and could not be tapped.
 */
@RunWith(RobolectricTestRunner::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
@Config(sdk = [35], qualifiers = "w360dp-h640dp")
class QaflSheetScrollTest {
    @get:Rule
    val compose = createComposeRule()

    @Test
    fun theLastOfManyFoldersCanBePicked() {
        val folders = (1..80).map { "id$it" to "Folder $it" }
        var picked: String? = null
        compose.setContent {
            QaflTheme {
                QaflListSheet(onDismiss = {}) {
                    folderPickerItems(folders, null) { picked = it }
                }
            }
        }
        compose.onNodeWithTag(SHEET_BODY_TAG).performScrollToNode(hasText("Folder 80"))
        compose.onNodeWithText("Folder 80").performClick()
        assertEquals("id80", picked)
    }

    @Test
    fun theLastOfALongHistoryCanBeCopied() {
        val rows = (1..40).map { "1 January 20${10 + it % 15}, $it" to true }
        var copied = -1
        compose.setContent {
            QaflTheme {
                QaflListSheet(onDismiss = {}) {
                    historyItems(rows) { copied = it }
                }
            }
        }
        compose.onNodeWithTag(SHEET_BODY_TAG).performScrollToNode(hasText(rows.last().first, substring = true))
        compose.onNodeWithText(rows.last().first, substring = true).performClick()
        assertEquals(rows.lastIndex, copied)
    }
}
