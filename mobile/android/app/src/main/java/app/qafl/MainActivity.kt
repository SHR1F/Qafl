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

package app.qafl

import android.app.Activity
import android.content.ActivityNotFoundException
import android.content.ContentResolver
import android.content.Context
import android.content.Intent
import android.graphics.Color
import android.net.Uri
import android.os.Bundle
import android.provider.DocumentsContract
import android.provider.Settings
import android.view.WindowManager
import androidx.activity.SystemBarStyle
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.activity.result.contract.ActivityResultContract
import androidx.activity.result.contract.ActivityResultContracts
import androidx.biometric.BiometricManager.Authenticators.BIOMETRIC_STRONG
import androidx.biometric.BiometricPrompt
import androidx.compose.foundation.isSystemInDarkTheme
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.core.content.ContextCompat
import androidx.fragment.app.FragmentActivity
import app.qafl.ui.AppController
import app.qafl.ui.BiometricPurpose
import app.qafl.ui.Host
import app.qafl.ui.QaflAppUi
import app.qafl.ui.theme.QaflTheme
import app.qafl.ui.theme.ThemeMode
import javax.crypto.Cipher

/**
 * The single activity. A [FragmentActivity] because the biometric prompt needs one.
 * Screenshots and the recent-apps preview are blocked unless the user allows them
 * (MOBILE.md §7).
 */
class MainActivity : FragmentActivity(), Host {
    private lateinit var controller: AppController
    private var relinkingUri: String? = null

    private val openVault = registerForActivityResult(OpenPersistableDocument()) { result ->
        if (result != null) controller.onVaultFilePicked(result.first, result.second)
    }
    private val relinkVault = registerForActivityResult(OpenPersistableDocument()) { result ->
        val oldUri = relinkingUri
        relinkingUri = null
        if (result == null) return@registerForActivityResult
        if (oldUri != null) {
            controller.onVaultRelinked(oldUri, result.first, result.second)
        } else {
            controller.onVaultFilePicked(result.first, result.second)
        }
    }
    private val openKeyFile = registerForActivityResult(ActivityResultContracts.OpenDocument()) { uri ->
        if (uri != null) controller.onKeyFilePicked(uri)
    }
    private val createVault = registerForActivityResult(CreatePersistableDocument()) { result ->
        if (result != null) {
            controller.onCreateFilePicked(result.first, result.second)
        } else {
            controller.onCreateFilePicked(null)
        }
    }
    private val exportVault = registerForActivityResult(ActivityResultContracts.CreateDocument("application/octet-stream")) { uri ->
        controller.onExportPicked(uri)
    }

    override fun attachBaseContext(newBase: android.content.Context) {
        super.attachBaseContext(app.qafl.ui.theme.LatinDigitsContext(newBase))
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        val app = application as QaflApplication
        controller = app.controller
        controller.host = this
        relinkingUri = savedInstanceState?.getString(STATE_RELINKING_URI)
        applySecureFlag(!app.graph.settings.value.allowScreenshots)
        enableEdgeToEdge()
        super.onCreate(savedInstanceState)
        if (savedInstanceState == null) {
            controller.onShortcut(intent?.action)
        }
        controller.maybeAutoCheckForUpdates()
        setContent {
            val settings by app.graph.settings.collectAsState()
            val dark = when (settings.theme) {
                ThemeMode.System -> isSystemInDarkTheme()
                ThemeMode.Light -> false
                ThemeMode.Dark -> true
            }
            LaunchedEffect(settings.allowScreenshots) { applySecureFlag(!settings.allowScreenshots) }
            LaunchedEffect(dark) {
                val bar = if (dark) {
                    SystemBarStyle.dark(Color.TRANSPARENT)
                } else {
                    SystemBarStyle.light(Color.TRANSPARENT, Color.TRANSPARENT)
                }
                enableEdgeToEdge(statusBarStyle = bar, navigationBarStyle = bar)
            }
            QaflTheme(mode = settings.theme, accent = settings.accent) {
                QaflAppUi(controller)
            }
        }
    }

