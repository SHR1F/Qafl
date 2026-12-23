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

import android.app.ActivityManager
import android.content.Context
import android.net.Uri
import android.util.Log
import app.qafl.R
import app.qafl.core.ItemSummary
import app.qafl.core.QaflException
import app.qafl.core.QaflVault
import app.qafl.core.SafetyView
import app.qafl.core.VaultInfo
import app.qafl.data.VaultSaver.Companion.isDamagedFile
import java.io.IOException
import java.util.Locale
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.delay
import kotlinx.coroutines.flow.MutableStateFlow
import kotlinx.coroutines.flow.StateFlow
import kotlinx.coroutines.flow.asStateFlow
import kotlinx.coroutines.flow.getAndUpdate
import kotlinx.coroutines.flow.update
import kotlinx.coroutines.launch
import kotlinx.coroutines.sync.Mutex
import kotlinx.coroutines.sync.withLock
import kotlinx.coroutines.withContext

/** An unlocked vault and what the screens show from it. Never holds a secret value. */
data class OpenVault(
    val ref: VaultRef,
    val vault: QaflVault,
    val info: VaultInfo,
    val items: List<ItemSummary>,
    val safety: SafetyView?,
    val fileModifiedMillis: Long?,
    /** SHA-256 of the file as last read or written: the save pipeline compares with it. */
    val fingerprint: ByteArray? = null,
    /** Shown while the vault came from the offline copy or holds unsynced edits. */
    val banner: VaultBanner? = null,
)

enum class VaultBanner { OfflineCopy, SavedOnPhone, Merged }

sealed interface UnlockResult {
    data object Success : UnlockResult
    data object WrongKey : UnlockResult
    data class NeedsTooMuchMemory(val requiredMib: Long, val allowedMib: Long) : UnlockResult
    data object UnsupportedFormat : UnlockResult
    data object Damaged : UnlockResult
    data object InvalidKeyFile : UnlockResult
    data object FileUnavailable : UnlockResult
    data object PermissionLost : UnlockResult
}

/** Localized user-facing error message for a failed [UnlockResult], or null on [UnlockResult.Success]. */
fun UnlockResult.errorMessage(context: Context, usesKeyFile: Boolean): String? = when (this) {
    UnlockResult.Success -> null
    UnlockResult.WrongKey -> context.getString(
        if (usesKeyFile) R.string.error_wrong_key else R.string.error_wrong_password,
    )
    is UnlockResult.NeedsTooMuchMemory ->
        context.getString(R.string.error_kdf_memory, requiredMib.toInt(), allowedMib.toInt())
    UnlockResult.UnsupportedFormat -> context.getString(R.string.error_unsupported)
    UnlockResult.Damaged -> context.getString(R.string.error_damaged)
    UnlockResult.InvalidKeyFile -> context.getString(R.string.error_key_file_invalid)
    UnlockResult.FileUnavailable -> context.getString(R.string.error_file_unavailable)
    UnlockResult.PermissionLost -> context.getString(R.string.error_permission_lost)
}

/**
 * The one vault that is open. Locking wipes the Rust vault (its keys and every
 * decrypted value) and drops every screen that showed it.
 */
