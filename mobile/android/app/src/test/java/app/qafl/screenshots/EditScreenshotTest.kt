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

package app.qafl.screenshots

import androidx.compose.runtime.Composable
import androidx.compose.ui.test.junit4.createComposeRule
import androidx.compose.ui.test.onRoot
import app.qafl.core.PasswordQuality
import app.qafl.ui.screens.ChangeActions
import app.qafl.ui.screens.ChangeContent
import app.qafl.ui.screens.ChangeUi
import app.qafl.ui.screens.DeleteContent
import app.qafl.ui.screens.DiscardContent
import app.qafl.ui.screens.EditActions
import app.qafl.ui.screens.EditFieldUi
import app.qafl.ui.screens.EditItemScreen
import app.qafl.ui.screens.EditState
import app.qafl.ui.screens.GeneratorActions
import app.qafl.ui.screens.GeneratorContent
import app.qafl.ui.screens.GeneratorState
import app.qafl.ui.screens.ItemMenuActions
import app.qafl.ui.screens.ItemMenuContent
import app.qafl.ui.screens.OldEditsContent
import app.qafl.ui.screens.SheetFrame
import app.qafl.ui.screens.TypePickerContent
import app.qafl.ui.theme.QaflTheme
import com.github.takahirom.roborazzi.captureRoboImage
import org.junit.Before
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.ParameterizedRobolectricTestRunner
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode

/** M4 screens (MOBILE.md §5.6) in the eight looks. */
@RunWith(ParameterizedRobolectricTestRunner::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
@Config(sdk = [35])
class EditScreenshotTest(private val variant: ScreenshotVariant) {
    @get:Rule
    val compose = createComposeRule()

    @Before
    fun look() = variant.apply()

    private val ar get() = variant.arabic

    private fun shot(name: String, content: @Composable () -> Unit) {
        compose.setContent { QaflTheme { content() } }
        compose.waitForIdle()
        compose.onRoot().captureRoboImage(screenshotPath(name, variant))
    }

    private val noActions = EditActions({}, {}, {}, { _, _ -> }, {}, {}, {}, {}, {}, {}, {}, {}, {})

    @Test
    fun editLogin() = shot("30_edit_login") {
        EditItemScreen(
            EditState(
                itemId = "1",
                typeId = "login",
                title = "GitHub",
                fields = listOf(
                    EditFieldUi("UserName", "sara.k@mail.com", false, ltr = true),
                    EditFieldUi("Password", "Tq7#mLx0-vR2pZ9w!kE4", true),
                ),
                url = "https://github.com",
                notes = if (ar) "حساب العمل" else "Work account",
                otp = "otpauth://totp/GitHub:sara.k?secret=JBSWY3DPEHPK3PXP",
                favorite = true,
                folderPath = if (ar) "العمل" else "Work",
                revealed = setOf("Password"),
                quality = PasswordQuality.EXCELLENT,
                dirty = true,
            ),
            noActions,
        )
    }

    @Test
    fun newCard() = shot("31_new_card") {
        EditItemScreen(
            EditState(
                itemId = null,
                typeId = "card",
                title = "",
                fields = listOf(
                    EditFieldUi("Cardholder name", "", false),
                    EditFieldUi("Card number", "", true),
                    EditFieldUi("Expiry date", "", false),
                    EditFieldUi("Security code", "", true),
                    EditFieldUi("PIN", "", true),
                ),
                url = "",
                notes = "",
                otp = "",
                favorite = false,
                folderPath = "",
                dirty = true,
            ),
            noActions,
        )
    }

    @Test
    fun generator() = shot("32_generator") {
        SheetFrame {
            GeneratorContent(GeneratorState(preview = "Tq7#mLx0-vR2pZ9w!kE4", entropyBits = 123), GeneratorActions({}, {}, {}))
        }
    }

    @Test
    fun typePicker() = shot("33_type_picker") { SheetFrame { TypePickerContent(showMore = true, onMore = {}, onPick = {}) } }

    @Test
    fun itemMenu() = shot("34_item_menu") { SheetFrame { ItemMenuContent(ItemMenuActions({}, {}, {}, {}, {}, {})) } }

    @Test
    fun deleteConfirm() = shot("35_delete") { SheetFrame { DeleteContent("GitHub", false, {}, {}) } }

    @Test
    fun discard() = shot("37_discard") { SheetFrame { DiscardContent("GitHub", isNew = false, {}, {}) } }

    @Test
    fun change() = shot("38_change_password") {
        SheetFrame {
            ChangeContent(
                ChangeUi("1", "GitHub", hasSite = true, newPassword = "Tq7#mLx0-vR2pZ9w!kE4", left = true, renews = if (ar) "3 يناير 2027" else "3 Jan 2027"),
                ChangeActions({}, {}, {}, {}, {}, {}),
            )
        }
    }

    @Test
    fun oldEdits() = shot("36_old_edits") {
        SheetFrame { OldEditsContent(null, working = false, error = null, onAdd = {}, onChooseKeyFile = {}, onDelete = {}) }
    }

    companion object {
        @JvmStatic
        @ParameterizedRobolectricTestRunner.Parameters(name = "{0}")
        fun variants() = ScreenshotVariant.all()
    }
}
