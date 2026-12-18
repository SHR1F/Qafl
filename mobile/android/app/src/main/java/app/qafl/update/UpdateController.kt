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
import android.content.pm.PackageInstaller
import android.content.Intent
import java.io.File
import java.security.MessageDigest
import java.util.concurrent.atomic.AtomicBoolean
import java.util.concurrent.atomic.AtomicLong
import kotlinx.coroutines.CancellationException
import kotlinx.coroutines.CoroutineDispatcher
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.NonCancellable
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

/** Persists the last update check timestamp and last discovered newer release (public metadata only). */
interface UpdatePrefs {
    fun lastCheckMillis(): Long
    fun setLastCheckMillis(millis: Long)
    fun cachedRelease(): ReleaseInfo?
    fun setCachedRelease(release: ReleaseInfo?)
}

class SharedPrefsUpdatePrefs(context: Context) : UpdatePrefs {
    private val prefs = context.getSharedPreferences("updater", Context.MODE_PRIVATE)

    override fun lastCheckMillis(): Long = prefs.getLong(KEY_LAST_CHECK, 0L)

    override fun setLastCheckMillis(millis: Long) {
        prefs.edit().putLong(KEY_LAST_CHECK, millis).apply()
    }

    override fun cachedRelease(): ReleaseInfo? {
        val tag = prefs.getString(KEY_TAG, null) ?: return null
        val version = prefs.getString(KEY_VERSION, null) ?: return null
        val htmlUrl = prefs.getString(KEY_HTML_URL, null) ?: return null
        val apkName = sanitizeAssetFileName(prefs.getString(KEY_APK_NAME, null).orEmpty())
        val apkUrl = prefs.getString(KEY_APK_URL, null) ?: return null
        val apkSize = prefs.getLong(KEY_APK_SIZE, -1L)
        val sumsUrl = prefs.getString(KEY_SUMS_URL, null) ?: return null
        val sigUrl = prefs.getString(KEY_SIG_URL, null) ?: return null
        if (apkName.isEmpty() ||
            !UpdateUrls.isAllowedReleasePageUrl(htmlUrl) ||
            !UpdateUrls.isAllowedUrl(apkUrl, allowApiHost = false) ||
            !UpdateUrls.isAllowedUrl(sumsUrl, allowApiHost = false) ||
            !UpdateUrls.isAllowedUrl(sigUrl, allowApiHost = false)
        ) {
            return null
        }
        return ReleaseInfo(tag, version, htmlUrl, apkName, apkUrl, apkSize, sumsUrl, sigUrl)
    }

    override fun setCachedRelease(release: ReleaseInfo?) {
        val editor = prefs.edit()
        if (release == null) {
            editor
                .remove(KEY_TAG)
                .remove(KEY_VERSION)
                .remove(KEY_HTML_URL)
                .remove(KEY_APK_NAME)
                .remove(KEY_APK_URL)
                .remove(KEY_APK_SIZE)
                .remove(KEY_SUMS_URL)
                .remove(KEY_SIG_URL)
        } else {
            editor
                .putString(KEY_TAG, release.tagName)
                .putString(KEY_VERSION, release.version)
                .putString(KEY_HTML_URL, release.htmlUrl)
                .putString(KEY_APK_NAME, release.apkName)
                .putString(KEY_APK_URL, release.apkUrl)
                .putLong(KEY_APK_SIZE, release.apkSizeBytes)
                .putString(KEY_SUMS_URL, release.checksumsUrl)
                .putString(KEY_SIG_URL, release.checksumsSigUrl)
        }
        editor.apply()
    }

    private companion object {
        const val KEY_LAST_CHECK = "last_check_ms"
        const val KEY_TAG = "rel_tag"
        const val KEY_VERSION = "rel_version"
        const val KEY_HTML_URL = "rel_html_url"
        const val KEY_APK_NAME = "rel_apk_name"
        const val KEY_APK_URL = "rel_apk_url"
        const val KEY_APK_SIZE = "rel_apk_size"
        const val KEY_SUMS_URL = "rel_sums_url"
        const val KEY_SIG_URL = "rel_sig_url"
    }
}

enum class UpdateFailure {
    VerificationFailed,
    DownloadFailed,
    InstallFailed,
}

