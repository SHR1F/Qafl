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
import app.qafl.BuildConfig
import app.qafl.update.AndroidApkInstaller
import app.qafl.update.AndroidApkPackageVerifier
import app.qafl.update.HttpsUpdateClient
import app.qafl.update.SharedPrefsUpdatePrefs
import app.qafl.update.UpdateController
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.SharingStarted
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.first
import kotlinx.coroutines.flow.onEach
import kotlinx.coroutines.flow.stateIn

/** The app's long-lived objects, made once by [app.qafl.QaflApplication]. */
class AppGraph(
    context: Context,
    val scope: CoroutineScope = CoroutineScope(SupervisorJob() + Dispatchers.Main.immediate),
    val files: VaultFiles = VaultFiles(context),
    val clipboard: SecureClipboard = SecureClipboard(context),
    val biometric: BiometricKeys = BiometricKeys(context),
    val session: VaultSession = VaultSession(context, files, clipboard),
    val updater: UpdateController = UpdateController(
        cacheDir = context.cacheDir,
        currentVersion = BuildConfig.VERSION_NAME,
        scope = scope,
        http = HttpsUpdateClient(BuildConfig.VERSION_NAME),
        prefs = SharedPrefsUpdatePrefs(context),
        packageVerifier = AndroidApkPackageVerifier(context),
        installer = AndroidApkInstaller(context),
    ),
) {
    val settingsStore = SettingsStore(context)
    private val _settingsLoaded = MutableStateFlow(false)
    val settingsLoaded: StateFlow<Boolean> = _settingsLoaded.asStateFlow()
    val settings: StateFlow<AppSettings> =
        settingsStore.settings
            .onEach { _settingsLoaded.value = true }
            .stateIn(scope, SharingStarted.Eagerly, AppSettings())
    val autoLock = AutoLock(context, session) { settings.value }

    /** Returns the current settings, waiting for DataStore's initial read if needed. */
    suspend fun awaitSettings(): AppSettings =
        if (_settingsLoaded.value) settings.value else settingsStore.settings.first()
}
