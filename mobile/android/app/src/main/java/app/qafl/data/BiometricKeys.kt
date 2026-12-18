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
import android.content.pm.PackageManager
import android.os.Build
import android.security.keystore.KeyGenParameterSpec
import android.security.keystore.KeyPermanentlyInvalidatedException
import android.security.keystore.KeyProperties
import android.security.keystore.StrongBoxUnavailableException
import androidx.biometric.BiometricManager
import androidx.biometric.BiometricManager.Authenticators.BIOMETRIC_STRONG
import java.io.File
import java.io.IOException
import java.security.GeneralSecurityException
import java.security.KeyStore
import java.security.MessageDigest
import java.security.ProviderException
import javax.crypto.Cipher
import javax.crypto.KeyGenerator
import javax.crypto.SecretKey
import javax.crypto.spec.GCMParameterSpec

/**
 * Biometric unlock (MOBILE.md §7): an AES-256-GCM Keystore key that needs a strong
 * (Class 3) biometric for every use, in StrongBox where the phone has one, and is
 * invalidated when a new fingerprint or face is enrolled. It wraps the vault's composite
 * key (before key derivation), so the key file and the KDF still apply. Wrapped keys live
 * in no-backup storage; turning biometrics off deletes them and their Keystore keys.
 */
class BiometricKeys(private val context: Context) {
    private val dir = File(context.noBackupFilesDir, "biometric").apply { mkdirs() }
    /** Opened on first use; null where there is no Android Keystore (JVM tests). */
    private val keyStore: KeyStore? by lazy {
        runCatching { KeyStore.getInstance(ANDROID_KEYSTORE).apply { load(null) } }.getOrNull()
    }
    private val times = context.getSharedPreferences("password_unlocks", Context.MODE_PRIVATE)
    private val aliases = context.getSharedPreferences("biometric_aliases", Context.MODE_PRIVATE)

    fun available(): Boolean =
        BiometricManager.from(context).canAuthenticate(BIOMETRIC_STRONG) == BiometricManager.BIOMETRIC_SUCCESS

    fun hasKey(vaultUri: String): Boolean =
        file(vaultUri).exists() && keyStore?.containsAlias(alias(vaultUri)) == true

    /**
     * Keeps an existing vault's Keystore key, wrapped key file and password-unlock
     * schedule when its SAF document URI changes (for example after relinking from Drive).
     */
    fun rebind(oldUri: String, newUri: String) {
        if (oldUri == newUri) return
        val oldAlias = alias(oldUri)
        val newAlias = alias(newUri)
        val oldHasStored = file(oldUri).exists() || keyStore?.containsAlias(oldAlias) == true
        val oldHasTime = times.contains(oldAlias)
        if (!oldHasStored && !oldHasTime) return
        if (oldHasStored && newAlias != oldAlias) {
            File(dir, newAlias).delete()
            runCatching { keyStore?.deleteEntry(newAlias) }
        }
        aliases.edit()
            .putString(newUri, oldAlias)
            .remove(oldUri)
            .apply()
    }

    internal fun resolvedAlias(vaultUri: String): String = alias(vaultUri)

    /** Records an unlock with the master password (the "every N days" rule). */
    fun notePasswordUnlock(vaultUri: String, nowMillis: Long = System.currentTimeMillis()) {
        times.edit().putLong(alias(vaultUri), nowMillis).apply()
    }

    /** True when the master password is due again (it has been [days] days or more). */
    fun passwordDue(vaultUri: String, days: Int, nowMillis: Long = System.currentTimeMillis()): Boolean {
        val last = times.getLong(alias(vaultUri), 0L)
        return last == 0L || nowMillis - last >= days * DAY_MILLIS
    }

    /** A cipher to wrap a new key; the biometric prompt must approve it. Null if the key is unusable. */
    fun encryptCipher(vaultUri: String): Cipher? {
        val store = keyStore ?: return null
        fun initCipher(recreate: Boolean): Cipher {
            val a = alias(vaultUri)
            val key = if (recreate) {
                createKey(a)
            } else {
                store.getKey(a, null) as SecretKey? ?: createKey(a)
            }
            return Cipher.getInstance(TRANSFORMATION).apply { init(Cipher.ENCRYPT_MODE, key) }
        }
        return try {
            initCipher(recreate = false)
        } catch (e: KeyPermanentlyInvalidatedException) {
            // Biometric enrolment changed: replace the invalidated Keystore entry once.
            delete(vaultUri)
            try {
                initCipher(recreate = true)
            } catch (e2: Exception) {
                delete(vaultUri)
                null
            }
        } catch (e: GeneralSecurityException) {
            delete(vaultUri)
            null
        } catch (e: ProviderException) {
            delete(vaultUri)
            null
        }
    }

