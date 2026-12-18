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

import java.io.File
import java.net.URI
import java.net.URL
import java.security.MessageDigest
import java.util.Base64
import java.util.Locale
import org.json.JSONException
import org.json.JSONObject

/**
 * Pure verification, version comparison, host allowlisting, and release metadata parsing
 * for the Android in-app updater.
 */
data class SemVer(
    val major: Int,
    val minor: Int,
    val patch: Int,
    val prerelease: String = "",
) : Comparable<SemVer> {
    override fun compareTo(other: SemVer): Int {
        if (major != other.major) return major.compareTo(other.major)
        if (minor != other.minor) return minor.compareTo(other.minor)
        if (patch != other.patch) return patch.compareTo(other.patch)
        return comparePrerelease(prerelease, other.prerelease)
    }

    companion object {
        private val VERSION_RE = Regex("""^(\d+)\.(\d+)(?:\.(\d+))?(?:-([0-9A-Za-z.-]+))?$""")

        fun parse(raw: String): SemVer? {
            var trimmed = raw.trim()
            if (trimmed.startsWith('v') || trimmed.startsWith('V')) {
                trimmed = trimmed.substring(1)
            }
            val plusIdx = trimmed.indexOf('+')
            if (plusIdx >= 0) trimmed = trimmed.substring(0, plusIdx)
            val match = VERSION_RE.matchEntire(trimmed) ?: return null
            val major = match.groupValues[1].toIntOrNull() ?: return null
            val minor = match.groupValues[2].toIntOrNull() ?: return null
            val patchStr = match.groupValues[3]
            val patch = if (patchStr.isEmpty()) 0 else patchStr.toIntOrNull() ?: return null
            val pre = match.groupValues[4]
            if (pre.isNotEmpty()) {
                val parts = pre.split('.')
                if (parts.any { it.isEmpty() }) return null
            }
            return SemVer(major, minor, patch, pre)
        }

        private fun comparePrerelease(a: String, b: String): Int {
            if (a == b) return 0
            if (a.isEmpty()) return 1 // Final release sorts after any prerelease.
            if (b.isEmpty()) return -1
            val aParts = a.split('.')
            val bParts = b.split('.')
            val count = minOf(aParts.size, bParts.size)
            for (i in 0 until count) {
                val pa = aParts[i]
                val pb = bParts[i]
                if (pa == pb) continue
                val aNum = pa.all { it.isDigit() }
                val bNum = pb.all { it.isDigit() }
                return when {
                    aNum && bNum -> compareUnsignedDecimal(pa, pb)
                    aNum -> -1 // Numeric identifiers have lower precedence than non-numeric.
                    bNum -> 1
                    else -> pa.compareTo(pb)
                }
            }
            return aParts.size.compareTo(bParts.size)
        }

        private fun compareUnsignedDecimal(a: String, b: String): Int {
            val na = a.trimStart('0').ifEmpty { "0" }
            val nb = b.trimStart('0').ifEmpty { "0" }
            if (na.length != nb.length) return na.length.compareTo(nb.length)
            return na.compareTo(nb)
        }
    }
}

/** True when both strings parse as valid semantic versions and [candidateVersion] > [currentVersion]. */
fun isNewerVersion(currentVersion: String, candidateVersion: String): Boolean {
    val cur = SemVer.parse(currentVersion) ?: return false
    val cand = SemVer.parse(candidateVersion) ?: return false
    return cur < cand
}

/** Allowed hosts and URLs for Qafl's update checks and downloads. */
object UpdateUrls {
    const val LATEST_RELEASE_URL = "https://api.github.com/repos/SHR1F/Qafl/releases/latest"
    const val RELEASES_PAGE_URL = "https://github.com/SHR1F/Qafl/releases"

    private const val API_HOST = "api.github.com"
    private val DOWNLOAD_HOSTS = setOf(
        "github.com",
        "objects.githubusercontent.com",
        "release-assets.githubusercontent.com",
    )

