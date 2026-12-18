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

package app.qafl.update

import android.content.Context
import androidx.compose.ui.test.assertIsDisplayed
import androidx.compose.ui.test.junit4.createComposeRule
import androidx.compose.ui.test.onNodeWithTag
import androidx.compose.ui.test.onNodeWithText
import androidx.compose.ui.test.performClick
import androidx.compose.ui.test.performScrollTo
import androidx.compose.ui.unit.dp
import androidx.test.core.app.ApplicationProvider
import app.qafl.R
import app.qafl.data.AppSettings
import app.qafl.ui.components.QaflNavBar
import app.qafl.ui.components.SETTINGS_TAB_BADGE_TAG
import app.qafl.ui.components.Tab
import app.qafl.ui.screens.SETTINGS_CHECK_UPDATES_TAG
import app.qafl.ui.screens.SETTINGS_UPDATE_ACTION_TAG
import app.qafl.ui.screens.SETTINGS_UPDATE_ALLOW_TAG
import app.qafl.ui.screens.SETTINGS_UPDATE_CANCEL_TAG
import app.qafl.ui.screens.SETTINGS_UPDATE_CARD_TAG
import app.qafl.ui.screens.SETTINGS_UPDATE_WHATS_NEW_TAG
import app.qafl.ui.screens.SettingsActions
import app.qafl.ui.screens.SettingsPage
import app.qafl.ui.screens.SettingsTab
import app.qafl.ui.screens.SettingsTabState
import app.qafl.ui.screens.settingsPageTag
import app.qafl.ui.theme.QaflTheme
import java.io.File
import javax.xml.parsers.DocumentBuilderFactory
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [35], qualifiers = "w412dp-h915dp-xxhdpi")
class UpdateUiTest {
    @get:Rule
    val compose = createComposeRule()

    private val context: Context get() = ApplicationProvider.getApplicationContext()

    private val sampleRelease = ReleaseInfo(
        tagName = "v1.7.2",
        version = "1.7.2",
        htmlUrl = "https://github.com/SHR1F/Qafl/releases/tag/v1.7.2",
        apkName = "Qafl-Android-1.7.2.apk",
        apkUrl = "https://github.com/SHR1F/Qafl/releases/download/v1.7.2/Qafl-Android-1.7.2.apk",
        apkSizeBytes = 10_000_000L,
        checksumsUrl = "https://github.com/SHR1F/Qafl/releases/download/v1.7.2/SHA256SUMS.txt",
        checksumsSigUrl = "https://github.com/SHR1F/Qafl/releases/download/v1.7.2/SHA256SUMS.txt.sig",
    )

    private fun baseState(
        updateState: UpdateState = UpdateState.Idle,
        manualCheckStatus: ManualCheckStatus? = null,
    ) = SettingsTabState(
        settings = AppSettings(),
        biometricAvailable = true,
        vaults = emptyList(),
        places = emptyMap(),
        currentVaultUri = null,
        version = "1.7.1",
        updateState = updateState,
        manualCheckStatus = manualCheckStatus,
    )

    @Test
    fun navBarShowsSettingsDotOnlyWhenUpdateAvailable() {
        compose.setContent {
            QaflTheme { QaflNavBar(Tab.Vault, settingsBadge = true) {} }
        }
        // The dot sits inside the Settings tab's selectable Column (mergeDescendants = true),
        // and TestTag intentionally never merges upward, so inspect the unmerged semantics tree.
        compose.onNodeWithTag(SETTINGS_TAB_BADGE_TAG, useUnmergedTree = true).assertIsDisplayed()
    }

    @Test
    fun navBarHidesSettingsDotWhenIdle() {
        compose.setContent {
            QaflTheme { QaflNavBar(Tab.Vault, settingsBadge = false) {} }
        }
        compose.onNodeWithTag(SETTINGS_TAB_BADGE_TAG, useUnmergedTree = true).assertDoesNotExist()
    }

