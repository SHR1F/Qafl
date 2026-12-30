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

import android.content.Context
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.padding
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.test.junit4.createComposeRule
import androidx.compose.ui.test.onRoot
import androidx.compose.ui.unit.dp
import androidx.test.core.app.ApplicationProvider
import app.qafl.R
import app.qafl.core.PasswordQuality
import app.qafl.data.AppSettings
import app.qafl.ui.components.LocalToasts
import app.qafl.ui.components.QaflNavBar
import app.qafl.ui.components.QaflToast
import app.qafl.ui.components.Tab
import app.qafl.ui.components.ToastMessage
import app.qafl.ui.components.ToastState
import app.qafl.ui.screens.CodeRowUi
import app.qafl.ui.screens.CodeUi
import app.qafl.ui.screens.CodesTab
import app.qafl.ui.screens.CodesTabState
import app.qafl.ui.screens.CreateVaultScreen
import app.qafl.ui.screens.CreateVaultState
import app.qafl.ui.screens.FILTER_ALL
import app.qafl.ui.screens.FILTER_FAVORITES
import app.qafl.ui.screens.FirstRunScreen
import app.qafl.ui.screens.HealthUi
import app.qafl.ui.screens.HowToScreen
import app.qafl.ui.screens.ItemActions
import app.qafl.ui.screens.ItemScreen
import app.qafl.ui.screens.ItemScreenState
import app.qafl.ui.screens.LargeTypeScreen
import app.qafl.ui.screens.QuickActionsContent
import app.qafl.ui.screens.SafetyActions
import app.qafl.ui.screens.SafetyCheck
import app.qafl.ui.screens.SafetyNote
import app.qafl.ui.screens.SafetyTab
import app.qafl.ui.screens.SafetyTabState
import app.qafl.ui.screens.SearchActions
import app.qafl.ui.screens.SearchScreen
import app.qafl.ui.screens.SearchState
import app.qafl.ui.screens.SettingsActions
import app.qafl.ui.screens.SettingsTab
import app.qafl.ui.screens.SettingsTabState
import app.qafl.ui.screens.SheetFrame
import app.qafl.ui.screens.ShowActions
import app.qafl.ui.screens.ShowChoice
import app.qafl.ui.screens.ShowContent
import app.qafl.ui.screens.ShowState
import app.qafl.ui.screens.UnlockScreen
import app.qafl.ui.screens.UnlockUiState
import app.qafl.ui.screens.VaultNotice
import app.qafl.ui.screens.VaultSwitcherContent
import app.qafl.ui.screens.VaultTab
import app.qafl.ui.screens.VaultTabActions
import app.qafl.ui.screens.VaultTabState
import app.qafl.ui.screens.WifiQrContent
import app.qafl.ui.theme.LatinDigitsContext
import app.qafl.ui.theme.LocalReducedMotion
import app.qafl.ui.theme.QaflTheme
import app.qafl.ui.vault.VaultSort
import app.qafl.ui.vault.sectionedList
import com.github.takahirom.roborazzi.captureRoboImage
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.SupervisorJob
import org.junit.Before
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.ParameterizedRobolectricTestRunner
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode

/**
 * Every M2 screen in the eight looks of [ScreenshotVariant], with the mockups' sample
 * vault. CI uploads the images; the PR shows them beside the mockups.
 */
