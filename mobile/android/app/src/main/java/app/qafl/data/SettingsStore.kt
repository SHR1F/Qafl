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

package app.qafl.data

import android.content.Context
import androidx.datastore.core.DataStore
import androidx.datastore.preferences.core.Preferences
import androidx.datastore.preferences.core.booleanPreferencesKey
import androidx.datastore.preferences.core.edit
import androidx.datastore.preferences.core.intPreferencesKey
import androidx.datastore.preferences.core.stringPreferencesKey
import androidx.datastore.preferences.preferencesDataStore
import app.qafl.ui.theme.QaflAccent
import app.qafl.ui.theme.ThemeMode
import kotlinx.coroutines.flow.Flow
import kotlinx.coroutines.flow.map

/** Every setting of the Settings tab (MOBILE.md §5.7), with the design's defaults. */
data class AppSettings(
    val biometric: Boolean = true,
    val passwordEveryDays: Int = 14,
    val lockOnScreenOff: Boolean = true,
    val autoLockMinutes: Int = 2,
    val clipboardSeconds: Int = 30,
    val theme: ThemeMode = ThemeMode.System,
    val accent: QaflAccent = QaflAccent.Teal,
    val allowScreenshots: Boolean = false,
    val keyboardOnVault: Boolean = false,
    val inlineSuggestions: Boolean = true,
    val autofillInBrowsers: Boolean = true,
    /** Offer "Save to Qafl" after a sign-in with a new password (Android's save prompt). */
    val offerToSave: Boolean = true,
    /** Copy an item's one-time code when it is filled, for the next screen of the sign-in. */
    val copyCodeAfterFill: Boolean = true,
    /** The Vault tab's top sections, in order; a leading minus hides one (see VaultLayout). */
    val vaultSections: String = "",
    /** The Vault tab's folded top sections. */
    val vaultCollapsed: String = "",
    /** The Vault tab's list order: a VaultSort name. */
    val vaultSort: String = "Name",
    /** The letter has been written on the door of the first screen; it is written once per phone. */
    val doorWritten: Boolean = false,
) {
    companion object {
        val PASSWORD_EVERY_DAYS = listOf(7, 14, 30)
        val AUTO_LOCK_MINUTES = listOf(1, 2, 5, 15)
        val CLIPBOARD_SECONDS = listOf(10, 30, 60, 90)
    }
}

private val Context.settingsStore: DataStore<Preferences> by preferencesDataStore(name = "settings")

/** Settings kept in app-private storage (excluded from backups by the manifest rules). */
class SettingsStore(private val context: Context) {
    private object Keys {
        val biometric = booleanPreferencesKey("biometric")
        val passwordEveryDays = intPreferencesKey("password_every_days")
        val lockOnScreenOff = booleanPreferencesKey("lock_on_screen_off")
        val autoLockMinutes = intPreferencesKey("auto_lock_minutes")
        val clipboardSeconds = intPreferencesKey("clipboard_seconds")
        val theme = stringPreferencesKey("theme")
        val accent = stringPreferencesKey("accent")
        val allowScreenshots = booleanPreferencesKey("allow_screenshots")
        val keyboardOnVault = booleanPreferencesKey("keyboard_on_vault")
        val inlineSuggestions = booleanPreferencesKey("inline_suggestions")
        val autofillInBrowsers = booleanPreferencesKey("autofill_in_browsers")
        val offerToSave = booleanPreferencesKey("offer_to_save")
        val copyCodeAfterFill = booleanPreferencesKey("copy_code_after_fill")
        val vaultSections = stringPreferencesKey("vault_sections")
        val vaultCollapsed = stringPreferencesKey("vault_collapsed")
        val vaultSort = stringPreferencesKey("vault_sort")
        val doorWritten = booleanPreferencesKey("door_written")
    }

    val settings: Flow<AppSettings> = context.settingsStore.data.map(::read)

    private fun read(p: Preferences): AppSettings {
        val d = AppSettings()
        return AppSettings(
            biometric = p[Keys.biometric] ?: d.biometric,
            passwordEveryDays = p[Keys.passwordEveryDays] ?: d.passwordEveryDays,
            lockOnScreenOff = p[Keys.lockOnScreenOff] ?: d.lockOnScreenOff,
            autoLockMinutes = p[Keys.autoLockMinutes] ?: d.autoLockMinutes,
            clipboardSeconds = p[Keys.clipboardSeconds] ?: d.clipboardSeconds,
            theme = p[Keys.theme]?.let { v -> ThemeMode.entries.firstOrNull { it.name == v } } ?: d.theme,
            accent = p[Keys.accent]?.let { v -> QaflAccent.entries.firstOrNull { it.name == v } } ?: d.accent,
            allowScreenshots = p[Keys.allowScreenshots] ?: d.allowScreenshots,
            keyboardOnVault = p[Keys.keyboardOnVault] ?: d.keyboardOnVault,
            inlineSuggestions = p[Keys.inlineSuggestions] ?: d.inlineSuggestions,
            autofillInBrowsers = p[Keys.autofillInBrowsers] ?: d.autofillInBrowsers,
            offerToSave = p[Keys.offerToSave] ?: d.offerToSave,
            copyCodeAfterFill = p[Keys.copyCodeAfterFill] ?: d.copyCodeAfterFill,
            vaultSections = p[Keys.vaultSections] ?: d.vaultSections,
            vaultCollapsed = p[Keys.vaultCollapsed] ?: d.vaultCollapsed,
            vaultSort = p[Keys.vaultSort] ?: d.vaultSort,
            doorWritten = p[Keys.doorWritten] ?: d.doorWritten,
        )
    }

    suspend fun update(change: (AppSettings) -> AppSettings) {
        context.settingsStore.edit { p ->
            val current = read(p)
            val next = change(current)
            p[Keys.biometric] = next.biometric
            p[Keys.passwordEveryDays] = next.passwordEveryDays
            p[Keys.lockOnScreenOff] = next.lockOnScreenOff
            p[Keys.autoLockMinutes] = next.autoLockMinutes
            p[Keys.clipboardSeconds] = next.clipboardSeconds
            p[Keys.theme] = next.theme.name
            p[Keys.accent] = next.accent.name
            p[Keys.allowScreenshots] = next.allowScreenshots
            p[Keys.keyboardOnVault] = next.keyboardOnVault
            p[Keys.inlineSuggestions] = next.inlineSuggestions
            p[Keys.autofillInBrowsers] = next.autofillInBrowsers
            p[Keys.offerToSave] = next.offerToSave
            p[Keys.copyCodeAfterFill] = next.copyCodeAfterFill
            p[Keys.vaultSections] = next.vaultSections
            p[Keys.vaultCollapsed] = next.vaultCollapsed
            p[Keys.vaultSort] = next.vaultSort
            p[Keys.doorWritten] = next.doorWritten
        }
    }
}
