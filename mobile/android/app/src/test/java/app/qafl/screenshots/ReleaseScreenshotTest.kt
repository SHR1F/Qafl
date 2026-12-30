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
import app.qafl.autofill.SaveChoice
import app.qafl.autofill.SaveSheet
import app.qafl.autofill.SaveUiState
import app.qafl.passkey.PasskeyChoice
import app.qafl.passkey.PasskeyMode
import app.qafl.passkey.PasskeySheet
import app.qafl.passkey.PasskeyUiState
import app.qafl.ui.screens.CameraAccess
import app.qafl.ui.screens.ScanActions
import app.qafl.ui.screens.ScanCodeUi
import app.qafl.ui.screens.ScanResultContent
import app.qafl.ui.screens.ScanFrame
import app.qafl.ui.screens.SheetFrame
import app.qafl.ui.theme.QaflTheme
import com.github.takahirom.roborazzi.captureRoboImage
import org.junit.Before
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.ParameterizedRobolectricTestRunner
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode

/** M5 screens: the QR scanner, what a scan found, the passkey sheet and "Save to Qafl". */
@RunWith(ParameterizedRobolectricTestRunner::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
@Config(sdk = [35])
class ReleaseScreenshotTest(private val variant: ScreenshotVariant) {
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

    /** A stand-in for the browser or app that asked (its own colours, not Qafl's). */
    @Composable
    private fun OtherApp() {
        Column(Modifier.fillMaxSize().background(Color(0xFFF6F7F9)).padding(28.dp)) {
            Text("shop.example", color = Color(0xFF1F5F8B), fontSize = 18.sp, modifier = Modifier.padding(top = 48.dp))
            Text("Create your account", color = Color(0xFF17202A), fontSize = 26.sp, modifier = Modifier.padding(top = 28.dp))
        }
    }

    @Test
    fun scanner() = shot("40_scan") { ScanFrame(CameraAccess.Allowed, null, ScanActions({}, {}, {}, {})) }

    @Test
    fun scannerAsks() = shot("40_scan_allow") { ScanFrame(CameraAccess.Ask, null, ScanActions({}, {}, {}, {})) }

    @Test
    fun scannerMessage() = shot("41_scan_not_a_code") {
        ScanFrame(
            CameraAccess.Allowed,
            if (ar) "رمز QR هذا ليس رمزًا لمرة واحدة." else "That QR code isn't a one-time code.",
            ScanActions({}, {}, {}, {}),
        )
    }

    @Test
    fun scanResult() = shot("42_scan_found") {
        SheetFrame {
            ScanResultContent(
                codes = listOf(
                    ScanCodeUi(if (ar) "بنك لومن" else "Lumen Bank", "sara.khalid", if (ar) "ب" else "L", 0, if (ar) "بنك لومن" else "Lumen Bank", true),
                    ScanCodeUi("GitHub", "sara-k", "G", 3, null, false),
                    ScanCodeUi("", "dev@work.example", "D", 5, null, false),
                ),
                saving = false,
                onToggle = {},
                onAdd = {},
                onCancel = {},
            )
        }
    }

    private val passkeyBase get() = PasskeyUiState(
        mode = PasskeyMode.Create,
        site = "shop.example",
        account = "sara@example.com",
        locked = false,
        vaultName = if (ar) "شخصي" else "Personal",
        biometricReady = true,
        choices = listOf(
            PasskeyChoice("1", if (ar) "متجر" else "Shop", "sara@example.com", if (ar) "م" else "S", 2),
            PasskeyChoice(null, if (ar) "عنصر جديد" else "A new item", "shop.example", "", 0),
        ),
        chosen = "1",
    )

    @Test
    fun passkeySave() = shot("43_passkey_save") {
        Box(Modifier.fillMaxSize()) {
            OtherApp()
            PasskeySheet(passkeyBase, {}, {}, {}, {}, {})
        }
    }

    @Test
    fun passkeyFromApp() = shot("44_passkey_app") {
        Box(Modifier.fillMaxSize()) {
            OtherApp()
            PasskeySheet(passkeyBase.copy(appPackage = "com.shop.example", chosen = null), {}, {}, {}, {}, {})
        }
    }

    @Test
    fun passkeyLocked() = shot("45_passkey_locked") {
        Box(Modifier.fillMaxSize()) {
            OtherApp()
            PasskeySheet(passkeyBase.copy(mode = PasskeyMode.Get, locked = true), {}, {}, {}, {}, {})
        }
    }

    @Test
    fun savePrompt() = shot("46_save_prompt") {
        Box(Modifier.fillMaxSize()) {
            OtherApp()
            SaveSheet(
                SaveUiState(
                    title = "shop.example",
                    username = "sara@example.com",
                    itemTitle = "shop.example",
                    locked = false,
                    vaultName = if (ar) "شخصي" else "Personal",
                    choices = listOf(
                        SaveChoice("1", if (ar) "متجر" else "Shop", "sara@example.com", if (ar) "م" else "S", 2),
                        SaveChoice(null, "", "", "", 0),
                    ),
                    chosen = "1",
                ),
                {}, {}, {}, {}, {}, {},
            )
        }
    }

    companion object {
        @JvmStatic
        @ParameterizedRobolectricTestRunner.Parameters(name = "{0}")
        fun variants() = ScreenshotVariant.all()
    }
}
