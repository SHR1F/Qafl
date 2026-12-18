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

import android.content.ContentResolver
import android.content.Context
import android.content.Intent
import android.net.Uri
import android.os.ParcelFileDescriptor
import android.provider.DocumentsContract
import android.provider.OpenableColumns
import java.io.File
import java.io.IOException
import kotlinx.coroutines.delay
import org.json.JSONArray
import org.json.JSONObject

/** A vault file the user opened through the system file picker. */
data class VaultRef(
    val uri: String,
    /** File name shown in the switcher, for example "Personal.kdbx". */
    val fileName: String,
    /** The vault's own name once it has been unlocked, else the file name without ".kdbx". */
    val name: String,
    /** Where it lives ("Google Drive", "Dropbox", "This phone"), from the document provider. */
    val place: String,
    val usesKeyFile: Boolean = false,
    val lastOpenedMillis: Long = 0,
)

/** What the location reports about the file without reading it. */
data class VaultFileInfo(val lastModifiedMillis: Long?, val sizeBytes: Long?)

/**
 * The vaults this phone knows, and reading them through the Storage Access Framework.
 * The list is a small JSON file in app-private storage (no secrets in it).
 */
open class VaultFiles(private val context: Context) {
    private val resolver: ContentResolver get() = context.contentResolver
    private val listFile = File(context.filesDir, "vaults.json")

    @Synchronized
    fun known(): List<VaultRef> {
        if (!listFile.exists()) return emptyList()
        return try {
            val array = JSONArray(listFile.readText())
            (0 until array.length()).map { i ->
                val o = array.getJSONObject(i)
                VaultRef(
                    uri = o.getString("uri"),
                    fileName = o.optString("fileName"),
                    name = o.optString("name"),
                    place = o.optString("place"),
                    usesKeyFile = o.optBoolean("usesKeyFile"),
                    lastOpenedMillis = o.optLong("lastOpened"),
                )
            }.sortedByDescending { it.lastOpenedMillis }
        } catch (e: org.json.JSONException) {
            emptyList()
        }
    }

    @Synchronized
    private fun writeKnown(list: List<VaultRef>) {
        if (list.isEmpty()) {
            listFile.delete()
            return
        }
        val array = JSONArray()
        for (r in list) {
            array.put(
                JSONObject()
                    .put("uri", r.uri)
                    .put("fileName", r.fileName)
                    .put("name", r.name)
                    .put("place", r.place)
                    .put("usesKeyFile", r.usesKeyFile)
                    .put("lastOpened", r.lastOpenedMillis),
            )
        }
        val tmp = File(listFile.path + ".tmp")
        tmp.writeText(array.toString())
        if (!tmp.renameTo(listFile)) {
            listFile.delete()
            if (!tmp.renameTo(listFile)) {
                tmp.delete()
            }
        }
    }

    @Synchronized
    fun remember(ref: VaultRef) {
        writeKnown(known().filterNot { it.uri == ref.uri } + ref)
    }

    @Synchronized
    fun forget(uri: String) {
        writeKnown(known().filterNot { it.uri == uri })
        runCatching {
            resolver.releasePersistableUriPermission(Uri.parse(uri), DEFAULT_PERSIST_FLAGS)
        }
    }

    /** Takes a persistable SAF grant for [uri], falling back to read-only if write is refused. */
    fun persistPermission(uri: Uri, grantedFlags: Int = DEFAULT_PERSIST_FLAGS) {
        val requested = (grantedFlags and DEFAULT_PERSIST_FLAGS).takeIf { it != 0 } ?: DEFAULT_PERSIST_FLAGS
        try {
            resolver.takePersistableUriPermission(uri, requested)
        } catch (e: SecurityException) {
            // Some providers grant read only; the vault can still be opened.
            if (requested != Intent.FLAG_GRANT_READ_URI_PERMISSION) {
                runCatching { resolver.takePersistableUriPermission(uri, Intent.FLAG_GRANT_READ_URI_PERMISSION) }
            }
        }
    }

