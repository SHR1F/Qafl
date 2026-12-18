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

import java.io.ByteArrayOutputStream
import java.io.File
import java.io.IOException
import java.net.HttpURLConnection
import java.net.URI
import java.net.URL
import java.util.Collections
import java.util.IdentityHashMap
import javax.net.ssl.HttpsURLConnection
import kotlinx.coroutines.CancellationException

/**
 * Minimal HTTP client interface for update checks and downloads.
 * Only GitHub HTTPS endpoints are ever contacted; no cookies, telemetry, or identifiers are sent.
 */
interface UpdateHttpClient {
    @Throws(IOException::class)
    fun getBytes(url: String, accept: String?, maxBytes: Int, allowApiHost: Boolean): ByteArray

    @Throws(IOException::class)
    fun downloadFile(
        url: String,
        destination: File,
        maxBytes: Long,
        isCancelled: () -> Boolean,
        onProgress: (downloaded: Long, total: Long) -> Unit,
    )

    /** Best-effort disconnect of any in-flight update download so cancel unblocks promptly. */
    fun cancelActive() {}
}

/**
 * Real [UpdateHttpClient] backed by [HttpsURLConnection].
 * Enforces HTTPS-only, strict GitHub host allowlisting across every redirect hop,
 * explicit response size caps, and a plain `Qafl-Android/<version>` User-Agent.
 */
class HttpsUpdateClient(
    versionName: String,
    private val connectTimeoutMs: Int = DEFAULT_CONNECT_TIMEOUT_MS,
    private val readTimeoutMs: Int = DEFAULT_READ_TIMEOUT_MS,
    private val downloadReadTimeoutMs: Int = DEFAULT_DOWNLOAD_READ_TIMEOUT_MS,
) : UpdateHttpClient {
    private val userAgent = "Qafl-Android/$versionName"
    private val activeConnections = Collections.newSetFromMap(IdentityHashMap<HttpsURLConnection, Boolean>())

    override fun cancelActive() {
        val snapshot = synchronized(activeConnections) { activeConnections.toList() }
        for (conn in snapshot) {
            runCatching { conn.disconnect() }
        }
    }

    private fun track(conn: HttpsURLConnection) {
        synchronized(activeConnections) { activeConnections.add(conn) }
    }

    private fun untrackAndDisconnect(conn: HttpsURLConnection) {
        synchronized(activeConnections) { activeConnections.remove(conn) }
        runCatching { conn.disconnect() }
    }

    override fun getBytes(url: String, accept: String?, maxBytes: Int, allowApiHost: Boolean): ByteArray {
        val conn = openFollowingAllowedRedirects(url, accept, allowApiHost, readTimeoutMs)
        return try {
            val contentLength = conn.contentLengthLong
            if (contentLength > maxBytes) {
                throw IOException("Response exceeds size limit")
            }
            val out = ByteArrayOutputStream()
            val buf = ByteArray(16 * 1024)
            var total = 0L
            conn.inputStream.use { input ->
                while (true) {
                    val n = input.read(buf)
                    if (n <= 0) break
                    total += n
                    if (total > maxBytes) throw IOException("Response exceeds size limit")
                    out.write(buf, 0, n)
                }
            }
            out.toByteArray()
        } finally {
            untrackAndDisconnect(conn)
        }
    }

    override fun downloadFile(
        url: String,
        destination: File,
        maxBytes: Long,
        isCancelled: () -> Boolean,
        onProgress: (downloaded: Long, total: Long) -> Unit,
    ) {
        if (isCancelled()) throw CancellationException("Download cancelled")
        val conn = openFollowingAllowedRedirects(url, "application/octet-stream", allowApiHost = false, downloadReadTimeoutMs)
        var completed = false
        try {
            if (isCancelled()) throw CancellationException("Download cancelled")
            val contentLength = conn.contentLengthLong
            if (contentLength > maxBytes) {
                throw IOException("Update file exceeds size limit")
            }
            destination.parentFile?.mkdirs()
            val buf = ByteArray(32 * 1024)
            var downloaded = 0L
            var lastReportedBytes = 0L
            var lastReportedTimeMs = 0L
            onProgress(0L, contentLength)
            conn.inputStream.use { input ->
                destination.outputStream().use { output ->
                    while (true) {
                        if (isCancelled()) throw CancellationException("Download cancelled")
                        val n = input.read(buf)
                        if (n <= 0) break
                        downloaded += n
                        if (downloaded > maxBytes) throw IOException("Update file exceeds size limit")
                        output.write(buf, 0, n)
                        val now = System.currentTimeMillis()
                        if (downloaded - lastReportedBytes >= PROGRESS_STEP_BYTES || now - lastReportedTimeMs >= PROGRESS_STEP_MS) {
                            lastReportedBytes = downloaded
                            lastReportedTimeMs = now
                            onProgress(downloaded, contentLength)
                        }
                    }
                    output.flush()
                }
            }
            if (isCancelled()) throw CancellationException("Download cancelled")
            onProgress(downloaded, if (contentLength > 0) contentLength else downloaded)
            completed = true
        } finally {
            untrackAndDisconnect(conn)
            if (!completed) destination.delete()
        }
    }

    private fun openFollowingAllowedRedirects(
        initialUrl: String,
        accept: String?,
        allowApiHost: Boolean,
        timeoutMs: Int,
    ): HttpsURLConnection {
        var currentUrl = initialUrl
        for (hop in 0..MAX_REDIRECTS) {
            if (!UpdateUrls.isAllowedUrl(currentUrl, allowApiHost = allowApiHost)) {
                throw IOException("Disallowed update host")
            }
            val raw = URL(currentUrl).openConnection()
            val conn = raw as? HttpsURLConnection ?: throw IOException("HTTPS required")
            conn.instanceFollowRedirects = false
            conn.useCaches = false
            conn.doInput = true
            conn.requestMethod = "GET"
            conn.connectTimeout = connectTimeoutMs
            conn.readTimeout = timeoutMs
            conn.setRequestProperty("User-Agent", userAgent)
            if (accept != null) conn.setRequestProperty("Accept", accept)
            track(conn)
            val code = try {
                conn.responseCode
            } catch (e: IOException) {
                untrackAndDisconnect(conn)
                throw e
            }
            if (code == HttpURLConnection.HTTP_OK) return conn
            if (code in REDIRECT_CODES) {
                val location = conn.getHeaderField("Location")
                untrackAndDisconnect(conn)
                if (hop >= MAX_REDIRECTS) throw IOException("Too many redirects")
                if (location.isNullOrBlank()) throw IOException("Redirect without location")
                currentUrl = try {
                    URI(currentUrl).resolve(location.trim()).toString()
                } catch (e: IllegalArgumentException) {
                    throw IOException("Invalid redirect location", e)
                }
                continue
            }
            untrackAndDisconnect(conn)
            throw IOException("Unexpected HTTP status $code")
        }
        throw IOException("Too many redirects")
    }

    companion object {
        private const val MAX_REDIRECTS = 5
        private const val DEFAULT_CONNECT_TIMEOUT_MS = 15_000
        private const val DEFAULT_READ_TIMEOUT_MS = 30_000
        private const val DEFAULT_DOWNLOAD_READ_TIMEOUT_MS = 60_000
        private const val PROGRESS_STEP_BYTES = 64L * 1024L
        private const val PROGRESS_STEP_MS = 50L
        private val REDIRECT_CODES = setOf(301, 302, 303, 307, 308)
    }
}
