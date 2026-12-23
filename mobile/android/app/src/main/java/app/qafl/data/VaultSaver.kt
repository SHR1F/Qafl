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
import app.qafl.core.QaflException
import app.qafl.core.QaflVault
import java.io.File
import java.io.IOException
import java.security.MessageDigest

/** How a save ended (MOBILE.md §8). */
sealed interface SaveOutcome {
    /** Written to the file and read back. [fingerprint] is the new file's SHA-256. */
    data class Saved(val fingerprint: ByteArray) : SaveOutcome

    /** The file had changed elsewhere; the two were merged, then written and read back. */
    data class Merged(val fingerprint: ByteArray, val added: Int, val modified: Int, val deleted: Int) : SaveOutcome

    /** The location couldn't be reached; the edit is safe in the offline copy. */
    data object OfflineOnly : SaveOutcome

    /** The other version couldn't be opened with this vault's key (its password changed elsewhere). */
    data object Conflict : SaveOutcome
}

/**
 * The save pipeline (MOBILE.md §8): offline copy first, then compare the file with the
 * fingerprint recorded when it was last read or written; write when unchanged, merge
 * with KeePassXC's rules when changed, and always read the result back.
 */
class VaultSaver(context: Context, private val files: VaultFiles) {
    private val offlineDir = File(context.noBackupFilesDir, "offline").apply { mkdirs() }

    private fun id(uri: String): String = sha256(uri.toByteArray()).toHex().take(32)

    fun offlineCopy(uri: String): File = File(offlineDir, id(uri) + ".kdbx")

    /** A pending marker: the offline copy holds edits the file does not have yet. */
    private fun pendingMarker(uri: String): File = File(offlineDir, id(uri) + ".pending")

    fun hasPendingEdits(uri: String): Boolean = pendingMarker(uri).exists()

    /**
     * Copies whose edits are not in the vault yet, kept out of the offline copy's way so that
     * a later save can't write over them. Each is a whole encrypted vault.
     */
    private fun keptCopies(uri: String, kind: String): List<File> {
        val prefix = id(uri) + kind
        return offlineDir.listFiles { file -> file.name.startsWith(prefix) }.orEmpty().sortedBy { it.name }
    }

    private fun freeName(uri: String, kind: String): File =
        generateSequence(1) { it + 1 }.map { File(offlineDir, "${id(uri)}$kind$it.kdbx") }.first { !it.exists() }

    /** Copies to merge at the next chance. */
    fun unmergedCopies(uri: String): List<File> = keptCopies(uri, UNMERGED)

    /** Copies that only the password from before a password change opens. */
    fun oldPasswordCopies(uri: String): List<File> = keptCopies(uri, OLD_PASSWORD)

    /** Turns an offline copy that holds unsynced edits into one of [unmergedCopies]. */
    fun setPendingEditsAside(uri: String) {
        if (!hasPendingEdits(uri)) return
        val copy = offlineCopy(uri)
        if (!copy.exists() || copy.renameTo(freeName(uri, UNMERGED))) pendingMarker(uri).delete()
    }

    /** The vault's key doesn't open [copy]: it waits for the password it was saved with. */
    fun keepForOldPassword(uri: String, copy: File) {
        copy.renameTo(freeName(uri, OLD_PASSWORD))
    }

    /**
     * True when the last write to the file was started and never confirmed: the app was
     * killed or the connection dropped halfway. Writing empties the file first, so what is
     * there now may be only the start of the vault. The offline copy holds all of it.
     */
    fun writeWasInterrupted(uri: String): Boolean =
        runCatching { pendingMarker(uri).takeIf { it.exists() }?.readText() == MARKER_WRITING }.getOrDefault(false)

    private fun setMarker(uri: String, state: String) = pendingMarker(uri).outputStream().use {
        it.write(state.toByteArray())
        it.fd.sync()
    }

    /** Writes the file; the marker says so meanwhile, and goes only once the file was read back. */
    private fun writeFile(uri: String, bytes: ByteArray) {
        setMarker(uri, MARKER_WRITING)
        files.writeChecked(uri, bytes)
        pendingMarker(uri).delete()
    }

    /**
     * Whether [current] is what our own interrupted write left behind, so that writing over
     * it loses nothing: it can't be read as a vault, and a second read gives the same bytes.
     */
    private fun isOurHalfWrittenFile(uri: String, current: ByteArray, interrupted: Boolean, error: QaflException): Boolean =
        interrupted && error.isDamagedFile() &&
            runCatching { files.read(uri).contentEquals(current) }.getOrDefault(false)

