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

import android.content.Intent
import android.content.pm.PackageInstaller
import java.io.File
import java.io.IOException
import java.nio.file.Files
import java.security.KeyPairGenerator
import java.security.MessageDigest
import java.security.Signature
import java.util.Base64
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.runBlocking
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

/** State-machine tests for [UpdateController] using a fake HTTP layer and real Rust Ed25519 verification. */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [35])
class UpdateControllerTest {
    private class FakeHttp : UpdateHttpClient {
        val responses = mutableMapOf<String, () -> ByteArray>()
        val downloads = mutableMapOf<String, () -> ByteArray>()
        val requestedUrls = mutableListOf<String>()
        var onDownloadChunk: (() -> Unit)? = null
        var cancelActiveCalls = 0

        override fun cancelActive() {
            cancelActiveCalls++
        }

        override fun getBytes(url: String, accept: String?, maxBytes: Int, allowApiHost: Boolean): ByteArray {
            requestedUrls += url
            val provider = responses[url] ?: throw IOException("No fake response for $url")
            return provider()
        }

        override fun downloadFile(
            url: String,
            destination: File,
            maxBytes: Long,
            isCancelled: () -> Boolean,
            onProgress: (downloaded: Long, total: Long) -> Unit,
        ) {
            requestedUrls += url
            val data = downloads[url]?.invoke() ?: throw IOException("No fake download for $url")
            destination.parentFile?.mkdirs()
            val half = (data.size / 2).coerceAtLeast(1)
            onProgress(0L, data.size.toLong())
            destination.outputStream().use { out ->
                if (isCancelled()) throw CancellationException("cancelled")
                out.write(data, 0, half.coerceAtMost(data.size))
                onProgress(half.coerceAtMost(data.size).toLong(), data.size.toLong())
                onDownloadChunk?.invoke()
                if (isCancelled()) throw CancellationException("cancelled")
                if (half < data.size) {
                    out.write(data, half, data.size - half)
                }
            }
            onProgress(data.size.toLong(), data.size.toLong())
        }
    }

    private class FakePrefs : UpdatePrefs {
        var lastCheck = 0L
        var cached: ReleaseInfo? = null
        override fun lastCheckMillis(): Long = lastCheck
        override fun setLastCheckMillis(millis: Long) { lastCheck = millis }
        override fun cachedRelease(): ReleaseInfo? = cached
        override fun setCachedRelease(release: ReleaseInfo?) { cached = release }
    }

    private class FakeInstaller(var canInstall: Boolean = true, var commitResult: Boolean = true) : ApkInstaller {
        val committed = mutableListOf<ByteArray>()
        var abandonedCount = 0
        var activeSessionId: Int = -1
        private val abandonedIds = HashSet<Int>()
        override fun canRequestPackageInstalls(): Boolean = canInstall
        override fun isActiveSession(sessionId: Int): Boolean =
            sessionId !in abandonedIds && (activeSessionId < 0 || activeSessionId == sessionId)
        override fun clearActiveSession(sessionId: Int) {
            if (activeSessionId == sessionId) activeSessionId = -1
            abandonedIds.remove(sessionId)
        }
        override fun abandonPendingSession() {
            abandonedCount++
            if (activeSessionId >= 0) {
                abandonedIds.add(activeSessionId)
                activeSessionId = -1
            }
        }
        override fun commitInstallSession(apkFile: File): Boolean {
            if (!apkFile.isFile) return false
            committed += apkFile.readBytes()
            if (commitResult) activeSessionId = committed.size
            return commitResult
        }
    }

    private data class SignedFixture(
        val releaseJson: ByteArray,
        val apkBytes: ByteArray,
        val sumsBytes: ByteArray,
        val sigBase64Bytes: ByteArray,
        val publicKey: ByteArray,
        val apkUrl: String,
        val sumsUrl: String,
        val sigUrl: String,
    )