    /**
     * True when Android still lists a persisted read grant for [uri]. Non-content URIs
     * (such as local test files) do not use SAF persisted grants and return true.
     */
    open fun hasPersistedPermission(uri: String): Boolean {
        val parsed = Uri.parse(uri)
        if (parsed.scheme != ContentResolver.SCHEME_CONTENT) return true
        return runCatching {
            resolver.persistedUriPermissions.any { it.uri == parsed && it.isReadPermission }
        }.getOrDefault(false)
    }

    /** Quick single probe to see whether [uri] can currently be opened for reading. */
    open fun canOpenRead(uri: String): Boolean {
        val parsed = Uri.parse(uri)
        return try {
            val stream = resolver.openInputStream(parsed)
            if (stream != null) {
                stream.use { }
                true
            } else {
                resolver.openFileDescriptor(parsed, "r")?.use { true } ?: false
            }
        } catch (e: IOException) {
            false
        } catch (e: SecurityException) {
            false
        } catch (e: IllegalArgumentException) {
            false
        } catch (e: IllegalStateException) {
            false
        } catch (e: UnsupportedOperationException) {
            false
        }
    }

    /** Keeps access to a file picked with ACTION_OPEN_DOCUMENT across restarts. */
    fun adopt(uri: Uri, grantedFlags: Int = DEFAULT_PERSIST_FLAGS): VaultRef {
        persistPermission(uri, grantedFlags)
        val fileName = displayName(uri) ?: "Vault.kdbx"
        val existing = known().firstOrNull { it.uri == uri.toString() }
        return existing ?: VaultRef(
            uri = uri.toString(),
            fileName = fileName,
            name = fileName.removeSuffix(".kdbx").removeSuffix(".KDBX"),
            place = placeOf(uri),
        )
    }

    /**
     * Replaces [oldUri] with [newUri] in the known vault list after the user re-picks a
     * vault whose SAF permission was lost, keeping its display name, key-file setting and
     * last-opened timestamp.
     */
    @Synchronized
    fun replaceUri(oldUri: String, newUri: Uri, grantedFlags: Int = DEFAULT_PERSIST_FLAGS): VaultRef {
        persistPermission(newUri, grantedFlags)
        val newUriStr = newUri.toString()
        val current = known()
        val old = current.firstOrNull { it.uri == oldUri }
        val fileName = displayName(newUri) ?: old?.fileName ?: "Vault.kdbx"
        val place = placeOf(newUri)
        val updated = if (old != null) {
            old.copy(uri = newUriStr, fileName = fileName, place = place)
        } else {
            VaultRef(
                uri = newUriStr,
                fileName = fileName,
                name = fileName.removeSuffix(".kdbx").removeSuffix(".KDBX"),
                place = place,
            )
        }
        writeKnown(current.filterNot { it.uri == oldUri || it.uri == newUriStr } + updated)
        if (oldUri != newUriStr) {
            runCatching { resolver.releasePersistableUriPermission(Uri.parse(oldUri), DEFAULT_PERSIST_FLAGS) }
        }
        return updated
    }

    @Throws(IOException::class)
    open fun read(uri: String): ByteArray {
        val parsed = Uri.parse(uri)
        try {
            resolver.openInputStream(parsed)?.use { return it.readBytes() }
            resolver.openFileDescriptor(parsed, "r")?.let { pfd ->
                ParcelFileDescriptor.AutoCloseInputStream(pfd).use { return it.readBytes() }
            }
        } catch (e: IllegalArgumentException) {
            throw IOException("The file can't be opened", e)
        } catch (e: IllegalStateException) {
            throw IOException("The file can't be opened", e)
        } catch (e: UnsupportedOperationException) {
            throw IOException("The file can't be opened", e)
        }
        throw IOException("The file can't be opened")
    }

    /**
     * Reads [uri] with short backoff so a cloud document provider (such as Google Drive
     * right after an app update) has a moment to wake up. Stops immediately on
     * [SecurityException] when the persisted grant is already gone.
     */
    @Throws(IOException::class, SecurityException::class)
    suspend fun readWithRetry(
        uri: String,
        backoffsMs: LongArray = READ_BACKOFFS_MS,
        wait: suspend (Long) -> Unit = { delay(it) },
    ): ByteArray {
        var lastError: Exception? = null
        val attempts = backoffsMs.size.coerceAtLeast(1)
        for (attempt in 0 until attempts) {
            val waitMs = backoffsMs.getOrElse(attempt) { 0L }
            if (waitMs > 0L) wait(waitMs)
            try {
                return read(uri)
            } catch (e: SecurityException) {
                lastError = e
                if (!hasPersistedPermission(uri)) throw e
            } catch (e: IOException) {
                lastError = e
            }
        }
        throw lastError ?: IOException("The file can't be opened")
    }