    /** [onStored] runs once the vault's edits are in the offline copy, where they survive a lock. */
    fun save(
        uri: String,
        vault: QaflVault,
        knownFingerprint: ByteArray?,
        kdfLimitMib: Long,
        onStored: () -> Unit = {},
    ): SaveOutcome {
        val bytes = vault.save()
        val interrupted = writeWasInterrupted(uri)
        writeAtomic(offlineCopy(uri), bytes)
        if (!interrupted) setMarker(uri, MARKER_PENDING)
        onStored()
        val current = try {
            files.read(uri)
        } catch (e: IOException) {
            return SaveOutcome.OfflineOnly
        } catch (e: SecurityException) {
            return SaveOutcome.OfflineOnly
        }
        val currentFingerprint = sha256(current)
        return try {
            if (knownFingerprint != null && currentFingerprint.contentEquals(knownFingerprint)) {
                writeFile(uri, bytes)
                SaveOutcome.Saved(sha256(bytes))
            } else {
                val view = try {
                    vault.mergeFile(current, kdfLimitMib.toULong())
                } catch (e: QaflException.Locked) {
                    throw e
                } catch (e: QaflException) {
                    if (!isOurHalfWrittenFile(uri, current, interrupted, e)) return SaveOutcome.Conflict
                    writeFile(uri, bytes)
                    return SaveOutcome.Saved(sha256(bytes))
                }
                val merged = vault.save()
                writeAtomic(offlineCopy(uri), merged)
                writeFile(uri, merged)
                SaveOutcome.Merged(sha256(merged), view.added.toInt(), view.modified.toInt(), view.deleted.toInt())
            }
        } catch (e: IOException) {
            SaveOutcome.OfflineOnly
        } catch (e: SecurityException) {
            SaveOutcome.OfflineOnly
        }
    }

    fun readOfflineCopy(uri: String): ByteArray? = offlineCopy(uri).takeIf { it.exists() }?.readBytes()

    fun hasOfflineCopy(uri: String): Boolean = offlineCopy(uri).exists()

    /**
     * Caches the last successfully read encrypted vault bytes in the offline directory so
     * unlock can fall back to them if the cloud provider is later unreachable. Never
     * overwrites an offline copy that holds unsynced local edits.
     */
    fun cacheReadCopy(uri: String, bytes: ByteArray) {
        if (hasPendingEdits(uri)) return
        runCatching { writeAtomic(offlineCopy(uri), bytes) }
    }

    /** Moves any cached offline copy and pending-edits marker when a vault is relinked to [newUri]. */
    fun migrate(oldUri: String, newUri: String) {
        if (oldUri == newUri) return
        val oldCopy = offlineCopy(oldUri)
        val newCopy = offlineCopy(newUri)
        val oldPending = pendingMarker(oldUri)
        val newPending = pendingMarker(newUri)
        val oldHasPending = oldPending.exists()
        if (oldCopy.exists() && (!newCopy.exists() || oldHasPending)) {
            runCatching {
                writeAtomic(newCopy, oldCopy.readBytes())
                oldCopy.delete()
            }
        } else if (oldCopy.exists()) {
            oldCopy.delete()
        }
        if (oldHasPending) {
            runCatching {
                newPending.writeText(oldPending.readText())
                oldPending.delete()
            }
        }
        for (kind in listOf(UNMERGED, OLD_PASSWORD)) {
            keptCopies(oldUri, kind).forEach { it.renameTo(freeName(newUri, kind)) }
        }
    }

    fun forget(uri: String) {
        offlineCopy(uri).delete()
        pendingMarker(uri).delete()
        (unmergedCopies(uri) + oldPasswordCopies(uri)).forEach { it.delete() }
    }

    private fun writeAtomic(file: File, bytes: ByteArray) {
        val tmp = File(file.path + ".tmp")
        tmp.outputStream().use {
            it.write(bytes)
            it.fd.sync()
        }
        if (!tmp.renameTo(file)) {
            file.delete()
            if (!tmp.renameTo(file)) throw IOException("The offline copy couldn't be written")
        }
    }

    companion object {
        private const val MARKER_PENDING = "1"
        private const val MARKER_WRITING = "writing"
        private const val UNMERGED = ".unmerged-"
        private const val OLD_PASSWORD = ".oldpassword-"

        /** The file itself is unreadable; nothing is said about the password. */
        internal fun QaflException.isDamagedFile(): Boolean =
            this is QaflException.Corrupt || this is QaflException.UnsupportedFormat

        fun sha256(bytes: ByteArray): ByteArray = MessageDigest.getInstance("SHA-256").digest(bytes)
        private fun ByteArray.toHex() = joinToString("") { "%02x".format(it) }
    }
}