    /**
     * Validates that [url] is strict HTTPS (no userInfo, default/443 port only) targeting
     * only GitHub's release API (when [allowApiHost] is true) or GitHub's asset download hosts.
     */
    fun isAllowedUrl(url: String, allowApiHost: Boolean = false): Boolean {
        val trimmed = url.trim()
        if (trimmed.isEmpty() || trimmed.any { it.isISOControl() || it.isWhitespace() || it == '\\' }) {
            return false
        }
        val uri = try {
            URI(trimmed)
        } catch (e: Exception) {
            return false
        }
        if (!uri.isAbsolute) return false
        if (!uri.scheme.equals("https", ignoreCase = true)) return false
        if (uri.rawUserInfo != null) return false
        if (uri.port != -1 && uri.port != 443) return false
        val host = uri.host?.lowercase(Locale.ROOT) ?: return false
        // Verify java.net.URL agrees on scheme, host, port, and userInfo to prevent parser-differential SSRF.
        val parsedUrl = try {
            URL(trimmed)
        } catch (e: Exception) {
            return false
        }
        if (!parsedUrl.protocol.equals("https", ignoreCase = true)) return false
        if (!parsedUrl.userInfo.isNullOrEmpty()) return false
        if (parsedUrl.port != -1 && parsedUrl.port != 443) return false
        if (!parsedUrl.host.equals(host, ignoreCase = true)) return false
        if (allowApiHost && host == API_HOST) return true
        return host in DOWNLOAD_HOSTS
    }

    /** True only for HTTPS release pages on github.com under SHR1F/Qafl/releases. */
    fun isAllowedReleasePageUrl(url: String): Boolean {
        if (!isAllowedUrl(url, allowApiHost = false)) return false
        val uri = try {
            URI(url.trim())
        } catch (e: Exception) {
            return false
        }
        val host = uri.host?.lowercase(Locale.ROOT) ?: return false
        val path = uri.rawPath.orEmpty()
        return host == "github.com" && (path == "/SHR1F/Qafl/releases" || path.startsWith("/SHR1F/Qafl/releases/"))
    }
}

/** Parsed metadata for a published, non-draft, non-prerelease GitHub release of Qafl. */
data class ReleaseInfo(
    val tagName: String,
    val version: String,
    val htmlUrl: String,
    val apkName: String,
    val apkUrl: String,
    val apkSizeBytes: Long,
    val checksumsUrl: String,
    val checksumsSigUrl: String,
)

/** Strips unsafe path components from a filename; returns empty string when invalid. */
fun sanitizeAssetFileName(raw: String): String {
    val trimmed = raw.trim()
    if (trimmed.isEmpty()) return ""
    if (trimmed.contains('/') || trimmed.contains('\\') || trimmed.contains('\u0000')) return ""
    if (trimmed == "." || trimmed == ".." || trimmed.contains("..")) return ""
    return trimmed
}

/**
 * Parses the JSON body of `GET /repos/SHR1F/Qafl/releases/latest`.
 * Returns null if the release is a draft, a prerelease, has an invalid tag, or is missing
 * `Qafl-Android-<ver>.apk`, `SHA256SUMS.txt`, or `SHA256SUMS.txt.sig` on allowed HTTPS hosts.
 */
fun parseLatestReleaseJson(jsonBytes: ByteArray): ReleaseInfo? {
    val obj = try {
        JSONObject(jsonBytes.decodeToString())
    } catch (e: JSONException) {
        return null
    }
    if (obj.optBoolean("draft", false)) return null
    if (obj.optBoolean("prerelease", false)) return null

    val tagName = obj.optString("tag_name", "").trim()
    val parsed = SemVer.parse(tagName) ?: return null
    if (parsed.prerelease.isNotEmpty()) return null

    val version = if (tagName.startsWith('v', ignoreCase = true)) tagName.substring(1) else tagName
    val expectedApkName = "Qafl-Android-$version.apk"
    val rawHtmlUrl = obj.optString("html_url", "").trim()
    val htmlUrl = if (UpdateUrls.isAllowedReleasePageUrl(rawHtmlUrl)) rawHtmlUrl else UpdateUrls.RELEASES_PAGE_URL

    val assets = obj.optJSONArray("assets") ?: return null
    var apkName: String? = null
    var apkUrl: String? = null
    var apkSize = -1L
    var sumsUrl: String? = null
    var sumsSigUrl: String? = null

    for (i in 0 until assets.length()) {
        val asset = assets.optJSONObject(i) ?: continue
        val name = sanitizeAssetFileName(asset.optString("name", ""))
        val url = asset.optString("browser_download_url", "").trim()
        if (name.isEmpty() || !UpdateUrls.isAllowedUrl(url, allowApiHost = false)) continue
        when {
            name.equals(expectedApkName, ignoreCase = true) -> {
                apkName = name
                apkUrl = url
                apkSize = asset.optLong("size", -1L)
            }
            name.equals("SHA256SUMS.txt", ignoreCase = true) -> sumsUrl = url
            name.equals("SHA256SUMS.txt.sig", ignoreCase = true) -> sumsSigUrl = url
        }
    }

    if (apkName == null || apkUrl == null || sumsUrl == null || sumsSigUrl == null) return null
    return ReleaseInfo(
        tagName = tagName,
        version = version,
        htmlUrl = htmlUrl,
        apkName = apkName,
        apkUrl = apkUrl,
        apkSizeBytes = apkSize,
        checksumsUrl = sumsUrl,
        checksumsSigUrl = sumsSigUrl,
    )
}