    override fun onResume() {
        super.onResume()
        controller.onResumeForUpdates()
    }

    override fun onNewIntent(intent: android.content.Intent) {
        super.onNewIntent(intent)
        controller.onShortcut(intent.action)
    }

    override fun onSaveInstanceState(outState: Bundle) {
        super.onSaveInstanceState(outState)
        relinkingUri?.let { outState.putString(STATE_RELINKING_URI, it) }
    }

    override fun onDestroy() {
        if (controller.host === this) controller.host = null
        super.onDestroy()
    }

    private fun applySecureFlag(secure: Boolean) {
        if (secure) {
            window.setFlags(WindowManager.LayoutParams.FLAG_SECURE, WindowManager.LayoutParams.FLAG_SECURE)
        } else {
            window.clearFlags(WindowManager.LayoutParams.FLAG_SECURE)
        }
    }

    override fun pickVaultFile() = openVault.launch(null)

    override fun relinkVaultFile(currentUri: String) {
        relinkingUri = currentUri
        val initial = Uri.parse(currentUri).takeIf { it.scheme == ContentResolver.SCHEME_CONTENT }
        relinkVault.launch(initial)
    }

    override fun pickKeyFile() = openKeyFile.launch(arrayOf("*/*"))

    override fun createVaultFile(suggestedName: String) = createVault.launch(suggestedName)

    override fun exportVaultCopy(suggestedName: String) = exportVault.launch(suggestedName)

    override fun openAppLanguageSettings() {
        if (android.os.Build.VERSION.SDK_INT >= 33) {
            try {
                startActivity(Intent(Settings.ACTION_APP_LOCALE_SETTINGS, Uri.fromParts("package", packageName, null)))
            } catch (e: ActivityNotFoundException) {
                // No per-app language page on this device: nothing to open.
            }
        }
    }

    override fun openUnknownAppSourcesSettings() {
        val intent = Intent(Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES, Uri.fromParts("package", packageName, null))
        try {
            startActivity(intent)
        } catch (e: ActivityNotFoundException) {
            controller.toast.show(getString(R.string.update_install_permission_missing))
        }
    }

    override fun launchInstallConfirmation(intent: Intent): Boolean = try {
        startActivity(intent)
        true
    } catch (e: Exception) {
        false
    }

    override fun promptBiometric(cipher: Cipher, purpose: BiometricPurpose, onResult: (Cipher?) -> Unit) {
        val info = BiometricPrompt.PromptInfo.Builder()
            .setTitle(getString(if (purpose == BiometricPurpose.Unlock) R.string.biometric_unlock_title else R.string.biometric_enrol_title))
            .setSubtitle(getString(if (purpose == BiometricPurpose.Unlock) R.string.biometric_unlock_sub else R.string.biometric_enrol_sub))
            .setNegativeButtonText(getString(if (purpose == BiometricPurpose.Unlock) R.string.biometric_use_password else R.string.not_now))
            .setAllowedAuthenticators(BIOMETRIC_STRONG)
            .setConfirmationRequired(false)
            .build()
        val prompt = BiometricPrompt(
            this,
            ContextCompat.getMainExecutor(this),
            object : BiometricPrompt.AuthenticationCallback() {
                override fun onAuthenticationSucceeded(result: BiometricPrompt.AuthenticationResult) {
                    onResult(result.cryptoObject?.cipher)
                }

                override fun onAuthenticationError(errorCode: Int, errString: CharSequence) {
                    onResult(null)
                }
            },
        )
        prompt.authenticate(info, BiometricPrompt.CryptoObject(cipher))
    }

