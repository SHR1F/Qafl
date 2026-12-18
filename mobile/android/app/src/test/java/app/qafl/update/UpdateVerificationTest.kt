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
import java.nio.file.Files
import java.security.KeyPairGenerator
import java.security.Signature
import java.util.Base64
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

/** Unit tests for SemVer comparison, host allowlist, release JSON parsing, SHA256SUMS, and Ed25519 verification. */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [35])
class UpdateVerificationTest {
    private val repo = File(System.getProperty("qafl.repoRoot") ?: "../../..")

    @Test
    fun embeddedPublicKeyMatchesReleasePem() {
        val pemFile = File(repo, "docs/security/qafl-release-key.pem")
        assertTrue("docs/security/qafl-release-key.pem must exist", pemFile.isFile)
        val fromPem = ReleaseKey.parseEd25519PublicKeyPem(pemFile.readText())
        assertEquals(32, fromPem.size)
        assertArrayEquals(fromPem, ReleaseKey.PUBLIC_KEY)
    }

    @Test
    fun semanticVersionComparisonHandlesReleaseAndPrereleaseOrder() {
        assertTrue(isNewerVersion("1.7.1", "v1.7.2"))
        assertTrue(isNewerVersion("1.7.1", "1.7.2"))
        assertTrue(isNewerVersion("1.9.9", "v1.10.0"))
        assertTrue(isNewerVersion("1.99.99", "v2.0.0"))
        assertTrue(isNewerVersion("1.7.2-beta.1", "v1.7.2"))
        assertTrue(isNewerVersion("1.7.2-beta.2", "v1.7.2-beta.10"))
        assertTrue(isNewerVersion("1.7.2-alpha.1", "v1.7.2-beta.1"))
        assertTrue(isNewerVersion("0.1.0", "v1.7.1"))

        assertFalse(isNewerVersion("1.7.2", "v1.7.2"))
        assertFalse(isNewerVersion("1.7.2", "v1.7.1"))
        assertFalse(isNewerVersion("1.7.2", "v1.7.2-rc.1"))
        assertFalse(isNewerVersion("1.7.2+build.1", "v1.7.2+build.9"))
        assertFalse(isNewerVersion("1.7.2", "not-a-version"))
        assertFalse(isNewerVersion("not-a-version", "v1.7.2"))
        assertNull(SemVer.parse("1.2.3-"))
        assertNull(SemVer.parse("1.2.3-a..b"))
    }

    @Test
    fun allowedUrlsRestrictToGitHubHttpsHosts() {
        assertTrue(UpdateUrls.isAllowedUrl(UpdateUrls.LATEST_RELEASE_URL, allowApiHost = true))
        assertFalse(UpdateUrls.isAllowedUrl(UpdateUrls.LATEST_RELEASE_URL, allowApiHost = false))

        assertTrue(UpdateUrls.isAllowedUrl("https://github.com/SHR1F/Qafl/releases/download/v1.7.2/Qafl-Android-1.7.2.apk"))
        assertTrue(UpdateUrls.isAllowedUrl("https://objects.githubusercontent.com/github-production-release-asset-1/file"))
        assertTrue(UpdateUrls.isAllowedUrl("https://release-assets.githubusercontent.com/github-production-release-asset-1/file"))
        assertTrue(UpdateUrls.isAllowedUrl("https://github.com:443/SHR1F/Qafl/releases/tag/v1.7.2"))

        // Reject HTTP, other hosts, lookalikes, userinfo, non-443 ports.
        assertFalse(UpdateUrls.isAllowedUrl("http://github.com/SHR1F/Qafl/releases/download/v1.7.2/Qafl-Android-1.7.2.apk"))
        assertFalse(UpdateUrls.isAllowedUrl("https://evil.example/Qafl-Android-1.7.2.apk"))
        assertFalse(UpdateUrls.isAllowedUrl("https://github.com.evil.example/file"))
        assertFalse(UpdateUrls.isAllowedUrl("https://evilgithub.com/file"))
        assertFalse(UpdateUrls.isAllowedUrl("https://github.com@evil.example/file"))
        assertFalse(UpdateUrls.isAllowedUrl("https://github.com:8443/file"))
        assertFalse(UpdateUrls.isAllowedUrl("https://github.com\\@evil.example/file"))
        assertFalse(UpdateUrls.isAllowedUrl("https://github.com/file\nheader"))

        assertTrue(UpdateUrls.isAllowedReleasePageUrl("https://github.com/SHR1F/Qafl/releases/tag/v1.7.2"))
        assertFalse(UpdateUrls.isAllowedReleasePageUrl("https://github.com/other/repo/releases/tag/v1.7.2"))
        assertFalse(UpdateUrls.isAllowedReleasePageUrl("https://objects.githubusercontent.com/SHR1F/Qafl/releases/tag/v1.7.2"))
    }

