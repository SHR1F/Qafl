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
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.flow.SharingStarted
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.stateIn

/** The app's long-lived objects, made once by [app.qafl.QaflApplication]. */
class AppGraph(
    context: Context,
    val scope: CoroutineScope = CoroutineScope(SupervisorJob() + Dispatchers.Main.immediate),
    val files: VaultFiles = VaultFiles(context),
    val clipboard: SecureClipboard = SecureClipboard(context),
    val biometric: BiometricKeys = BiometricKeys(context),
    val session: VaultSession = VaultSession(context, files, clipboard),
) {
    val settingsStore = SettingsStore(context)
    val settings: StateFlow<AppSettings> =
        settingsStore.settings.stateIn(scope, SharingStarted.Eagerly, AppSettings())
    val autoLock = AutoLock(context, session) { settings.value }
}