@RunWith(ParameterizedRobolectricTestRunner::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
@Config(sdk = [35])
class ScreensScreenshotTest(private val variant: ScreenshotVariant) {
    @get:Rule
    val compose = createComposeRule()

    private val ar get() = variant.arabic

    @Before
    fun look() = variant.apply()

    private fun shot(name: String, content: @Composable () -> Unit) {
        compose.setContent { QaflTheme { content() } }
        compose.waitForIdle()
        compose.onRoot().captureRoboImage(screenshotPath(name, variant))
    }

    @Composable
    private fun WithTabs(tab: Tab, content: @Composable () -> Unit) {
        Column(Modifier.fillMaxSize()) {
            Box(Modifier.weight(1f)) { content() }
            QaflNavBar(tab) {}
        }
    }

    private val noVaultActions = VaultTabActions({}, {}, {}, {}, {}, {}, {}, {})
    private val noItemActions = ItemActions({}, {}, {}, {}, {}, {}, {}, {}, {})

    @Test
    fun firstRun() = shot("01_first_run") { FirstRunScreen({}, {}, {}) }

    @Test
    fun unlock() = shot("02_unlock") {
        UnlockScreen(
            UnlockUiState(
                vaultName = if (ar) "شخصي" else "Personal",
                meta = if (ar) "حُدِّثت قبل دقيقتين · Google Drive" else "Updated 2 min ago · Google Drive",
                biometricReady = true,
                usesKeyFile = false,
            ),
            {}, {}, {}, {},
        )
    }

    @Test
    fun unlockWrongPassword() = shot("03_unlock_error") {
        UnlockScreen(
            UnlockUiState(
                vaultName = if (ar) "شخصي" else "Personal",
                meta = null,
                biometricReady = false,
                usesKeyFile = true,
                keyFileName = "personal.keyx",
                error = if (ar) "كلمة المرور وملف المفتاح هذان لا يفتحان هذه الخزنة." else "That password and key file don't open this vault.",
            ),
            {}, {}, {}, {},
        )
    }

    private fun vaultState() = VaultTabState(
        vaultName = if (ar) "شخصي" else "Personal",
        itemCount = 214,
        recent = SampleData.recent(ar),
        favorites = SampleData.favorites(ar),
        all = SampleData.all(ar),
        place = "Google Drive",
        safety = SafetyNote(SafetyCheck.Reused, 2),
        sections = sectionedList(
            SampleData.all(ar),
            VaultSort.Name,
            if (ar) java.util.Locale.forLanguageTag("ar") else java.util.Locale.ENGLISH,
            neverUsedLabel = "",
        ),
    )

    @Test
    fun vault() = shot("04_vault") { WithTabs(Tab.Vault) { VaultTab(vaultState(), noVaultActions, 0.dp) } }

    @Test
    fun vaultOldEdits() = shot("04_vault_old_edits") {
        WithTabs(Tab.Vault) { VaultTab(vaultState().copy(notice = VaultNotice.OldEdits, safety = null), noVaultActions, 0.dp) }
    }

    /** What the logo says after a copy. The message is there from the start, so its first frame is its last. */
    @Test
    fun vaultCopied() = shot("04_vault_copied") {
        val context = LatinDigitsContext(ApplicationProvider.getApplicationContext<Context>())
        val toasts = remember {
            ToastState(CoroutineScope(SupervisorJob())).apply {
                show(context.getString(R.string.toast_code_copied), context.getString(R.string.toast_clears_in, 30))
            }
        }
        CompositionLocalProvider(LocalToasts provides toasts, LocalReducedMotion provides true) {
            WithTabs(Tab.Vault) { VaultTab(vaultState(), noVaultActions, 0.dp) }
        }
    }

    @Test
    fun vaultEmpty() = shot("04_vault_empty") {
        WithTabs(Tab.Vault) {
            VaultTab(
                vaultState().copy(itemCount = 0, all = emptyList(), recent = emptyList(), favorites = emptyList(), sections = emptyList(), safety = null),
                noVaultActions,
                0.dp,
            )
        }
    }

    @Test
    fun vaultShow() = shot("05_vault_show") {
        SheetFrame {
            ShowContent(
                ShowState(
                    choices = listOf(FILTER_ALL to 214, FILTER_FAVORITES to 9, "login" to 180, "card" to 6, "passkeys" to 12, "secure-note" to 16).map { ShowChoice(it.first, it.second) },
                    filter = FILTER_ALL,
                    sort = VaultSort.Name,
                    hasFolders = true,
                ),
                ShowActions({}, {}, {}, {}),
            )
        }
    }

    @Test
    fun vaultSearch() = shot("05_vault_search") {
        val found = SampleData.all(ar).filter { it.hasCode }.take(3)
        SearchScreen(SearchState("mail", found, SampleData.recent(ar)), SearchActions({}, {}, {}, {}, {}, {}))
    }

    @Test
    fun item() = shot("06_item") {
        ItemScreen(
            ItemScreenState(
                detail = SampleData.githubDetail(ar),
                lastUsed = if (ar) "آخر استخدام اليوم" else "Last used today",
                dates = if (ar) "أُنشئ 3 نوفمبر 2025 · عُدّل 1 نوفمبر 2026" else "Created 3 Nov 2025 · Changed 1 Nov 2026",
                code = CodeUi("482 913", "107 556", 18, 30, false),
                health = HealthUi(PasswordQuality.EXCELLENT, 0),
                canEdit = true,
            ),
            noItemActions,
        )
    }

    @Test
    fun itemRevealedWithProblem() = shot("07_item_wifi") {
        ItemScreen(
            ItemScreenState(
                detail = SampleData.wifiDetail(ar),
                lastUsed = if (ar) "آخر استخدام قبل 9 أيام" else "Last used 9 days ago",
                dates = if (ar) "أُنشئ 25 مايو 2026 · عُدّل 1 نوفمبر 2026" else "Created 25 May 2026 · Changed 1 Nov 2026",
                health = HealthUi(PasswordQuality.WEAK, 2),
                revealed = mapOf("Password" to "sunny-day-42"),
                canEdit = true,
            ),
            noItemActions,
        )
    }

    @Test
    fun codes() = shot("08_codes") {
        val names = if (ar) listOf("GitHub · sara.k", "بنك لومن", "Cloud Drive · work", "بريد نورثويند", "مسجل النطاقات", "Steam")
        else listOf("GitHub · sara.k", "Lumen Bank", "Cloud Drive · work", "Northwind Mail", "Domain registrar", "Steam")
        val rows = listOf(
            CodeRowUi("1", names[0], "G", 2, CodeUi("482 913", "107 556", 18, 30, false)),
            CodeRowUi("2", names[1], if (ar) "ب" else "L", 0, CodeUi("107 556", "482 913", 18, 30, false)),
            CodeRowUi("3", names[2], "C", 1, CodeUi("930 241", "228 409", 18, 30, false)),
            CodeRowUi("4", names[3], if (ar) "ب" else "N", 6, CodeUi("615 078", "930 241", 4, 30, false)),
            CodeRowUi("5", names[4], "D", 3, CodeUi("228 409", "615 078", 18, 30, false)),
            CodeRowUi("6", names[5], "S", 5, CodeUi("K7Q2M", "9P3VP", 18, 30, true)),
        )
        Box(Modifier.fillMaxSize()) {
            WithTabs(Tab.Codes) { CodesTab(CodesTabState(rows, canScan = true), {}, {}, {}, 0.dp) }
            QaflToast(
                ToastMessage(if (ar) "تم نسخ الرمز" else "Code copied", if (ar) "يُمسح بعد 30 ث" else "clears in 30 s"),
                Modifier.align(Alignment.BottomCenter).padding(bottom = 112.dp),
            )
        }
    }

    @Test
    fun safety() = shot("09_safety") {
        WithTabs(Tab.Safety) {
            SafetyTab(
                SafetyTabState(
                    counts = mapOf(SafetyCheck.Reused to 2, SafetyCheck.Weak to 1, SafetyCheck.Old to 4, SafetyCheck.NoCode to 5, SafetyCheck.Expiring to 0),
                    toFix = 3,
                    groups = listOf(SampleData.all(ar).take(2)),
                ),
                SafetyActions({}, {}, {}, {}, {}),
                0.dp,
            )
        }
    }

    @Test
    fun safetyClean() = shot("09_safety_clean") { WithTabs(Tab.Safety) { SafetyTab(SafetyTabState(), SafetyActions({}, {}, {}, {}, {}), 0.dp) } }

    @Test
    fun settings() = shot("10_settings") {
        val vaults = if (ar) SampleData.vaultsArabic else SampleData.vaults
        WithTabs(Tab.Settings) {
            SettingsTab(
                SettingsTabState(
                    settings = AppSettings(),
                    biometricAvailable = true,
                    vaults = vaults,
                    places = vaults.associate { it.uri to it.place },
                    currentVaultUri = vaults.first().uri,
                    version = "0.1.0",
                    showAutofill = true,
                    autofillEnabled = true,
                ),
                SettingsActions({}, {}, {}, {}, {}, {}, {}),
                0.dp,
            )
        }
    }

    @Test
    fun vaultSwitcher() = shot("11_switcher") {
        val vaults = if (ar) SampleData.vaultsArabic else SampleData.vaults
        SheetFrame {
            VaultSwitcherContent(vaults, vaults.associate { it.uri to it.place }, vaults.first().uri, {}, {}, {}, open = true)
        }
    }

    @Test
    fun quickActions() = shot("12_quick_actions") {
        SheetFrame { QuickActionsContent(SampleData.github(ar), hasUsername = true, hasPassword = true) {} }
    }

    @Test
    fun wifiQr() = shot("13_wifi_qr") {
        SheetFrame { WifiQrContent("Qafl-5G", "WIFI:T:WPA;S:Qafl-5G;P:sample-only;;") }
    }

    @Test
    fun largeType() = shot("14_large_type") {
        LargeTypeScreen(if (ar) "كلمة المرور" else "Password", "Tq7#mLx0-vR2pZ9w!kE4") {}
    }

    @Test
    fun createVault() = shot("15_create_vault") {
        CreateVaultScreen(CreateVaultState(quality = PasswordQuality.GOOD), {}, { _, _ -> }, {})
    }

    @Test
    fun howTo() = shot("16_how_to") { HowToScreen({}, {}) }

    companion object {
        @JvmStatic
        @ParameterizedRobolectricTestRunner.Parameters(name = "{0}")
        fun variants() = ScreenshotVariant.all()
    }
}
