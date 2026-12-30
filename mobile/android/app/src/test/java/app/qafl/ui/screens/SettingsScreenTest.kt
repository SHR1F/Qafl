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

import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.test.SemanticsNodeInteraction
import androidx.compose.ui.test.assertIsNotEnabled
import androidx.compose.ui.test.junit4.createComposeRule
import androidx.compose.ui.test.onNodeWithContentDescription
import androidx.compose.ui.test.onNodeWithTag
import androidx.compose.ui.test.onNodeWithText
import androidx.compose.ui.test.performClick
import androidx.compose.ui.test.performScrollTo
import androidx.compose.ui.unit.dp
import app.qafl.data.AppSettings
import app.qafl.ui.theme.QaflAccent
import app.qafl.ui.theme.QaflTheme
import app.qafl.ui.theme.ThemeMode
import org.junit.Assert.assertEquals
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [35])
class SettingsScreenTest {
    @get:Rule
    val compose = createComposeRule()

    private var settings by mutableStateOf(AppSettings())
    private val pressed = mutableListOf<String>()

    private fun show(filling: Boolean = true, passkeys: Boolean = true, biometric: Boolean = true) = compose.setContent {
        QaflTheme {
            SettingsTab(
                SettingsTabState(
                    settings = settings,
                    biometricAvailable = biometric,
                    vaults = emptyList(),
                    places = emptyMap(),
                    currentVaultUri = null,
                    version = "1.0",
                    showAutofill = true,
                    autofillEnabled = filling,
                    showPasskeys = true,
                    passkeysEnabled = passkeys,
                    showLanguage = true,
                ),
                SettingsActions(
                    onChange = { settings = it(settings) },
                    onAutofillSetup = { pressed += "filling" },
                    onLockAll = { pressed += "lock" },
                    onOpenVault = {},
                    onOpenAnother = {},
                    onCreateVault = {},
                    onLicences = {},
                    onPasskeySetup = { pressed += "passkeys" },
                    onChromeSetup = { pressed += "chrome" },
                    onExport = { pressed += "export" },
                ),
                0.dp,
            )
        }
    }

    private fun page(page: SettingsPage) = compose.onNodeWithTag(settingsPageTag(page)).press()
    private fun tap(text: String) = compose.onNodeWithText(text).press()
    private fun SemanticsNodeInteraction.press() {
        performScrollTo().performClick()
        compose.waitForIdle()
    }

    private fun back() {
        compose.onNodeWithContentDescription("Back").performClick()
        compose.waitForIdle()
    }

    /** Every setting that the old pages had is still here, and changes the same value. */
    @Test
    fun everySettingCanStillBeChanged() {
        show()
        page(SettingsPage.Security)
        tap("Fingerprint or face")
        tap("Ask for the master password every")
        compose.onNodeWithText("30 days").performClick()
        tap("When the phone locks")
        tap("After leaving Qafl for")
        compose.onNodeWithText("15 min").performClick()
        tap("Clear what I copy after")
        compose.onNodeWithText("90 s").performClick()
        tap("Allow screenshots")
        back()
        page(SettingsPage.Autofill)
        tap("Fill in browsers")
        tap("Show logins above the keyboard")
        tap("Copy the one-time code too")
        tap("Offer to save new logins")
        back()
        page(SettingsPage.Appearance)
        tap("Dark")
        compose.onNodeWithContentDescription("Berry").press()
        tap("Start with search")
        assertEquals(
            AppSettings(
                biometric = false,
                passwordEveryDays = 30,
                lockOnScreenOff = false,
                autoLockMinutes = 15,
                clipboardSeconds = 90,
                theme = ThemeMode.Dark,
                accent = QaflAccent.Berry,
                allowScreenshots = true,
                keyboardOnVault = true,
                inlineSuggestions = false,
                autofillInBrowsers = false,
                offerToSave = false,
                copyCodeAfterFill = false,
            ),
            settings,
        )
    }

    /** The sentence says how things stand, and its words lead to where they are changed. */
    @Test
    fun theSentenceIsTrueAndCanBeChanged() {
        show(filling = false)
        compose.onNodeWithContentDescription("Unlock with: your fingerprint").assertExists()
        compose.onNodeWithContentDescription("Filling and passkeys: off").assertExists()
        compose.onNodeWithContentDescription("After leaving Qafl for: 2 min after you leave").press()
        compose.onNodeWithText("5 min").performClick()
        compose.waitForIdle()
        assertEquals(5, settings.autoLockMinutes)
        compose.onNodeWithContentDescription("After leaving Qafl for: 5 min after you leave").assertExists()
    }

    @Test
    fun whatAndroidHasToAllowLeadsThere() {
        show(filling = false, passkeys = false)
        page(SettingsPage.Autofill)
        compose.onNodeWithContentDescription("Turn on, Fill in apps and websites").press()
        compose.onNodeWithContentDescription("Turn on, Passkeys").press()
        tap("Fill in Chrome")
        assertEquals(listOf("filling", "passkeys", "chrome"), pressed)
    }

    @Test
    fun withoutAFingerprintTheSwitchSaysWhy() {
        show(biometric = false)
        compose.onNodeWithContentDescription("Unlock with: your password").assertExists()
        page(SettingsPage.Security)
        compose.onNodeWithText("Fingerprint or face").assertIsNotEnabled()
        compose.onNodeWithText("Set up a fingerprint or face in Android settings first.").assertExists()
    }
}
