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
import android.provider.DocumentsContract
import android.provider.OpenableColumns
import java.io.File
import java.io.IOException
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
class VaultFiles(private val context: Context) {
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
    fun remember(ref: VaultRef) {
        val list = known().filterNot { it.uri == ref.uri } + ref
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
            tmp.renameTo(listFile)
        }
    }

    fun forget(uri: String) {
        val list = known().filterNot { it.uri == uri }
        listFile.delete()
        list.forEach(::remember)
        runCatching {
            resolver.releasePersistableUriPermission(
                Uri.parse(uri),
                Intent.FLAG_GRANT_READ_URI_PERMISSION or Intent.FLAG_GRANT_WRITE_URI_PERMISSION,
            )
        }
    }

    /** Keeps access to a file picked with ACTION_OPEN_DOCUMENT across restarts. */
    fun adopt(uri: Uri): VaultRef {
        val flags = Intent.FLAG_GRANT_READ_URI_PERMISSION or Intent.FLAG_GRANT_WRITE_URI_PERMISSION
        try {
            resolver.takePersistableUriPermission(uri, flags)
        } catch (e: SecurityException) {
            // Some providers grant read only; the vault can still be opened.
            runCatching { resolver.takePersistableUriPermission(uri, Intent.FLAG_GRANT_READ_URI_PERMISSION) }
        }
        val fileName = displayName(uri) ?: "Vault.kdbx"
        val existing = known().firstOrNull { it.uri == uri.toString() }
        return existing ?: VaultRef(
            uri = uri.toString(),
            fileName = fileName,
            name = fileName.removeSuffix(".kdbx").removeSuffix(".KDBX"),
            place = placeOf(uri),
        )
    }

    @Throws(IOException::class)
    fun read(uri: String): ByteArray =
        resolver.openInputStream(Uri.parse(uri))?.use { it.readBytes() }
            ?: throw IOException("The file can't be opened")

    /**
     * Writes [bytes] to the file and reads them back to check them, because some cloud
     * document providers fail without saying so (MOBILE.md §8, step 3).
     */
    @Throws(IOException::class)
    fun writeChecked(uri: String, bytes: ByteArray) {
        val u = Uri.parse(uri)
        (resolver.openOutputStream(u, "wt") ?: throw IOException("The file can't be written")).use { it.write(bytes) }
        val back = read(uri)
        if (!back.contentEquals(bytes)) throw IOException("The file did not keep what was written")
    }

    @Throws(IOException::class)
    fun readKeyFile(uri: Uri): ByteArray =
        resolver.openInputStream(uri)?.use { it.readBytes() } ?: throw IOException("The key file can't be opened")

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

    private fun displayName(uri: Uri): String? = runCatching {
        resolver.query(uri, arrayOf(OpenableColumns.DISPLAY_NAME), null, null, null)?.use { c ->
            if (c.moveToFirst()) c.getString(0) else null
        }
    }.getOrNull()

    companion object {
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
