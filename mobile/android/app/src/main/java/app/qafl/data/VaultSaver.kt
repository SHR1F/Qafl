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

    fun offlineCopy(uri: String): File = File(offlineDir, sha256(uri.toByteArray()).toHex().take(32) + ".kdbx")

    /** A pending marker: the offline copy holds edits the file does not have yet. */
    private fun pendingMarker(uri: String): File = File(offlineDir, sha256(uri.toByteArray()).toHex().take(32) + ".pending")

    fun hasPendingEdits(uri: String): Boolean = pendingMarker(uri).exists()

    fun save(uri: String, vault: QaflVault, knownFingerprint: ByteArray?, kdfLimitMib: Long): SaveOutcome {
        val bytes = vault.save()
        writeAtomic(offlineCopy(uri), bytes)
        pendingMarker(uri).writeText("1")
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
                files.writeChecked(uri, bytes)
                pendingMarker(uri).delete()
                SaveOutcome.Saved(sha256(bytes))
            } else {
                val view = try {
                    vault.mergeFile(current, kdfLimitMib.toULong())
                } catch (e: QaflException.Locked) {
                    throw e
                } catch (e: QaflException) {
                    return SaveOutcome.Conflict
                }
                val merged = vault.save()
                writeAtomic(offlineCopy(uri), merged)
                files.writeChecked(uri, merged)
                pendingMarker(uri).delete()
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
                newPending.writeText("1")
                oldPending.delete()
            }
        }
    }

    fun forget(uri: String) {
        offlineCopy(uri).delete()
        pendingMarker(uri).delete()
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
        fun sha256(bytes: ByteArray): ByteArray = MessageDigest.getInstance("SHA-256").digest(bytes)
        private fun ByteArray.toHex() = joinToString("") { "%02x".format(it) }
    }
}