    override fun openUrl(url: String) {
        try {
            startActivity(Intent(Intent.ACTION_VIEW, Uri.parse(url)).addCategory(Intent.CATEGORY_BROWSABLE))
        } catch (e: ActivityNotFoundException) {
            controller.toast.show(getString(R.string.no_browser))
        }
    }

    override fun openAutofillSettings() {
        val intent = Intent(Settings.ACTION_REQUEST_SET_AUTOFILL_SERVICE).setData(Uri.parse("package:$packageName"))
        try {
            startActivity(intent)
        } catch (e: ActivityNotFoundException) {
            controller.toast.show(getString(R.string.autofill_settings_missing))
        }
    }

    override fun openPasskeySettings() {
        // Android 14+: Passwords, passkeys and accounts, where Qafl can be chosen.
        val intent = Intent("android.settings.CREDENTIAL_PROVIDER").setData(Uri.parse("package:$packageName"))
        try {
            startActivity(intent)
        } catch (e: ActivityNotFoundException) {
            try {
                startActivity(Intent(Settings.ACTION_SETTINGS))
            } catch (e2: ActivityNotFoundException) {
                controller.toast.show(getString(R.string.autofill_settings_missing))
            }
        }
    }

    override fun openChromeAutofillSettings() {
        // Chrome 135+ has a page for this, and so have the browsers built on it: with more than one, Android asks which.
        val intent = Intent(Intent.ACTION_APPLICATION_PREFERENCES)
            .addCategory(Intent.CATEGORY_DEFAULT)
            .addCategory(Intent.CATEGORY_APP_BROWSER)
            .addCategory(Intent.CATEGORY_PREFERENCE)
        try {
            startActivity(intent)
        } catch (e: ActivityNotFoundException) {
            controller.toast.show(getString(R.string.settings_chrome_missing))
        }
    }

    private companion object {
        const val STATE_RELINKING_URI = "app.qafl.RELINKING_URI"
    }
}

/**
 * Opens a vault file via SAF, explicitly requesting a persistable read/write URI grant
 * and optionally hinting the previous document URI via [DocumentsContract.EXTRA_INITIAL_URI].
 */
internal class OpenPersistableDocument : ActivityResultContract<Uri?, Pair<Uri, Int>?>() {
    override fun createIntent(context: Context, input: Uri?): Intent =
        Intent(Intent.ACTION_OPEN_DOCUMENT).apply {
            addCategory(Intent.CATEGORY_OPENABLE)
            type = "*/*"
            addFlags(
                Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION or
                    Intent.FLAG_GRANT_READ_URI_PERMISSION or
                    Intent.FLAG_GRANT_WRITE_URI_PERMISSION,
            )
            if (input != null && input.scheme == ContentResolver.SCHEME_CONTENT) {
                putExtra(DocumentsContract.EXTRA_INITIAL_URI, input)
            }
        }

    override fun parseResult(resultCode: Int, intent: Intent?): Pair<Uri, Int>? {
        if (resultCode != Activity.RESULT_OK || intent == null) return null
        val uri = intent.data ?: return null
        return uri to intent.flags
    }
}

/** Creates a new vault file via SAF, requesting a persistable read/write URI grant. */
internal class CreatePersistableDocument : ActivityResultContract<String, Pair<Uri, Int>?>() {
    override fun createIntent(context: Context, input: String): Intent =
        Intent(Intent.ACTION_CREATE_DOCUMENT).apply {
            addCategory(Intent.CATEGORY_OPENABLE)
            type = "application/octet-stream"
            putExtra(Intent.EXTRA_TITLE, input)
            addFlags(
                Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION or
                    Intent.FLAG_GRANT_READ_URI_PERMISSION or
                    Intent.FLAG_GRANT_WRITE_URI_PERMISSION,
            )
        }

    override fun parseResult(resultCode: Int, intent: Intent?): Pair<Uri, Int>? {
        if (resultCode != Activity.RESULT_OK || intent == null) return null
        val uri = intent.data ?: return null
        return uri to intent.flags
    }
}
