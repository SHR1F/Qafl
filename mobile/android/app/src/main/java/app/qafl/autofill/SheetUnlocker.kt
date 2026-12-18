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

package app.qafl.autofill

import androidx.biometric.BiometricManager.Authenticators.BIOMETRIC_STRONG
import androidx.biometric.BiometricManager.Authenticators.DEVICE_CREDENTIAL
import androidx.biometric.BiometricPrompt
import androidx.core.content.ContextCompat
import androidx.fragment.app.FragmentActivity
import androidx.lifecycle.lifecycleScope
import app.qafl.QaflApplication
import app.qafl.R
import app.qafl.data.UnlockResult
import app.qafl.data.VaultRef
import app.qafl.data.errorMessage
import kotlinx.coroutines.launch

/**
 * Unlocking from a sheet over another app (the passkey and save sheets): the fingerprint
 * key when it is set up, or the master password. [onState] reports work and errors.
 */
class SheetUnlocker(
    private val activity: FragmentActivity,
    private val onUnlocked: (() -> Unit)? = null,
    private val onState: (working: Boolean, error: String?) -> Unit,
) {
    private val graph get() = (activity.application as QaflApplication).graph
    private var working = false

    fun biometricReady(ref: VaultRef): Boolean {
        val s = graph.settings.value
        val bio = graph.biometric
        return s.biometric && bio.available() && bio.hasKey(ref.uri) && !bio.passwordDue(ref.uri, s.passwordEveryDays)
    }

    fun password(ref: VaultRef, password: ByteArray) {
        if (working) {
            password.fill(0)
            return
        }
        working = true
        onState(true, null)
        activity.lifecycleScope.launch {
            try {
                val result = graph.session.unlockWithPassword(ref, password, null)
                val error = result.errorMessage(activity, ref.usesKeyFile)
                if (error == null) {
                    graph.biometric.notePasswordUnlock(ref.uri)
                    onUnlocked?.invoke()
                    onState(false, null)
                } else {
                    onState(false, error)
                }
            } finally {
                working = false
            }
        }
    }

    fun biometric(ref: VaultRef, title: String, auto: Boolean = false) {
        if (working || !biometricReady(ref)) return
        val cipher = graph.biometric.decryptCipher(ref.uri)
        if (cipher == null) {
            if (!auto) {
                onState(false, activity.getString(R.string.error_biometric_changed))
            }
            return
        }
        val info = BiometricPrompt.PromptInfo.Builder()
            .setTitle(title)
            .setSubtitle(activity.getString(R.string.biometric_unlock_sub))
            .setNegativeButtonText(activity.getString(R.string.biometric_use_password))
            .setAllowedAuthenticators(BIOMETRIC_STRONG)
            .setConfirmationRequired(false)
            .build()
        BiometricPrompt(
            activity,
            ContextCompat.getMainExecutor(activity),
            object : BiometricPrompt.AuthenticationCallback() {
                override fun onAuthenticationSucceeded(result: BiometricPrompt.AuthenticationResult) {
                    if (working) return
                    val approved = result.cryptoObject?.cipher ?: return
                    working = true
                    val raw = try {
                        graph.biometric.load(ref.uri, approved)
                    } catch (e: Exception) {
                        working = false
                        graph.biometric.delete(ref.uri)
                        onState(false, activity.getString(R.string.error_biometric_changed))
                        return
                    }
                    activity.lifecycleScope.launch {
                        try {
                            onState(true, null)
                            val unlockResult = graph.session.unlockWithRawKey(ref, raw)
                            if (unlockResult is UnlockResult.WrongKey) {
                                graph.biometric.delete(ref.uri)
                            }
                            val error = unlockResult.errorMessage(activity, ref.usesKeyFile)
                            if (error == null) onUnlocked?.invoke()
                            onState(false, error)
                        } finally {
                            working = false
                        }
                    }
                }
            },
        ).authenticate(info, BiometricPrompt.CryptoObject(cipher))
    }

    /**
     * Confirm it is the phone's owner (fingerprint, face or screen lock) before a passkey
     * is used: a passkey response says the user was verified.
     */
    fun verifyUser(title: String, subtitle: String, onVerified: () -> Unit, onCancel: () -> Unit) {
        val info = BiometricPrompt.PromptInfo.Builder()
            .setTitle(title)
            .setSubtitle(subtitle)
            .setAllowedAuthenticators(BIOMETRIC_STRONG or DEVICE_CREDENTIAL)
            .setConfirmationRequired(false)
            .build()
        BiometricPrompt(
            activity,
            ContextCompat.getMainExecutor(activity),
            object : BiometricPrompt.AuthenticationCallback() {
                override fun onAuthenticationSucceeded(result: BiometricPrompt.AuthenticationResult) = onVerified()
                override fun onAuthenticationError(errorCode: Int, errString: CharSequence) = onCancel()
            },
        ).authenticate(info)
    }
}