private val SHA256_LINE_RE = Regex("""^\s*([0-9A-Fa-f]{64})\s+\*?(.+?)\s*$""")

/**
 * Parses `SHA256SUMS.txt` into a map of sanitized filename -> lowercase 64-char hex digest.
 * Ignores blank lines, comments (`#`), and unsafe paths; rejects conflicting duplicate filenames.
 */
fun parseSha256Sums(data: ByteArray): Map<String, String> {
    val sums = LinkedHashMap<String, String>()
    val conflicted = HashSet<String>()
    val text = data.decodeToString().removePrefix("\uFEFF")
    for (rawLine in text.lineSequence()) {
        val line = rawLine.trim()
        if (line.isEmpty() || line.startsWith('#')) continue
        val match = SHA256_LINE_RE.matchEntire(line) ?: continue
        val digest = match.groupValues[1].lowercase(Locale.ROOT)
        var name = match.groupValues[2].trim()
        if (name.startsWith("./")) name = name.substring(2)
        name = sanitizeAssetFileName(name)
        if (name.isEmpty()) continue
        val previous = sums[name]
        if (previous != null && previous != digest) {
            conflicted += name
            sums.remove(name)
        } else if (name !in conflicted) {
            sums[name] = digest
        }
    }
    return sums
}

/** Decodes the ASCII base64 content of `SHA256SUMS.txt.sig` into a raw 64-byte Ed25519 signature. */
fun decodeBase64Signature(sigTextBytes: ByteArray): ByteArray? {
    val text = sigTextBytes.decodeToString().trim()
    if (text.isEmpty()) return null
    val decoded = try {
        Base64.getDecoder().decode(text)
    } catch (e: IllegalArgumentException) {
        return null
    }
    return decoded.takeIf { it.size == 64 }
}

/** Ed25519 signature verification abstraction (implemented by the Rust core via UniFFI). */
fun interface Ed25519Verifier {
    fun verify(publicKey: ByteArray, message: ByteArray, signature: ByteArray): Boolean
}

/** Verifies Ed25519 signatures using `ed25519-dalek` (`verify_strict`) in `qafl-core`. */
object CoreEd25519Verifier : Ed25519Verifier {
    override fun verify(publicKey: ByteArray, message: ByteArray, signature: ByteArray): Boolean =
        app.qafl.core.verifyEd25519(publicKey, message, signature)
}

/**
 * Verifies that [sigTextBytes] is a valid base64 Ed25519 signature over the exact bytes of
 * [sumsBytes] under [publicKey].
 */
fun verifySignedChecksums(
    sumsBytes: ByteArray,
    sigTextBytes: ByteArray,
    publicKey: ByteArray = ReleaseKey.PUBLIC_KEY,
    verifier: Ed25519Verifier = CoreEd25519Verifier,
): Boolean {
    if (sumsBytes.isEmpty() || publicKey.size != 32) return false
    val sigRaw = decodeBase64Signature(sigTextBytes) ?: return false
    return verifier.verify(publicKey, sumsBytes, sigRaw)
}

/** Computes the lowercase hex SHA-256 digest of [file] by streaming it in chunks. */
fun sha256Hex(file: File): String {
    val digest = MessageDigest.getInstance("SHA-256")
    val buf = ByteArray(64 * 1024)
    file.inputStream().use { input ->
        while (true) {
            val n = input.read(buf)
            if (n <= 0) break
            digest.update(buf, 0, n)
        }
    }
    return digest.digest().joinToString("") { "%02x".format(Locale.ROOT, it) }
}

/** Verifies that [apkFile]'s SHA-256 equals the line for [expectedFileName] in [sumsBytes]. */
fun verifyApkChecksum(apkFile: File, expectedFileName: String, sumsBytes: ByteArray): Boolean {
    val safeName = sanitizeAssetFileName(expectedFileName)
    if (safeName.isEmpty() || !apkFile.isFile) return false
    val expected = parseSha256Sums(sumsBytes)[safeName] ?: return false
    val actual = try {
        sha256Hex(apkFile)
    } catch (e: Exception) {
        return false
    }
    return MessageDigest.isEqual(
        expected.toByteArray(Charsets.US_ASCII),
        actual.toByteArray(Charsets.US_ASCII),
    )
}
