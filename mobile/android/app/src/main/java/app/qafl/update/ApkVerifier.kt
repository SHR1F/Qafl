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
import android.content.pm.PackageInfo
import android.content.pm.PackageManager
import android.content.pm.SigningInfo
import android.os.Build
import java.io.File
import java.security.MessageDigest
import java.util.Locale

/** Verifies an APK's package name, signing certificate, and versionCode against the installed app. */
fun interface ApkPackageVerifier {
    fun verify(apkFile: File): Boolean
}

/**
 * Checks a downloaded APK via [PackageManager.getPackageArchiveInfo] with
 * [PackageManager.GET_SIGNING_CERTIFICATES]:
 * - same package name as the installed app
 * - strictly higher `longVersionCode`
 * - exact same signing certificate SHA-256 digest set as the installed app
 */
class AndroidApkPackageVerifier(private val context: Context) : ApkPackageVerifier {
    override fun verify(apkFile: File): Boolean {
        if (!apkFile.isFile) return false
        val pm = context.packageManager
        val installed = getInstalledPackageInfo(pm, context.packageName) ?: return false
        val archive = getArchivePackageInfo(pm, apkFile.absolutePath) ?: return false
        return verifyPackageMetadata(
            installedPackage = installed.packageName,
            installedVersionCode = installed.longVersionCode,
            installedCertDigests = signingCertSha256Digests(installed.signingInfo),
            archivePackage = archive.packageName,
            archiveVersionCode = archive.longVersionCode,
            archiveCertDigests = signingCertSha256Digests(archive.signingInfo),
        )
    }

    private fun getInstalledPackageInfo(pm: PackageManager, packageName: String): PackageInfo? = try {
        if (Build.VERSION.SDK_INT >= 33) {
            pm.getPackageInfo(packageName, PackageManager.PackageInfoFlags.of(PackageManager.GET_SIGNING_CERTIFICATES.toLong()))
        } else {
            @Suppress("DEPRECATION")
            pm.getPackageInfo(packageName, PackageManager.GET_SIGNING_CERTIFICATES)
        }
    } catch (e: PackageManager.NameNotFoundException) {
        null
    }

    private fun getArchivePackageInfo(pm: PackageManager, apkPath: String): PackageInfo? = try {
        if (Build.VERSION.SDK_INT >= 33) {
            pm.getPackageArchiveInfo(apkPath, PackageManager.PackageInfoFlags.of(PackageManager.GET_SIGNING_CERTIFICATES.toLong()))
        } else {
            @Suppress("DEPRECATION")
            pm.getPackageArchiveInfo(apkPath, PackageManager.GET_SIGNING_CERTIFICATES)
        }
    } catch (e: Exception) {
        null
    }

    companion object {
        fun signingCertSha256Digests(signingInfo: SigningInfo?): Set<String> {
            val signers = signingInfo?.apkContentsSigners ?: return emptySet()
            if (signers.isEmpty()) return emptySet()
            val out = HashSet<String>(signers.size)
            for (sig in signers) {
                val bytes = sig.toByteArray()
                if (bytes.isEmpty()) return emptySet()
                val hash = MessageDigest.getInstance("SHA-256").digest(bytes)
                out += hash.joinToString("") { "%02x".format(Locale.ROOT, it) }
            }
            return out
        }

        fun verifyPackageMetadata(
            installedPackage: String,
            installedVersionCode: Long,
            installedCertDigests: Set<String>,
            archivePackage: String?,
            archiveVersionCode: Long,
            archiveCertDigests: Set<String>,
        ): Boolean {
            if (archivePackage.isNullOrEmpty() || archivePackage != installedPackage) return false
            if (archiveVersionCode <= installedVersionCode) return false
            if (installedCertDigests.isEmpty() || archiveCertDigests.isEmpty()) return false
            return installedCertDigests == archiveCertDigests
        }
    }
}
