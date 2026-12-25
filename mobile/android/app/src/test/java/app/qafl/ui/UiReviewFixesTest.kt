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

import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.test.assertIsDisplayed
import androidx.compose.ui.test.assertTextContains
import androidx.compose.ui.test.getUnclippedBoundsInRoot
import androidx.compose.ui.test.junit4.createComposeRule
import androidx.compose.ui.test.onNodeWithContentDescription
import androidx.compose.ui.test.onNodeWithTag
import androidx.compose.ui.test.onNodeWithText
import androidx.compose.ui.test.performClick
import androidx.compose.ui.test.performScrollTo
import androidx.compose.ui.test.performTextInput
import androidx.compose.ui.unit.LayoutDirection
import app.qafl.ui.screens.LargeTypeScreen
import app.qafl.ui.screens.OldEditsContent
import app.qafl.ui.screens.SheetFrame
import app.qafl.ui.screens.UNLOCK_FIND_AGAIN_TAG
import app.qafl.ui.screens.UnlockScreen
import app.qafl.ui.screens.UnlockUiState
import app.qafl.ui.theme.QaflTheme
import java.io.File
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [35], qualifiers = "w412dp-h915dp-xxhdpi")
class UiReviewFixesTest {
    @get:Rule
    val compose = createComposeRule()

    @Test
    fun largeTypeScreenKeepsPasswordLeftToRightInArabicRtl() {
        compose.setContent {
            QaflTheme {
                CompositionLocalProvider(LocalLayoutDirection provides LayoutDirection.Rtl) {
                    LargeTypeScreen(label = "كلمة المرور", value = "AbCdEfGh", onClose = {})
                }
            }
        }
        val xs = listOf("A", "b", "C", "d", "E", "f", "G", "h").map { ch ->
            compose.onNodeWithText(ch).getUnclippedBoundsInRoot().left
        }
        for (i in 0 until xs.lastIndex) {
            assertTrue(
                "LargeTypeScreen must render characters left-to-right in RTL: $xs",
                xs[i] < xs[i + 1],
            )
        }
        val group1 = compose.onNodeWithText("1").getUnclippedBoundsInRoot().left
        val group2 = compose.onNodeWithText("5").getUnclippedBoundsInRoot().left
        assertTrue("Group 1 must sit left of group 5 in RTL ($group1 vs $group2)", group1 < group2)
    }

    @Test
    fun unlockScreenShowsOneTapFindAgainButtonWhenPermissionLost() {
        var clicked = false
        compose.setContent {
            QaflTheme {
                UnlockScreen(
                    state = UnlockUiState(
                        vaultName = "Personal",
                        meta = "Google Drive",
                        biometricReady = false,
                        usesKeyFile = false,
                        permissionLost = true,
                        fileName = "Personal.kdbx",
                    ),
                    onPassword = {},
                    onBiometric = {},
                    onChooseKeyFile = {},
                    onSwitchVault = {},
                    onFindAgain = { clicked = true },
                )
            }
        }
        compose.onNodeWithTag(UNLOCK_FIND_AGAIN_TAG)
            .performScrollTo()
            .assertIsDisplayed()
            .assertTextContains("Find Personal.kdbx again")
            .performClick()
        assertTrue(clicked)
    }

    @Test
    fun oldEditsAreAddedWithTheOldPasswordOrDeletedAfterAQuestion() {
        var typed: String? = null
        var deleted = false
        compose.setContent {
            QaflTheme {
                SheetFrame {
                    OldEditsContent(
                        keyFileName = null,
                        working = false,
                        error = null,
                        onAdd = { typed = it.decodeToString() },
                        onChooseKeyFile = {},
                        onDelete = { deleted = true },
                    )
                }
            }
        }
        compose.onNodeWithText("Add to the vault").performClick()
        assertNull("Nothing to open them with yet", typed)
        compose.onNodeWithContentDescription("Old master password").performTextInput("before")
        compose.onNodeWithText("Add to the vault").performClick()
        assertEquals("before", typed)

        compose.onNodeWithText("Delete these changes").performClick()
        assertFalse("Asks first", deleted)
        compose.onNodeWithText("Delete").performClick()
        assertTrue(deleted)
    }

    @Test
    fun masterPasswordInputsNeverUseRememberSaveable() {
        val repo = File(System.getProperty("qafl.repoRoot") ?: "../../..")
        val files = listOf(
            "mobile/android/app/src/main/java/app/qafl/ui/screens/UnlockScreen.kt",
            "mobile/android/app/src/main/java/app/qafl/ui/screens/FirstRunScreen.kt",
            "mobile/android/app/src/main/java/app/qafl/ui/screens/EditSheets.kt",
            "mobile/android/app/src/main/java/app/qafl/autofill/AutofillSheet.kt",
        )
        val bad = Regex("""var\s+(?:password|confirm)\s+by\s+rememberSaveable""")
        for (rel in files) {
            val text = File(repo, rel).readText()
            assertFalse("$rel must not persist master passwords in savedInstanceState", bad.containsMatchIn(text))
        }
    }
}