    /** A cipher to unwrap the stored key; null when there is none or enrolment changed. */
    fun decryptCipher(vaultUri: String): Cipher? {
        val stored = file(vaultUri)
        if (!stored.exists()) return null
        val bytes = stored.readBytes()
        if (bytes.size <= IV_BYTES) return null
        return try {
            val key = keyStore?.getKey(alias(vaultUri), null) as SecretKey? ?: return null
            Cipher.getInstance(TRANSFORMATION).apply {
                init(Cipher.DECRYPT_MODE, key, GCMParameterSpec(128, bytes.copyOfRange(0, IV_BYTES)))
            }
        } catch (e: KeyPermanentlyInvalidatedException) {
            // A new fingerprint or face was enrolled: the master password is needed again.
            delete(vaultUri)
            null
        } catch (e: GeneralSecurityException) {
            delete(vaultUri)
            null
        } catch (e: ProviderException) {
            delete(vaultUri)
            null
        }
    }

    /** Wraps [rawKey] with an approved cipher and wipes it. */
    fun store(vaultUri: String, approved: Cipher, rawKey: ByteArray) {
        try {
            val sealed = approved.doFinal(rawKey)
            val out = approved.iv + sealed
            val target = file(vaultUri)
            val tmp = File(dir, target.name + ".tmp")
            tmp.writeBytes(out)
            if (!tmp.renameTo(target)) {
                target.delete()
                if (!tmp.renameTo(target)) {
                    tmp.delete()
                    throw IOException("Couldn't store wrapped biometric key")
                }
            }
        } finally {
            rawKey.fill(0)
        }
    }

    /** Unwraps the raw key with an approved cipher. The caller wipes the result. */
    fun load(vaultUri: String, approved: Cipher): ByteArray {
        val bytes = file(vaultUri).readBytes()
        return approved.doFinal(bytes, IV_BYTES, bytes.size - IV_BYTES)
    }

    fun delete(vaultUri: String) {
        val a = alias(vaultUri)
        File(dir, a).delete()
        runCatching { keyStore?.deleteEntry(a) }
        aliases.edit().remove(vaultUri).apply()
    }

    fun deleteAll() {
        dir.listFiles()?.forEach { it.delete() }
        aliases.edit().clear().apply()
        val store = keyStore ?: return
        for (alias in store.aliases().toList()) {
            if (alias.startsWith(ALIAS_PREFIX)) runCatching { store.deleteEntry(alias) }
        }
    }

    private fun createKey(alias: String): SecretKey {
        val strongBox = Build.VERSION.SDK_INT >= 28 &&
            context.packageManager.hasSystemFeature(PackageManager.FEATURE_STRONGBOX_KEYSTORE)
        return try {
            generate(alias, strongBox)
        } catch (e: StrongBoxUnavailableException) {
            generate(alias, false)
        } catch (e: ProviderException) {
            if (strongBox) generate(alias, false) else throw e
        }
    }

    @Suppress("DEPRECATION")
    private fun generate(alias: String, strongBox: Boolean): SecretKey {
        val spec = KeyGenParameterSpec.Builder(alias, KeyProperties.PURPOSE_ENCRYPT or KeyProperties.PURPOSE_DECRYPT)
            .setBlockModes(KeyProperties.BLOCK_MODE_GCM)
            .setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE)
            .setKeySize(256)
            .setUserAuthenticationRequired(true)
            .setInvalidatedByBiometricEnrollment(true)
            .setIsStrongBoxBacked(strongBox)
            .apply {
                if (Build.VERSION.SDK_INT >= 30) {
                    setUserAuthenticationParameters(0, KeyProperties.AUTH_BIOMETRIC_STRONG)
                } else {
                    // -1: every use needs a biometric (Android 9 and 10).
                    setUserAuthenticationValidityDurationSeconds(-1)
                }
            }
            .build()
        return KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES, ANDROID_KEYSTORE).run {
            init(spec)
            generateKey()
        }
    }

    private fun file(vaultUri: String) = File(dir, alias(vaultUri))

    private fun alias(vaultUri: String): String {
        aliases.getString(vaultUri, null)?.let { return it }
        val digest = MessageDigest.getInstance("SHA-256").digest(vaultUri.toByteArray())
        return ALIAS_PREFIX + digest.take(16).joinToString("") { "%02x".format(it) }
    }

    companion object {
        private const val ANDROID_KEYSTORE = "AndroidKeyStore"
        private const val TRANSFORMATION = "AES/GCM/NoPadding"
        private const val ALIAS_PREFIX = "qafl-biometric-"
        private const val IV_BYTES = 12
        private const val DAY_MILLIS = 24L * 60 * 60 * 1000
    }
}