    private fun signedRelease(version: String = "1.7.2", apkContent: String = "fake-verified-apk-payload-0123456789"): SignedFixture {
        val kpg = KeyPairGenerator.getInstance("Ed25519")
        val pair = kpg.generateKeyPair()
        val pub = pair.public.encoded.copyOfRange(12, 44)
        val apkBytes = apkContent.encodeToByteArray()
        val digest = MessageDigest.getInstance("SHA-256").digest(apkBytes).joinToString("") { "%02x".format(it) }
        val apkName = "Qafl-Android-$version.apk"
        val sumsBytes = "$digest  $apkName\n".encodeToByteArray()
        val sigRaw = Signature.getInstance("Ed25519").run {
            initSign(pair.private)
            update(sumsBytes)
            sign()
        }
        val sigBase64Bytes = Base64.getEncoder().encodeToString(sigRaw).encodeToByteArray()
        val apkUrl = "https://github.com/SHR1F/Qafl/releases/download/v$version/$apkName"
        val sumsUrl = "https://github.com/SHR1F/Qafl/releases/download/v$version/SHA256SUMS.txt"
        val sigUrl = "https://github.com/SHR1F/Qafl/releases/download/v$version/SHA256SUMS.txt.sig"
        val json = """
            {
              "tag_name": "v$version",
              "draft": false,
              "prerelease": false,
              "html_url": "https://github.com/SHR1F/Qafl/releases/tag/v$version",
              "assets": [
                {"name": "$apkName", "size": ${apkBytes.size}, "browser_download_url": "$apkUrl"},
                {"name": "SHA256SUMS.txt", "size": ${sumsBytes.size}, "browser_download_url": "$sumsUrl"},
                {"name": "SHA256SUMS.txt.sig", "size": ${sigBase64Bytes.size}, "browser_download_url": "$sigUrl"}
              ]
            }
        """.trimIndent().encodeToByteArray()
        return SignedFixture(json, apkBytes, sumsBytes, sigBase64Bytes, pub, apkUrl, sumsUrl, sigUrl)
    }

    private fun withController(
        currentVersion: String = "1.7.1",
        fixture: SignedFixture = signedRelease(),
        packageVerifyResult: Boolean = true,
        canInstall: Boolean = true,
        nowRef: () -> Long = { 10_000_000L },
        block: suspend (UpdateController, FakeHttp, FakePrefs, FakeInstaller, File) -> Unit,
    ) = runBlocking {
        val cacheDir = Files.createTempDirectory("qafl-updater-test").toFile()
        val scope = CoroutineScope(SupervisorJob() + Dispatchers.Unconfined)
        val http = FakeHttp().apply {
            responses[UpdateUrls.LATEST_RELEASE_URL] = { fixture.releaseJson }
            responses[fixture.sumsUrl] = { fixture.sumsBytes }
            responses[fixture.sigUrl] = { fixture.sigBase64Bytes }
            downloads[fixture.apkUrl] = { fixture.apkBytes }
        }
        val prefs = FakePrefs()
        val installer = FakeInstaller(canInstall = canInstall)
        val controller = UpdateController(
            cacheDir = cacheDir,
            currentVersion = currentVersion,
            scope = scope,
            http = http,
            prefs = prefs,
            packageVerifier = ApkPackageVerifier { packageVerifyResult },
            installer = installer,
            signatureVerifier = CoreEd25519Verifier,
            publicKey = fixture.publicKey,
            nowMillis = nowRef,
            ioDispatcher = Dispatchers.Unconfined,
        )
        try {
            block(controller, http, prefs, installer, cacheDir)
        } finally {
            scope.cancel()
            cacheDir.deleteRecursively()
        }
    }

    @Test
    fun autoCheckRespects24HourIntervalAndIsSilentOnFailure() {
        var now = 1_000_000L
        val fixture = signedRelease("1.7.2")
        withController(currentVersion = "1.7.1", fixture = fixture, nowRef = { now }) { controller, http, prefs, _, _ ->
            // Network error on auto-check must stay silent.
            http.responses[UpdateUrls.LATEST_RELEASE_URL] = { throw IOException("offline") }
            controller.maybeAutoCheck()?.join()
            assertEquals(UpdateState.Idle, controller.state.value)
            assertNull(controller.manualCheckStatus.value)
            assertEquals(1, http.requestedUrls.size)
            assertEquals(now, prefs.lastCheck)

            // Within 24 hours: no second network request.
            now += UpdateController.AUTO_CHECK_INTERVAL_MS - 1_000L
            http.responses[UpdateUrls.LATEST_RELEASE_URL] = { fixture.releaseJson }
            assertNull(controller.maybeAutoCheck())
            assertEquals(1, http.requestedUrls.size)

            // After 24 hours: checks again and surfaces 1.7.2.
            now += 2_000L
            controller.maybeAutoCheck()?.join()
            assertEquals(2, http.requestedUrls.size)
            val available = controller.state.value as? UpdateState.Available
            assertNotNull(available)
            assertEquals("1.7.2", available!!.release.version)
            assertTrue(controller.hasAvailableUpdate)
        }
    }