class VaultSession(
    private val context: Context,
    private val files: VaultFiles,
    private val clipboard: SecureClipboard,
    /** Where Safety runs after the list is on screen (tests pass a controlled one). */
    private val background: CoroutineScope = CoroutineScope(SupervisorJob() + Dispatchers.Default),
    /** Where vault list disk reads/writes run off the main thread. */
    private val io: CoroutineScope = CoroutineScope(SupervisorJob() + Dispatchers.IO),
    /** Retry delays when reading a cloud document on unlock (tests pass instant waits). */
    private val readBackoffsMs: LongArray = VaultFiles.READ_BACKOFFS_MS,
    private val readWait: suspend (Long) -> Unit = { delay(it) },
) {
    val saver = VaultSaver(context, files)
    private val saveMutex = Mutex()
    private val knownLock = Any()
    private val _open = MutableStateFlow<OpenVault?>(null)
    val open: StateFlow<OpenVault?> = _open.asStateFlow()

    /** Known vaults, loaded once off the main thread and kept in sync with changes. */
    private val _known = MutableStateFlow<List<VaultRef>>(emptyList())
    val known: StateFlow<List<VaultRef>> = _known.asStateFlow()

    private val _knownLoaded = MutableStateFlow(false)
    val knownLoaded: StateFlow<Boolean> = _knownLoaded.asStateFlow()

    /** The vault the unlock screen shows (the last one opened). */
    private val _selected = MutableStateFlow<VaultRef?>(null)
    val selected: StateFlow<VaultRef?> = _selected.asStateFlow()

    init {
        io.launch {
            val list = files.known()
            synchronized(knownLock) {
                if (!_knownLoaded.value) {
                    _known.value = list
                    if (_selected.value == null) _selected.value = list.firstOrNull()
                    _knownLoaded.value = true
                }
            }
        }
    }

    fun select(ref: VaultRef?) {
        _selected.value = ref
    }

    fun knownVaults(): List<VaultRef> = if (_knownLoaded.value) _known.value else files.known()

    private fun upsertKnown(list: List<VaultRef>, ref: VaultRef): List<VaultRef> =
        (list.filterNot { it.uri == ref.uri } + ref).sortedByDescending { it.lastOpenedMillis }

    /** Argon2 memory Qafl lets a vault ask for on this phone, in MiB (MOBILE.md §7, heavy KDF). */
    fun allowedKdfMemoryMib(): Long {
        val am = context.getSystemService(ActivityManager::class.java)
        val info = ActivityManager.MemoryInfo().also { am.getMemoryInfo(it) }
        val mib = minOf(info.totalMem / 4, info.availMem / 2) / (1024 * 1024)
        return mib.coerceIn(64, 1024)
    }

    /** When the current unlock started (System.nanoTime), until its first frame is drawn. */
    @Volatile
    var unlockStartedNanos: Long = 0L

    suspend fun unlockWithPassword(ref: VaultRef, password: ByteArray?, keyFile: ByteArray?): UnlockResult =
        unlock(ref) { bytes, limit -> QaflVault.unlock(bytes, password, keyFile, limit.toULong()) }
            .also {
                password?.fill(0)
                keyFile?.fill(0)
            }

    suspend fun unlockWithRawKey(ref: VaultRef, rawKey: ByteArray): UnlockResult =
        unlock(ref) { bytes, limit -> QaflVault.unlockWithRawKey(bytes, rawKey, limit.toULong()) }
            .also { rawKey.fill(0) }

    private suspend fun unlock(ref: VaultRef, open: (ByteArray, Long) -> QaflVault): UnlockResult =
        withContext(Dispatchers.Default) {
            val started = System.nanoTime()
            unlockStartedNanos = started
            // Prefer the file (retrying briefly for waking cloud providers); fall back to
            // the encrypted offline copy when the file can't be reached (§8).
            var readDenied = false
            var fromFile = try {
                files.readWithRetry(ref.uri, readBackoffsMs, readWait)
            } catch (e: IOException) {
                null
            } catch (e: SecurityException) {
                readDenied = true
                null
            }
            val bytes = fromFile ?: saver.readOfflineCopy(ref.uri) ?: return@withContext (
                if (readDenied || !files.hasPersistedPermission(ref.uri)) {
                    UnlockResult.PermissionLost
                } else {
                    UnlockResult.FileUnavailable
                }
            )
            val readDone = System.nanoTime()
            // Our own last write was cut off and left half a file: open the offline copy, which
            // holds the whole vault, and write the file again below.
            var repairFile = false
            val vault = try {
                try {
                    open(bytes, allowedKdfMemoryMib())
                } catch (e: QaflException) {
                    val whole = if (fromFile != null && e.isDamagedFile() && saver.writeWasInterrupted(ref.uri)) {
                        saver.readOfflineCopy(ref.uri)
                    } else {
                        null
                    }
                    open(whole ?: throw e, allowedKdfMemoryMib()).also {
                        repairFile = true
                        fromFile = null
                    }
                }
            } catch (e: QaflException) {
                return@withContext e.toUnlockResult()
            }
            // Cache the authenticated encrypted bytes for offline fallback without
            // overwriting an offline copy that still holds unsynced local edits.
            fromFile?.let { saver.cacheReadCopy(ref.uri, it) }
            val opened = System.nanoTime()
            val info = vault.info()
            val items = vault.items()
            val listed = System.nanoTime()
            val updated = ref.copy(
                name = info.name.ifBlank { ref.name },
                lastOpenedMillis = System.currentTimeMillis(),
            )
            files.remember(updated)
            _known.value = files.known()
            _knownLoaded.value = true
            _selected.value = updated
            val previous = _open.getAndUpdate {
                OpenVault(
                    updated, vault, info, items, null, files.info(ref.uri).lastModifiedMillis,
                    fingerprint = fromFile?.let(VaultSaver::sha256),
                    banner = if (fromFile == null) VaultBanner.OfflineCopy else null,
                )
            }
            if (previous != null && previous.vault !== vault) {
                previous.vault.lock()
            }
            // Edits saved only on this phone last time: merge them in and sync now.
            // save() already launches Safety, so skip the trailing launchSafety() when synced.
            var safetyLaunched = false
            if (repairFile) {
                safetyLaunched = save() != null
            } else if (fromFile != null && saver.hasPendingEdits(ref.uri)) {
                val offline = saver.readOfflineCopy(ref.uri)
                if (offline != null && runCatching { vault.mergeFile(offline, allowedKdfMemoryMib().toULong()) }.isSuccess) {
                    safetyLaunched = save() != null
                } else {
                    _open.update { latest ->
                        if (latest != null && latest.vault === vault) latest.copy(banner = VaultBanner.SavedOnPhone) else latest
                    }
                }
            }
            // The list shows now; Safety follows in the background (it hashes every password).
            if (!safetyLaunched) launchSafety()
            val t = vault.unlockTimings()
            // Times only, never anything from the vault.
            Log.i(
                TIMING_TAG,
                "unlock: file %.1f, header %.1f, key derivation %.1f, decrypt %.1f, parse %.1f, indexes %.1f, item list %.1f, total %.1f ms (%d items)".format(
                    Locale.ROOT, ms(readDone - started), t.headerMs, t.kdfMs, t.decryptMs, t.parseMs, t.indexMs,
                    ms(listed - opened), ms(System.nanoTime() - started), items.size,
                ),
            )
            UnlockResult.Success
        }

    private fun QaflException.toUnlockResult(): UnlockResult = when (this) {
        is QaflException.WrongKey -> UnlockResult.WrongKey
        is QaflException.NeedsTooMuchMemory ->
            UnlockResult.NeedsTooMuchMemory(requiredMib.toLong(), allowedMib.toLong())
        is QaflException.UnsupportedFormat -> UnlockResult.UnsupportedFormat
        is QaflException.InvalidKeyFile -> UnlockResult.InvalidKeyFile
        else -> UnlockResult.Damaged
    }

    /** Takes a vault that is already open in Rust (a vault just created on the phone). */
    suspend fun adoptOpen(ref: VaultRef, vault: QaflVault) = withContext(Dispatchers.Default) {
        lock()
        val info = vault.info()
        val updated = ref.copy(name = info.name.ifBlank { ref.name }, lastOpenedMillis = System.currentTimeMillis())
        files.remember(updated)
        _known.value = files.known()
        _knownLoaded.value = true
        _selected.value = updated
        val bytes = runCatching { files.read(ref.uri) }.getOrNull()
        if (bytes != null) saver.cacheReadCopy(ref.uri, bytes)
        val fingerprint = bytes?.let(VaultSaver::sha256)
        _open.value = OpenVault(updated, vault, info, vault.items(), null, files.info(ref.uri).lastModifiedMillis, fingerprint)
        launchSafety()
    }

    /**
     * Saves the open vault through the pipeline and refreshes what the screens show.
     * Returns how it ended. Runs off the main thread.
     */
    suspend fun save(): SaveOutcome? = withContext(Dispatchers.IO) {
        saveMutex.withLock {
            val current = _open.value ?: return@withLock null
            val outcome = try {
                saver.save(current.ref.uri, current.vault, current.fingerprint, allowedKdfMemoryMib())
            } catch (e: QaflException.Locked) {
                return@withLock null
            } catch (e: IllegalStateException) {
                return@withLock null
            }
            val latest = _open.value ?: return@withLock outcome
            if (latest.vault !== current.vault) return@withLock outcome
            val items = runCatching { latest.vault.items() }.getOrDefault(latest.items)
            val info = runCatching { latest.vault.info() }.getOrDefault(latest.info)
            _open.update { cur ->
                if (cur == null || cur.vault !== current.vault) return@update cur
                when (outcome) {
                    is SaveOutcome.Saved -> cur.copy(items = items, info = info, fingerprint = outcome.fingerprint, banner = null)
                    is SaveOutcome.Merged -> cur.copy(items = items, info = info, fingerprint = outcome.fingerprint, banner = VaultBanner.Merged)
                    SaveOutcome.OfflineOnly -> cur.copy(items = items, info = info, banner = VaultBanner.SavedOnPhone)
                    SaveOutcome.Conflict -> cur.copy(items = items, info = info, banner = VaultBanner.SavedOnPhone)
                }
            }
            launchSafety()
            outcome
        }
    }

    /**
     * Runs [block] on the open vault (an edit), then saves through the pipeline.
     * Returns the block's result and how the save ended.
     */
    suspend fun <T> change(block: (QaflVault) -> T): Pair<T, SaveOutcome?>? {
        val current = _open.value ?: return null
        val result = withContext(Dispatchers.Default) { block(current.vault) }
        // Show the change at once; the save refreshes again when it ends.
        withContext(Dispatchers.Default) {
            val items = runCatching { current.vault.items() }.getOrDefault(current.items)
            _open.update { latest ->
                if (latest != null && latest.vault === current.vault) latest.copy(items = items) else latest
            }
        }
        return result to save()
    }

    /** Links an app to an item (autofill, MOBILE.md §6.2) and saves. */
    suspend fun linkApp(id: String, packageName: String): Boolean {
        val current = _open.value ?: return false
        val changed = withContext(Dispatchers.Default) {
            runCatching { current.vault.linkApp(id, packageName) }.getOrDefault(false)
        }
        if (!changed) return true
        val outcome = save()
        return outcome != null && outcome != SaveOutcome.Conflict
    }

    /** Links a web site to an item (the user filled it there and chose to remember) and saves. */
    suspend fun linkWeb(id: String, host: String): Boolean {
        val current = _open.value ?: return false
        val changed = withContext(Dispatchers.Default) {
            runCatching { current.vault.linkWeb(id, host) }.getOrDefault(false)
        }
        if (!changed) return true
        val outcome = save()
        return outcome != null && outcome != SaveOutcome.Conflict
    }

    private val safetyRuns = java.util.concurrent.atomic.AtomicLong()

    /** Number of background Safety runs scheduled in this session (for tests). */
    internal val safetyLaunchCount: Long get() = safetyRuns.get()

    /** Safety runs after the list is on screen; it hashes every password once. */
    private fun launchSafety() {
        val run = safetyRuns.incrementAndGet()
        background.launch { refreshSafety(run) }
    }

    private fun refreshSafety(run: Long) {
        val current = _open.value ?: return
        val started = System.nanoTime()
        val report = runCatching { current.vault.safety(System.currentTimeMillis() / 1000) }.getOrNull()
        Log.i(TIMING_TAG, "safety: %.1f ms".format(Locale.ROOT, ms(System.nanoTime() - started)))
        // Only the newest run may write; an edit may have replaced the item list
        // meanwhile, so keep that list and add the report.
        _open.update { latest ->
            if (latest != null && run == safetyRuns.get() && latest.vault === current.vault) {
                latest.copy(safety = report)
            } else {
                latest
            }
        }
    }

    fun lock() {
        // Sign-in sessions (two-step autofill) end with the vault.
        app.qafl.autofill.SignInSessions.clear()
        val current = _open.getAndUpdate { null } ?: return
        clipboard.clearNow()
        current.vault.lock()
    }

    /**
     * Replaces a vault's SAF URI after the user re-picks it, keeping its display name,
     * key-file setting, biometric key, password-due schedule and offline copy.
     */
    fun relink(
        oldUri: String,
        newUri: Uri,
        grantedFlags: Int = VaultFiles.DEFAULT_PERSIST_FLAGS,
        biometric: BiometricKeys,
    ): VaultRef {
        val updated = files.replaceUri(oldUri, newUri, grantedFlags)
        biometric.rebind(oldUri, updated.uri)
        saver.migrate(oldUri, updated.uri)
        val list = files.known()
        _known.value = list
        _knownLoaded.value = true
        if (_selected.value == null || _selected.value?.uri == oldUri || _selected.value?.uri == updated.uri) {
            _selected.value = updated
        }
        return updated
    }

    fun rememberKeyFileUse(ref: VaultRef, usesKeyFile: Boolean) {
        if (ref.usesKeyFile != usesKeyFile) {
            val updated = ref.copy(usesKeyFile = usesKeyFile)
            _known.value = upsertKnown(_known.value, updated)
            _knownLoaded.value = true
            if (_selected.value?.uri == ref.uri) _selected.value = updated
            io.launch {
                files.remember(updated)
                _known.value = files.known()
            }
        }
    }

    fun forget(ref: VaultRef) {
        if (_open.value?.ref?.uri == ref.uri) lock()
        files.forget(ref.uri)
        saver.forget(ref.uri)
        val remaining = files.known()
        synchronized(knownLock) {
            _known.value = remaining
            _knownLoaded.value = true
            _selected.value = remaining.firstOrNull()
        }
    }

    fun adopt(ref: VaultRef) {
        synchronized(knownLock) {
            _known.value = upsertKnown(_known.value, ref)
            _knownLoaded.value = true
            _selected.value = ref
        }
        io.launch {
            files.remember(ref)
            val updated = files.known()
            synchronized(knownLock) {
                _known.value = updated
            }
        }
    }
}

/** The log tag for unlock and Safety times (numbers only). */
const val TIMING_TAG = "QaflUnlock"

private fun ms(nanos: Long): Double = nanos / 1_000_000.0
