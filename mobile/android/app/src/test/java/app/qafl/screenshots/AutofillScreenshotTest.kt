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

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.padding
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.test.junit4.createComposeRule
import androidx.compose.ui.test.onRoot
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import app.qafl.autofill.AutofillSheet
import app.qafl.autofill.SheetUiState
import app.qafl.ui.theme.QaflTheme
import com.github.takahirom.roborazzi.captureRoboImage
import org.junit.Before
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.ParameterizedRobolectricTestRunner
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode

/** The autofill sheet (MOBILE.md §6.2) over a sample bank app, in the eight looks. */
@RunWith(ParameterizedRobolectricTestRunner::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
@Config(sdk = [35])
class AutofillScreenshotTest(private val variant: ScreenshotVariant) {
    @get:Rule
    val compose = createComposeRule()

    @Before
    fun look() = variant.apply()

    private val ar get() = variant.arabic

    private fun shot(name: String, state: SheetUiState) {
        compose.setContent {
            QaflTheme {
                Box(Modifier.fillMaxSize()) {
                    BankApp()
                    AutofillSheet(state, {}, {}, {}, {}, {}, {}, { _, _ -> })
                }
            }
        }
        compose.waitForIdle()
        compose.onRoot().captureRoboImage(screenshotPath(name, variant))
    }

    /** A stand-in for the app being filled (its own colours, not Qafl's). */
    @Composable
    private fun BankApp() {
        Column(Modifier.fillMaxSize().background(Color(0xFFF6F7F9)).padding(28.dp)) {
            Text("Lumen Bank", color = Color(0xFF1F5F8B), fontSize = 20.sp, modifier = Modifier.padding(top = 48.dp))
            Text("Welcome back", color = Color(0xFF17202A), fontSize = 26.sp, modifier = Modifier.padding(top = 28.dp))
        }
    }

    private val base get() = SheetUiState(
        title = if (ar) "بنك لومن" else "Lumen Bank",
        packageName = "com.lumenbank.app",
        locked = false,
        vaultName = if (ar) "شخصي" else "Personal",
        biometricReady = true,
    )

    @Test
    fun matches() = shot(
        "20_autofill_matches",
        base.copy(
            matches = listOf(
                SampleData.item(if (ar) "بنك لومن" else "Lumen Bank", "sara.khalid", if (ar) "ب" else "L", 0, folder = if (ar) "شخصي" else "Personal"),
                SampleData.item(if (ar) "بنك لومن" else "Lumen Bank", "khalid-family", if (ar) "ب" else "L", 0, folder = if (ar) "العائلة" else "Family"),
            ),
        ),
    )

    @Test
    fun locked() = shot("21_autofill_locked", base.copy(locked = true))

    @Test
    fun linkQuestion() = shot(
        "22_autofill_link",
        base.copy(searching = true, confirmLink = SampleData.item(if (ar) "بنك لومن" else "Lumen Bank", "sara.khalid", if (ar) "ب" else "L", 0)),
    )

    companion object {
        @JvmStatic
        @ParameterizedRobolectricTestRunner.Parameters(name = "{0}")
        fun variants() = ScreenshotVariant.all()
    }
}