    @Test
    fun manualCheckReportsUpToDateFailureAndAvailable() {
        val fixture = signedRelease("1.7.1")
        withController(currentVersion = "1.7.1", fixture = fixture) { controller, http, _, _, _ ->
            controller.checkNow().join()
            assertEquals(UpdateState.Idle, controller.state.value)
            assertEquals(ManualCheckStatus.UpToDate, controller.manualCheckStatus.value)

            http.responses[UpdateUrls.LATEST_RELEASE_URL] = { throw IOException("network error") }
            controller.checkNow().join()
            assertEquals(ManualCheckStatus.Failed, controller.manualCheckStatus.value)

            val newer = signedRelease("1.7.2")
            http.responses[UpdateUrls.LATEST_RELEASE_URL] = { newer.releaseJson }
            controller.checkNow().join()
            assertTrue(controller.state.value is UpdateState.Available)
            assertNull(controller.manualCheckStatus.value)
        }
    }

    @Test
    fun verifiedUpdateInstallsAndCleansCache() {
        val fixture = signedRelease("1.7.2")
        withController(currentVersion = "1.7.1", fixture = fixture, canInstall = true) { controller, _, _, installer, cacheDir ->
            controller.checkNow().join()
            controller.startUpdate()?.join()

            assertTrue(controller.state.value is UpdateState.Installing)
            assertEquals(1, installer.committed.size)
            assertTrue(installer.committed[0].contentEquals(fixture.apkBytes))
            val updatesDir = File(cacheDir, "updates")
            assertTrue("Cache must be cleaned after session commit", updatesDir.listFiles().orEmpty().isEmpty())

            // Simulate user cancelling the system installer dialog -> back to Available cleanly.
            controller.onInstallStatus(PackageInstaller.STATUS_FAILURE_ABORTED, null) { true }
            assertTrue(controller.state.value is UpdateState.Available)

            // Simulate install failure -> InstallFailed.
            controller.onInstallStatus(PackageInstaller.STATUS_FAILURE, null) { true }
            assertEquals(UpdateFailure.InstallFailed, (controller.state.value as UpdateState.Failed).failure)

            // Simulate pending user action -> launches confirmation intent.
            var launched = false
            controller.onInstallStatus(PackageInstaller.STATUS_PENDING_USER_ACTION, Intent("confirm")) {
                launched = true
                true
            }
            assertTrue(launched)
        }
    }

    @Test
    fun unknownAppSourcesPermissionFlowResumesAndInstalls() {
        val fixture = signedRelease("1.7.2")
        withController(currentVersion = "1.7.1", fixture = fixture, canInstall = false) { controller, _, _, installer, cacheDir ->
            controller.checkNow().join()
            controller.startUpdate()?.join()

            val needsPerm = controller.state.value as? UpdateState.NeedsInstallPermission
            assertNotNull(needsPerm)
            assertTrue("Verified APK stays cached until permission granted", File(needsPerm!!.verifiedApkPath).isFile)
            assertEquals(0, installer.committed.size)

            // User returns without granting permission -> stays in NeedsInstallPermission.
            assertNull(controller.onResumeAfterPermissionCheck())
            assertTrue(controller.state.value is UpdateState.NeedsInstallPermission)

            // User grants permission and returns -> re-verifies and installs, then wipes cache.
            installer.canInstall = true
            controller.onResumeAfterPermissionCheck()?.join()
            assertTrue(controller.state.value is UpdateState.Installing)
            assertEquals(1, installer.committed.size)
            assertTrue(File(cacheDir, "updates").listFiles().orEmpty().isEmpty())
        }
    }

    @Test
    fun cancelDuringDownloadDeletesCacheAndReturnsToAvailable() {
        val fixture = signedRelease("1.7.2")
        withController(currentVersion = "1.7.1", fixture = fixture) { controller, http, _, installer, cacheDir ->
            controller.checkNow().join()
            http.onDownloadChunk = { controller.cancelUpdate() }
            controller.startUpdate()?.join()

            assertTrue(controller.state.value is UpdateState.Available)
            assertEquals(0, installer.committed.size)
            assertEquals(1, http.cancelActiveCalls)
            assertTrue(File(cacheDir, "updates").listFiles().orEmpty().isEmpty())
        }
    }