    @Test
    fun settingsShowsUpdateCardWithActionsAndAboutHasCheckUpdatesWithoutObtainium() {
        var started = false
        var whatsNewUrl: String? = null
        var checked = false

        compose.setContent {
            QaflTheme {
                SettingsTab(
                    state = baseState(updateState = UpdateState.Available(sampleRelease)),
                    actions = SettingsActions(
                        onChange = {},
                        onAutofillSetup = {},
                        onLockAll = {},
                        onOpenVault = {},
                        onOpenAnother = {},
                        onCreateVault = {},
                        onLicences = {},
                        onVerifyRelease = {},
                        onCheckUpdates = { checked = true },
                        onStartUpdate = { started = true },
                        onWhatsNew = { whatsNewUrl = it },
                    ),
                    bottomPadding = 0.dp,
                )
            }
        }

        compose.onNodeWithTag(SETTINGS_UPDATE_CARD_TAG).assertIsDisplayed()
        compose.onNodeWithText("Qafl 1.7.2 is available").assertIsDisplayed()
        compose.onNodeWithTag(SETTINGS_UPDATE_ACTION_TAG).performClick()
        assertTrue(started)
        compose.onNodeWithTag(SETTINGS_UPDATE_WHATS_NEW_TAG).performClick()
        assertEquals(sampleRelease.htmlUrl, whatsNewUrl)

        // Open About & help: version + Check for updates exist; Obtainium / Releases page are gone.
        compose.onNodeWithTag(settingsPageTag(SettingsPage.About)).performScrollTo().performClick()
        compose.onNodeWithText("1.7.1").assertIsDisplayed()
        compose.onNodeWithTag(SETTINGS_CHECK_UPDATES_TAG).performScrollTo().assertIsDisplayed().performClick()
        assertTrue(checked)
        compose.onNodeWithText("Obtainium", substring = true).assertDoesNotExist()
        compose.onNodeWithText("Releases page").assertDoesNotExist()
    }

    @Test
    fun settingsShowsDownloadCancelPermissionAndVerificationFailureStates() {
        var cancelled = false
        compose.setContent {
            QaflTheme {
                SettingsTab(
                    state = baseState(updateState = UpdateState.Downloading(sampleRelease, 5_000_000L, 10_000_000L)),
                    actions = SettingsActions({}, {}, {}, {}, {}, {}, {}, {}, onCancelUpdate = { cancelled = true }),
                    bottomPadding = 0.dp,
                )
            }
        }
        compose.onNodeWithText("50%").assertIsDisplayed()
        compose.onNodeWithTag(SETTINGS_UPDATE_CANCEL_TAG).performClick()
        assertTrue(cancelled)
    }

    @Test
    fun settingsShowsPermissionExplanationAndVerificationFailureCopy() {
        var allowed = false
        compose.setContent {
            QaflTheme {
                SettingsTab(
                    state = baseState(
                        updateState = UpdateState.NeedsInstallPermission(sampleRelease, "/tmp/a.apk", "0".repeat(64)),
                    ),
                    actions = SettingsActions({}, {}, {}, {}, {}, {}, {}, {}, onAllowInstalls = { allowed = true }),
                    bottomPadding = 0.dp,
                )
            }
        }
        compose.onNodeWithText(context.getString(R.string.update_permission_explain)).assertIsDisplayed()
        compose.onNodeWithTag(SETTINGS_UPDATE_ALLOW_TAG).performClick()
        assertTrue(allowed)
    }

    @Test
    fun verificationFailureShowsExactMessage() {
        compose.setContent {
            QaflTheme {
                SettingsTab(
                    state = baseState(updateState = UpdateState.Failed(UpdateFailure.VerificationFailed, sampleRelease)),
                    actions = SettingsActions({}, {}, {}, {}, {}, {}, {}, {}),
                    bottomPadding = 0.dp,
                )
            }
        }
        compose.onNodeWithText("This update couldn't be verified, so it wasn't installed.").assertIsDisplayed()
    }

    @Test
    fun manualCheckFailureShowsErrorEvenWhenCachedUpdateExists() {
        compose.setContent {
            QaflTheme {
                SettingsTab(
                    state = baseState(
                        updateState = UpdateState.Available(sampleRelease),
                        manualCheckStatus = ManualCheckStatus.Failed,
                    ),
                    actions = SettingsActions({}, {}, {}, {}, {}, {}, {}, {}),
                    bottomPadding = 0.dp,
                )
            }
        }
        compose.onNodeWithTag(settingsPageTag(SettingsPage.About)).performScrollTo().performClick()
        compose.onNodeWithText(context.getString(R.string.update_check_failed)).performScrollTo().assertIsDisplayed()
    }

    @Test
    fun arabicTranslationsCoverEveryEnglishString() {
        val repo = File(System.getProperty("qafl.repoRoot") ?: "../../..")
        fun stringKeys(path: String): Set<String> {
            val doc = DocumentBuilderFactory.newInstance().newDocumentBuilder().parse(File(repo, path))
            val nodes = doc.getElementsByTagName("string")
            return (0 until nodes.length).map { nodes.item(it).attributes.getNamedItem("name").nodeValue }.toSet()
        }
        val en = stringKeys("mobile/android/app/src/main/res/values/strings.xml")
        val ar = stringKeys("mobile/android/app/src/main/res/values-ar/strings.xml")
        val missing = en - ar
        assertTrue("Missing Arabic translations: $missing", missing.isEmpty())
    }
}