    @Test
    fun parseLatestReleaseJsonAcceptsValidAndRejectsDraftPrereleaseOrMissingAssets() {
        val validJson = """
            {
              "tag_name": "v1.7.2",
              "draft": false,
              "prerelease": false,
              "html_url": "https://github.com/SHR1F/Qafl/releases/tag/v1.7.2",
              "assets": [
                {
                  "name": "Qafl-Android-1.7.2.apk",
                  "size": 12345678,
                  "browser_download_url": "https://github.com/SHR1F/Qafl/releases/download/v1.7.2/Qafl-Android-1.7.2.apk"
                },
                {
                  "name": "SHA256SUMS.txt",
                  "size": 400,
                  "browser_download_url": "https://github.com/SHR1F/Qafl/releases/download/v1.7.2/SHA256SUMS.txt"
                },
                {
                  "name": "SHA256SUMS.txt.sig",
                  "size": 88,
                  "browser_download_url": "https://github.com/SHR1F/Qafl/releases/download/v1.7.2/SHA256SUMS.txt.sig"
                }
              ]
            }
        """.trimIndent().encodeToByteArray()

        val parsed = parseLatestReleaseJson(validJson)
        assertNotNull(parsed)
        assertEquals("1.7.2", parsed!!.version)
        assertEquals("Qafl-Android-1.7.2.apk", parsed.apkName)
        assertEquals(12345678L, parsed.apkSizeBytes)
        assertEquals("https://github.com/SHR1F/Qafl/releases/tag/v1.7.2", parsed.htmlUrl)

        // Draft and prerelease must be ignored.
        val draftJson = validJson.decodeToString().replace("\"draft\": false", "\"draft\": true").encodeToByteArray()
        assertNull(parseLatestReleaseJson(draftJson))

        val preFlagJson = validJson.decodeToString().replace("\"prerelease\": false", "\"prerelease\": true").encodeToByteArray()
        assertNull(parseLatestReleaseJson(preFlagJson))

        val preTagJson = validJson.decodeToString().replace("v1.7.2", "v1.7.2-beta.1").encodeToByteArray()
        assertNull(parseLatestReleaseJson(preTagJson))

        // Disallowed download host must be rejected.
        val evilHostJson = validJson.decodeToString()
            .replace("https://github.com/SHR1F/Qafl/releases/download/v1.7.2/Qafl-Android-1.7.2.apk", "https://evil.example/Qafl-Android-1.7.2.apk")
            .encodeToByteArray()
        assertNull(parseLatestReleaseJson(evilHostJson))

        // Missing signature asset must be rejected.
        val noSigJson = validJson.decodeToString().replace("SHA256SUMS.txt.sig", "other.txt").encodeToByteArray()
        assertNull(parseLatestReleaseJson(noSigJson))
    }

    @Test
    fun parseSha256SumsHandlesStandardFormatsAndRejectsUnsafeEntries() {
        val hashA = "a".repeat(64)
        val hashB = "B".repeat(64)
        val hashC = "c".repeat(64)
        val hashD = "d".repeat(64)
        val sumsText = buildString {
            appendLine("# comment line")
            appendLine("")
            appendLine("$hashA  Qafl-Android-1.7.2.apk")
            appendLine("$hashB *./Qafl-Setup-1.7.2-x64.exe")
            appendLine("$hashC  ../escape.apk")
            appendLine("$hashC  dir/nested.apk")
            appendLine("$hashC  duplicate.apk")
            appendLine("$hashD  duplicate.apk")
        }
        val parsed = parseSha256Sums(sumsText.encodeToByteArray())
        assertEquals(hashA, parsed["Qafl-Android-1.7.2.apk"])
        assertEquals(hashB.lowercase(), parsed["Qafl-Setup-1.7.2-x64.exe"])
        assertNull(parsed["../escape.apk"])
        assertNull(parsed["dir/nested.apk"])
        assertNull("Conflicting duplicates must be rejected", parsed["duplicate.apk"])

        // Leading UTF-8 BOM on line 1 must still parse cleanly.
        val withBom = ("\uFEFF$hashA  Qafl-Android-1.7.2.apk\n").encodeToByteArray()
        assertEquals(hashA, parseSha256Sums(withBom)["Qafl-Android-1.7.2.apk"])
    }