    @Test
    fun cancelDuringInstallAbandonsSessionAndReturnsToAvailable() {
        val fixture = signedRelease("1.7.2")
        withController(currentVersion = "1.7.1", fixture = fixture, canInstall = true) { controller, _, _, installer, _ ->
            controller.checkNow().join()
            controller.startUpdate()?.join()
            assertTrue(controller.state.value is UpdateState.Installing)

            controller.cancelUpdate()
            assertTrue(controller.state.value is UpdateState.Available)
            assertEquals(1, installer.abandonedCount)

            // Late callback from the abandoned session #1 must be ignored.
            controller.onInstallStatus(PackageInstaller.STATUS_FAILURE, null, sessionId = 1) { true }
            assertTrue(controller.state.value is UpdateState.Available)

            // Restarting installs session #2; stale session #1 callback still ignored, #2 succeeds.
            controller.startUpdate()?.join()
            assertTrue(controller.state.value is UpdateState.Installing)
            controller.onInstallStatus(PackageInstaller.STATUS_FAILURE, null, sessionId = 1) { true }
            assertTrue(controller.state.value is UpdateState.Installing)
            controller.onInstallStatus(PackageInstaller.STATUS_SUCCESS, null, sessionId = 2) { true }
            assertEquals(UpdateState.Idle, controller.state.value)
        }
    }

    @Test
    fun cancelAndImmediateRestartDoesNotDeleteNewAttemptOrClobberState() {
        val fixture = signedRelease("1.7.2")
        withController(currentVersion = "1.7.1", fixture = fixture, canInstall = true) { controller, http, _, installer, cacheDir ->
            controller.checkNow().join()
            var firstAttempt = true
            http.onDownloadChunk = {
                if (firstAttempt) {
                    firstAttempt = false
                    controller.cancelUpdate()
                    controller.startUpdate()
                }
            }
            controller.startUpdate()?.join()
            // Wait for any restarted job to finish.
            assertTrue(controller.state.value is UpdateState.Installing)
            assertEquals(1, installer.committed.size)
            assertTrue(installer.committed[0].contentEquals(fixture.apkBytes))
            assertTrue(File(cacheDir, "updates").listFiles().orEmpty().isEmpty())
        }
    }

    @Test
    fun tamperedSignatureTamperedApkAndBadCertNeverInstallAndDeleteFiles() {
        // 1. Tampered SHA256SUMS.txt.sig
        val fixture1 = signedRelease("1.7.2")
        withController(fixture = fixture1) { controller, http, _, installer, cacheDir ->
            http.responses[fixture1.sigUrl] = { Base64.getEncoder().encodeToString(ByteArray(64) { 7 }).encodeToByteArray() }
            controller.checkNow().join()
            controller.startUpdate()?.join()
            assertEquals(UpdateFailure.VerificationFailed, (controller.state.value as UpdateState.Failed).failure)
            assertEquals(0, installer.committed.size)
            assertTrue(File(cacheDir, "updates").listFiles().orEmpty().isEmpty())
        }

        // 2. Tampered APK (valid signature over sums, but APK hash differs)
        val fixture2 = signedRelease("1.7.2")
        withController(fixture = fixture2) { controller, http, _, installer, cacheDir ->
            http.downloads[fixture2.apkUrl] = { "corrupted-apk-bytes".encodeToByteArray() }
            controller.checkNow().join()
            controller.startUpdate()?.join()
            assertEquals(UpdateFailure.VerificationFailed, (controller.state.value as UpdateState.Failed).failure)
            assertEquals(0, installer.committed.size)
            assertTrue(File(cacheDir, "updates").listFiles().orEmpty().isEmpty())
        }

        // 3. Package verifier rejects signing cert or versionCode
        val fixture3 = signedRelease("1.7.2")
        withController(fixture = fixture3, packageVerifyResult = false) { controller, _, _, installer, cacheDir ->
            controller.checkNow().join()
            controller.startUpdate()?.join()
            assertEquals(UpdateFailure.VerificationFailed, (controller.state.value as UpdateState.Failed).failure)
            assertEquals(0, installer.committed.size)
            assertTrue(File(cacheDir, "updates").listFiles().orEmpty().isEmpty())
        }
    }
}