sealed interface UpdateState {
    data object Idle : UpdateState
    data class Available(val release: ReleaseInfo) : UpdateState
    data class Downloading(val release: ReleaseInfo, val downloadedBytes: Long, val totalBytes: Long) : UpdateState
    data class Verifying(val release: ReleaseInfo) : UpdateState
    data class NeedsInstallPermission(
        val release: ReleaseInfo,
        val verifiedApkPath: String,
        val expectedSha256: String,
    ) : UpdateState
    data class Installing(val release: ReleaseInfo) : UpdateState
    data class Failed(val failure: UpdateFailure, val release: ReleaseInfo?) : UpdateState
}

/** Feedback line shown on Settings > About > Check for updates (manual checks only). */
enum class ManualCheckStatus {
    Checking,
    UpToDate,
    Failed,
}

/**
 * Coordinates background update checks, downloads, cryptographic + package verification,
 * install permission flow, PackageInstaller hand-off, and cache cleanup.
 */
class UpdateController(
    private val cacheDir: File,
    private val currentVersion: String,
    private val scope: CoroutineScope,
    private val http: UpdateHttpClient,
    private val prefs: UpdatePrefs,
    private val packageVerifier: ApkPackageVerifier,
    private val installer: ApkInstaller,
    private val signatureVerifier: Ed25519Verifier = CoreEd25519Verifier,
    private val publicKey: ByteArray = ReleaseKey.PUBLIC_KEY,
    private val nowMillis: () -> Long = { System.currentTimeMillis() },
    private val ioDispatcher: CoroutineDispatcher = Dispatchers.IO,
) {
    private val updatesDir = File(cacheDir, "updates")

    private val _state = MutableStateFlow<UpdateState>(UpdateState.Idle)
    val state: StateFlow<UpdateState> = _state.asStateFlow()

    private val _manualCheckStatus = MutableStateFlow<ManualCheckStatus?>(null)
    val manualCheckStatus: StateFlow<ManualCheckStatus?> = _manualCheckStatus.asStateFlow()

    private var checkJob: Job? = null
    private var updateJob: Job? = null
    private var manualCheckPending = false
    private var downloadCancelled = AtomicBoolean(false)
    private val activeAttemptId = AtomicLong(0L)
    @Volatile
    private var activeAttemptDir: File? = null
    private var startupCleaned = false

    /** Returns the release associated with the current update state, if any. */
    val activeRelease: ReleaseInfo?
        get() = when (val s = _state.value) {
            is UpdateState.Available -> s.release
            is UpdateState.Downloading -> s.release
            is UpdateState.Verifying -> s.release
            is UpdateState.NeedsInstallPermission -> s.release
            is UpdateState.Installing -> s.release
            is UpdateState.Failed -> s.release
            UpdateState.Idle -> null
        }

    /** True when the Settings tab dot should show (a newer update is waiting). */
    val hasAvailableUpdate: Boolean
        get() = when (_state.value) {
            is UpdateState.Available,
            is UpdateState.Downloading,
            is UpdateState.Verifying,
            is UpdateState.NeedsInstallPermission,
            is UpdateState.Installing,
            -> true
            is UpdateState.Failed -> (_state.value as UpdateState.Failed).release != null
            UpdateState.Idle -> false
        }

    /**
     * Runs once on app start if at least 24 hours have passed since the last check.
     * Failures are silent; never blocks unlock or UI.
     */
    fun maybeAutoCheck(): Job? {
        if (!startupCleaned && activeAttemptId.get() == 0L && _state.value is UpdateState.Idle) {
            startupCleaned = true
            scope.launch(ioDispatcher) {
                if (activeAttemptId.get() == 0L) cleanCache()
            }
        }
        val cached = prefs.cachedRelease()
        if (cached != null) {
            if (isNewerVersion(currentVersion, cached.version)) {
                if (_state.value is UpdateState.Idle) _state.value = UpdateState.Available(cached)
            } else {
                prefs.setCachedRelease(null)
                if (_state.value is UpdateState.Available) _state.value = UpdateState.Idle
            }
        }
        val now = nowMillis()
        val last = prefs.lastCheckMillis()
        if (last > 0L && now >= last && now - last < AUTO_CHECK_INTERVAL_MS) {
            return null
        }
        if (checkJob?.isActive == true) return checkJob
        checkJob = scope.launch { performCheck() }
        return checkJob
    }

    /** User tapped "Check for updates": runs immediately regardless of the 24h cooldown. */
    fun checkNow(): Job {
        manualCheckPending = true
        _manualCheckStatus.value = ManualCheckStatus.Checking
        if (checkJob?.isActive == true) return checkJob!!
        checkJob = scope.launch { performCheck() }
        return checkJob!!
    }

    private suspend fun performCheck() {
        val fetched = withContext(ioDispatcher) {
            runCatching {
                http.getBytes(
                    url = UpdateUrls.LATEST_RELEASE_URL,
                    accept = "application/vnd.github+json",
                    maxBytes = MAX_API_JSON_BYTES,
                    allowApiHost = true,
                )
            }
        }
        prefs.setLastCheckMillis(nowMillis())
        val manual = manualCheckPending
        manualCheckPending = false
        val bytes = fetched.getOrNull()
        if (bytes == null) {
            if (manual) _manualCheckStatus.value = ManualCheckStatus.Failed
            return
        }
        val release = parseLatestReleaseJson(bytes)
        if (release != null && isNewerVersion(currentVersion, release.version)) {
            prefs.setCachedRelease(release)
            val cur = _state.value
            if (cur is UpdateState.Idle || cur is UpdateState.Available || cur is UpdateState.Failed) {
                _state.value = UpdateState.Available(release)
            }
            if (manual) _manualCheckStatus.value = null
        } else {
            prefs.setCachedRelease(null)
            if (_state.value is UpdateState.Available || _state.value is UpdateState.Failed) {
                _state.value = UpdateState.Idle
            }
            if (manual) _manualCheckStatus.value = ManualCheckStatus.UpToDate
        }
    }

    /** Downloads, verifies, and installs the discovered update. */
    fun startUpdate(): Job? {
        val release = when (val s = _state.value) {
            is UpdateState.Available -> s.release
            is UpdateState.Failed -> s.release
            else -> return null
        } ?: return null
        if (updateJob?.isActive == true) return updateJob

        val cancelFlag = AtomicBoolean(false)
        downloadCancelled = cancelFlag
        val attemptId = activeAttemptId.incrementAndGet()
        updateJob = scope.launch {
            runDownloadVerifyAndInstall(release, attemptId, cancelFlag)
        }
        return updateJob
    }

    /** Cancels an active download, install, or pending permission step and deletes cached update files. */
    fun cancelUpdate() {
        activeAttemptId.incrementAndGet()
        downloadCancelled.set(true)
        val dirToClean = activeAttemptDir
        activeAttemptDir = null
        updateJob?.cancel()
        updateJob = null
        val release = activeRelease
        scope.launch(ioDispatcher) {
            http.cancelActive()
            installer.abandonPendingSession()
            cleanDir(dirToClean)
        }
        _state.value = if (release != null) UpdateState.Available(release) else UpdateState.Idle
    }

    /**
     * Called when MainActivity resumes after sending the user to
     * [android.provider.Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES].
     */
    fun onResumeAfterPermissionCheck(): Job? {
        val current = _state.value as? UpdateState.NeedsInstallPermission ?: return null
        if (!installer.canRequestPackageInstalls()) return null
        val apkFile = File(current.verifiedApkPath)
        val attemptDir = apkFile.parentFile?.takeIf { it.parentFile == updatesDir }
        if (!apkFile.isFile) {
            scope.launch(ioDispatcher) { cleanDir(attemptDir) }
            _state.value = UpdateState.Available(current.release)
            return null
        }
        if (updateJob?.isActive == true) return updateJob
        val attemptId = activeAttemptId.incrementAndGet()
        activeAttemptDir = attemptDir
        updateJob = scope.launch {
            _state.value = UpdateState.Verifying(current.release)
            val verified = withContext(ioDispatcher) {
                val actualSha = runCatching { sha256Hex(apkFile) }.getOrNull()
                val shaOk = actualSha != null && MessageDigest.isEqual(
                    actualSha.toByteArray(Charsets.US_ASCII),
                    current.expectedSha256.toByteArray(Charsets.US_ASCII),
                )
                shaOk && packageVerifier.verify(apkFile)
            }
            if (activeAttemptId.get() != attemptId) return@launch
            if (!verified) {
                withContext(NonCancellable + ioDispatcher) { cleanDir(attemptDir) }
                if (activeAttemptId.get() == attemptId) {
                    _state.value = UpdateState.Failed(UpdateFailure.VerificationFailed, current.release)
                }
                return@launch
            }
            commitVerifiedInstall(current.release, attemptId, apkFile, attemptDir)
        }
        return updateJob
    }

    /** Handles a [PackageInstaller] session callback delivered by [UpdateInstallReceiver]. */
    fun onInstallStatus(
        status: Int,
        confirmIntent: Intent?,
        sessionId: Int? = null,
        launchConfirmation: (Intent) -> Boolean,
    ) {
        if (sessionId != null && !installer.isActiveSession(sessionId)) return
        if (status != PackageInstaller.STATUS_PENDING_USER_ACTION && sessionId != null) {
            installer.clearActiveSession(sessionId)
        }
        val release = activeRelease
        when (status) {
            PackageInstaller.STATUS_PENDING_USER_ACTION -> {
                val ok = confirmIntent != null && launchConfirmation(confirmIntent)
                if (!ok) {
                    scope.launch(ioDispatcher) { cleanCache() }
                    _state.value = UpdateState.Failed(UpdateFailure.InstallFailed, release)
                }
            }
            PackageInstaller.STATUS_SUCCESS -> {
                scope.launch(ioDispatcher) { cleanCache() }
                prefs.setCachedRelease(null)
                _state.value = UpdateState.Idle
            }
            PackageInstaller.STATUS_FAILURE_ABORTED -> {
                scope.launch(ioDispatcher) { cleanCache() }
                _state.value = if (release != null) UpdateState.Available(release) else UpdateState.Idle
            }
            else -> {
                scope.launch(ioDispatcher) { cleanCache() }
                _state.value = UpdateState.Failed(UpdateFailure.InstallFailed, release)
            }
        }
    }

    private suspend fun runDownloadVerifyAndInstall(
        release: ReleaseInfo,
        attemptId: Long,
        cancelFlag: AtomicBoolean,
    ) {
        _state.value = UpdateState.Downloading(release, 0L, release.apkSizeBytes)
        val apkName = sanitizeAssetFileName(release.apkName)
        if (apkName.isEmpty()) {
            if (activeAttemptId.get() == attemptId) {
                _state.value = UpdateState.Failed(UpdateFailure.VerificationFailed, release)
            }
            return
        }
        val attemptDir = File(updatesDir, "attempt-$attemptId")
        activeAttemptDir = attemptDir
        try {
            val (sumsFile, sigFile, apkFile) = withContext(ioDispatcher) {
                cleanDir(attemptDir)
                attemptDir.mkdirs()
                val sums = File(attemptDir, "SHA256SUMS.txt")
                val sig = File(attemptDir, "SHA256SUMS.txt.sig")
                val apk = File(attemptDir, apkName)

                // Fetch manifest and its Ed25519 signature into cache first.
                val sumsBytes = http.getBytes(release.checksumsUrl, null, MAX_SUMS_BYTES, allowApiHost = false)
                if (cancelFlag.get() || activeAttemptId.get() != attemptId) throw CancellationException("Cancelled")
                val sigBytes = http.getBytes(release.checksumsSigUrl, null, MAX_SIG_BYTES, allowApiHost = false)
                if (cancelFlag.get() || activeAttemptId.get() != attemptId) throw CancellationException("Cancelled")
                sums.writeBytes(sumsBytes)
                sig.writeBytes(sigBytes)

                // Verify manifest signature before downloading the large APK.
                if (!verifySignedChecksums(sumsBytes, sigBytes, publicKey, signatureVerifier) ||
                    parseSha256Sums(sumsBytes)[apkName] == null
                ) {
                    cleanDir(attemptDir)
                    throw VerificationException()
                }

                http.downloadFile(
                    url = release.apkUrl,
                    destination = apk,
                    maxBytes = MAX_APK_BYTES,
                    isCancelled = { cancelFlag.get() || activeAttemptId.get() != attemptId },
                    onProgress = { downloaded, total ->
                        if (!cancelFlag.get() && activeAttemptId.get() == attemptId) {
                            val effectiveTotal = if (total > 0L) total else release.apkSizeBytes
                            _state.value = UpdateState.Downloading(release, downloaded, effectiveTotal)
                        }
                    },
                )
                Triple(sums, sig, apk)
            }

            if (cancelFlag.get() || activeAttemptId.get() != attemptId) {
                withContext(NonCancellable + ioDispatcher) { cleanDir(attemptDir) }
                if (activeAttemptId.get() == attemptId) {
                    _state.value = UpdateState.Available(release)
                }
                return
            }

            _state.value = UpdateState.Verifying(release)
            val verifiedSha = withContext(ioDispatcher) {
                val sumsBytes = sumsFile.readBytes()
                val sigBytes = sigFile.readBytes()
                val sigOk = verifySignedChecksums(sumsBytes, sigBytes, publicKey, signatureVerifier)
                val expectedSha = if (sigOk) parseSha256Sums(sumsBytes)[apkName] else null
                val shaOk = expectedSha != null && verifyApkChecksum(apkFile, apkName, sumsBytes)
                val pkgOk = shaOk && packageVerifier.verify(apkFile)
                sumsFile.delete()
                sigFile.delete()
                if (!pkgOk) {
                    cleanDir(attemptDir)
                    null
                } else {
                    expectedSha
                }
            }
            if (activeAttemptId.get() != attemptId) {
                withContext(NonCancellable + ioDispatcher) { cleanDir(attemptDir) }
                return
            }
            if (verifiedSha == null) {
                _state.value = UpdateState.Failed(UpdateFailure.VerificationFailed, release)
                return
            }

            if (!installer.canRequestPackageInstalls()) {
                _state.value = UpdateState.NeedsInstallPermission(release, apkFile.absolutePath, verifiedSha)
                return
            }

            commitVerifiedInstall(release, attemptId, apkFile, attemptDir)
        } catch (e: CancellationException) {
            withContext(NonCancellable + ioDispatcher) { cleanDir(attemptDir) }
            if (activeAttemptId.get() == attemptId && _state.value !is UpdateState.Idle) {
                _state.value = UpdateState.Available(release)
            }
        } catch (e: VerificationException) {
            withContext(NonCancellable + ioDispatcher) { cleanDir(attemptDir) }
            if (activeAttemptId.get() == attemptId) {
                _state.value = UpdateState.Failed(UpdateFailure.VerificationFailed, release)
            }
        } catch (e: Exception) {
            withContext(NonCancellable + ioDispatcher) { cleanDir(attemptDir) }
            if (activeAttemptId.get() == attemptId) {
                if (cancelFlag.get()) {
                    if (_state.value !is UpdateState.Idle) {
                        _state.value = UpdateState.Available(release)
                    }
                } else {
                    _state.value = UpdateState.Failed(UpdateFailure.DownloadFailed, release)
                }
            }
        }
    }

    private suspend fun commitVerifiedInstall(
        release: ReleaseInfo,
        attemptId: Long,
        apkFile: File,
        attemptDir: File?,
    ) {
        if (activeAttemptId.get() != attemptId) {
            withContext(NonCancellable + ioDispatcher) { cleanDir(attemptDir) }
            return
        }
        _state.value = UpdateState.Installing(release)
        val committed = withContext(ioDispatcher) {
            try {
                installer.commitInstallSession(apkFile)
            } finally {
                // PackageInstaller owns the staged copy after commit; wipe our cache immediately.
                cleanDir(attemptDir)
            }
        }
        if (activeAttemptDir == attemptDir) activeAttemptDir = null
        if (!committed && activeAttemptId.get() == attemptId) {
            _state.value = UpdateState.Failed(UpdateFailure.InstallFailed, release)
        }
    }

    private fun cleanDir(dir: File?) {
        if (dir == null) return
        runCatching {
            if (dir.exists()) dir.deleteRecursively()
        }
    }

    private fun cleanCache() {
        runCatching {
            if (updatesDir.exists()) {
                updatesDir.listFiles()?.forEach { it.deleteRecursively() }
            }
        }
    }

    private class VerificationException : Exception()

    companion object {
        const val AUTO_CHECK_INTERVAL_MS: Long = 24L * 60L * 60L * 1000L
        const val MAX_API_JSON_BYTES: Int = 512 * 1024
        const val MAX_SUMS_BYTES: Int = 64 * 1024
        const val MAX_SIG_BYTES: Int = 4 * 1024
        const val MAX_APK_BYTES: Long = 256L * 1024L * 1024L
    }
}