    @Test
    fun ed25519SignatureVerificationChecksGoodTamperedAndWrongKey() {
        val kpg = KeyPairGenerator.getInstance("Ed25519")
        val pair = kpg.generateKeyPair()
        val otherPair = kpg.generateKeyPair()
        val rawPublic = pair.public.encoded.copyOfRange(12, 44)
        val wrongPublic = otherPair.public.encoded.copyOfRange(12, 44)

        val sums = ("e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855  Qafl-Android-1.7.2.apk\n")
            .encodeToByteArray()
        val sigBytes = Signature.getInstance("Ed25519").run {
            initSign(pair.private)
            update(sums)
            sign()
        }
        val sigBase64 = (Base64.getEncoder().encodeToString(sigBytes) + "\n").encodeToByteArray()

        // Valid signature verifies via Rust core (ed25519-dalek).
        assertTrue(verifySignedChecksums(sums, sigBase64, rawPublic, CoreEd25519Verifier))

        // Tampered SHA256SUMS.txt fails.
        val tamperedSums = sums.copyOf().apply { this[0] = if (this[0] == 'e'.code.toByte()) 'f'.code.toByte() else 'e'.code.toByte() }
        assertFalse(verifySignedChecksums(tamperedSums, sigBase64, rawPublic, CoreEd25519Verifier))

        // Tampered signature bytes fail.
        val badSigBytes = sigBytes.copyOf().apply { this[0] = (this[0].toInt() xor 0x01).toByte() }
        val badSigBase64 = Base64.getEncoder().encodeToString(badSigBytes).encodeToByteArray()
        assertFalse(verifySignedChecksums(sums, badSigBase64, rawPublic, CoreEd25519Verifier))

        // Invalid base64 / truncated signature fails.
        assertFalse(verifySignedChecksums(sums, "not base64!!!".encodeToByteArray(), rawPublic, CoreEd25519Verifier))
        assertFalse(verifySignedChecksums(sums, Base64.getEncoder().encodeToString(sigBytes.copyOf(32)).encodeToByteArray(), rawPublic, CoreEd25519Verifier))

        // Wrong public key fails.
        assertFalse(verifySignedChecksums(sums, sigBase64, wrongPublic, CoreEd25519Verifier))
        assertFalse(verifySignedChecksums(sums, sigBase64, ReleaseKey.PUBLIC_KEY, CoreEd25519Verifier))
    }

    @Test
    fun apkChecksumAndPackageMetadataVerification() {
        val dir = Files.createTempDirectory("qafl-apk-check").toFile()
        try {
            val apk = File(dir, "Qafl-Android-1.7.2.apk")
            apk.writeBytes("sample-apk-bytes".encodeToByteArray())
            val digest = sha256Hex(apk)
            val sums = "$digest  Qafl-Android-1.7.2.apk\n".encodeToByteArray()

            assertTrue(verifyApkChecksum(apk, "Qafl-Android-1.7.2.apk", sums))
            assertFalse(verifyApkChecksum(apk, "Qafl-Android-1.7.3.apk", sums))

            apk.writeBytes("tampered-apk-bytes".encodeToByteArray())
            assertFalse(verifyApkChecksum(apk, "Qafl-Android-1.7.2.apk", sums))
        } finally {
            dir.deleteRecursively()
        }

        val cert = setOf("5b32e11947567bd2a91363d05794dc7f132478d93b0aa0b84eeda81de6ac85c6")
        val otherCert = setOf("0000000000000000000000000000000000000000000000000000000000000000")

        assertTrue(AndroidApkPackageVerifier.verifyPackageMetadata("app.qafl", 1070199L, cert, "app.qafl", 1070299L, cert))
        assertFalse("Equal versionCode must fail", AndroidApkPackageVerifier.verifyPackageMetadata("app.qafl", 1070299L, cert, "app.qafl", 1070299L, cert))
        assertFalse("Downgrade versionCode must fail", AndroidApkPackageVerifier.verifyPackageMetadata("app.qafl", 1070299L, cert, "app.qafl", 1070199L, cert))
        assertFalse("Different cert must fail", AndroidApkPackageVerifier.verifyPackageMetadata("app.qafl", 1070199L, cert, "app.qafl", 1070299L, otherCert))
        assertFalse("Missing cert must fail", AndroidApkPackageVerifier.verifyPackageMetadata("app.qafl", 1070199L, cert, "app.qafl", 1070299L, emptySet()))
        assertFalse("Different package must fail", AndroidApkPackageVerifier.verifyPackageMetadata("app.qafl", 1070199L, cert, "app.other", 1070299L, cert))
    }
}