    /**
     * Writes [bytes] to the file and reads them back to check them, because some cloud
     * document providers fail without saying so (MOBILE.md §8, step 3).
     */
    @Throws(IOException::class)
    open fun writeChecked(uri: String, bytes: ByteArray) {
        val u = Uri.parse(uri)
        try {
            (resolver.openOutputStream(u, "wt") ?: throw IOException("The file can't be written")).use {
                it.write(bytes)
                it.flush()
            }
        } catch (e: IllegalArgumentException) {
            throw IOException("The file can't be written", e)
        } catch (e: IllegalStateException) {
            throw IOException("The file can't be written", e)
        } catch (e: UnsupportedOperationException) {
            throw IOException("The file can't be written", e)
        }
        val back = read(uri)
        if (!back.contentEquals(bytes)) throw IOException("The file did not keep what was written")
    }

    @Throws(IOException::class)
    open fun readKeyFile(uri: Uri): ByteArray = try {
        resolver.openInputStream(uri)?.use { it.readBytes() } ?: throw IOException("The key file can't be opened")
    } catch (e: IllegalArgumentException) {
        throw IOException("The key file can't be opened", e)
    } catch (e: IllegalStateException) {
        throw IOException("The key file can't be opened", e)
    } catch (e: UnsupportedOperationException) {
        throw IOException("The key file can't be opened", e)
    }

    fun info(uri: String): VaultFileInfo {
        val u = Uri.parse(uri)
        return runCatching {
            resolver.query(
                u,
                arrayOf(DocumentsContract.Document.COLUMN_LAST_MODIFIED, OpenableColumns.SIZE),
                null,
                null,
                null,
            )?.use { c ->
                if (!c.moveToFirst()) return@use VaultFileInfo(null, null)
                val modified = c.getColumnIndex(DocumentsContract.Document.COLUMN_LAST_MODIFIED)
                val size = c.getColumnIndex(OpenableColumns.SIZE)
                VaultFileInfo(
                    lastModifiedMillis = if (modified >= 0 && !c.isNull(modified)) c.getLong(modified) else null,
                    sizeBytes = if (size >= 0 && !c.isNull(size)) c.getLong(size) else null,
                )
            }
        }.getOrNull() ?: VaultFileInfo(null, null)
    }

    open fun displayName(uri: Uri): String? = runCatching {
        resolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)?.use { c ->
            if (c.moveToFirst()) c.getString(0) else null
        }
    }.getOrNull()

    companion object {
        const val DEFAULT_PERSIST_FLAGS =
            Intent.FLAG_GRANT_READ_URI_PERMISSION or Intent.FLAG_GRANT_WRITE_URI_PERMISSION

        /** Backoff schedule (ms) when retrying reads from a waking cloud document provider. */
        val READ_BACKOFFS_MS = longArrayOf(0L, 300L, 900L)

        /** A readable name for the document provider that holds the file. */
        fun placeOf(uri: Uri): String = providerName(uri.authority.orEmpty())

        fun providerName(authority: String): String = when {
            authority.startsWith("com.google.android.apps.docs") -> "Google Drive"
            authority.startsWith("com.dropbox") -> "Dropbox"
            authority.startsWith("com.microsoft.skydrive") -> "OneDrive"
            authority.startsWith("com.nextcloud") || authority.startsWith("org.nextcloud") -> "Nextcloud"
            authority.startsWith("com.box") -> "Box"
            authority.startsWith("com.android.externalstorage") ||
                authority.startsWith("com.android.providers.downloads") ||
                authority.startsWith("com.android.providers.media") -> PHONE
            authority.isEmpty() -> PHONE
            else -> authority.substringBefore(".documents").substringAfterLast('.').replaceFirstChar { it.uppercase() }
        }

        /** Marker the UI translates ("This phone"). */
        const val PHONE = "phone"
    }
}
