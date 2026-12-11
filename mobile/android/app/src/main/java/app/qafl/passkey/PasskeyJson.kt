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

package app.qafl.passkey

import android.util.Base64
import java.security.MessageDigest
import org.json.JSONArray
import org.json.JSONObject

/** A site's request to create a passkey (WebAuthn `PublicKeyCredentialCreationOptions`). */
data class CreationOptions(
    val rpId: String?,
    val rpName: String,
    val userId: String,
    val userName: String,
    val challenge: String,
    val algorithms: List<Long>,
    val excludeIds: List<String>,
)

/** A site's sign-in request (WebAuthn `PublicKeyCredentialRequestOptions`). */
data class RequestOptions(
    val rpId: String?,
    val challenge: String,
    val allowIds: List<String>,
)

/**
 * The JSON side of passkeys: reading the requests Android hands over and writing the
 * client data. The signing itself happens in Rust (qafl-core `passkey`).
 */
object PasskeyJson {
    fun creation(json: String): CreationOptions? = runCatching {
        val o = JSONObject(json)
        val rp = o.optJSONObject("rp") ?: JSONObject()
        val user = o.getJSONObject("user")
        val params = o.optJSONArray("pubKeyCredParams") ?: JSONArray()
        CreationOptions(
            rpId = rp.optString("id").takeIf { it.isNotBlank() },
            rpName = rp.optString("name"),
            userId = user.getString("id"),
            userName = user.optString("name").ifBlank { user.optString("displayName") },
            challenge = o.getString("challenge"),
            algorithms = (0 until params.length()).mapNotNull { i ->
                params.optJSONObject(i)?.takeIf { it.optString("type", "public-key") == "public-key" }?.optLong("alg")
            },
            excludeIds = ids(o.optJSONArray("excludeCredentials")),
        )
    }.getOrNull()

    fun request(json: String): RequestOptions? = runCatching {
        val o = JSONObject(json)
        RequestOptions(
            rpId = o.optString("rpId").takeIf { it.isNotBlank() },
            challenge = o.getString("challenge"),
            allowIds = ids(o.optJSONArray("allowCredentials")),
        )
    }.getOrNull()

    private fun ids(array: JSONArray?): List<String> {
        if (array == null) return emptyList()
        return (0 until array.length()).mapNotNull { array.optJSONObject(it)?.optString("id")?.takeIf { id -> id.isNotEmpty() } }
    }

    /**
     * The client data JSON (WebAuthn §5.8.1). For an app, the origin is its signing
     * certificate hash and the package name is added, as Android's Credential Manager does.
     */
    fun clientData(type: String, challenge: String, origin: String, packageName: String?): String {
        val o = JSONObject()
        o.put("type", type)
        o.put("challenge", challenge)
        o.put("origin", origin)
        if (packageName != null) o.put("androidPackageName", packageName) else o.put("crossOrigin", false)
        return o.toString()
    }

    /** `android:apk-key-hash:<base64url SHA-256 of the signing certificate>`. */
    fun appOrigin(signingCertificate: ByteArray): String {
        val hash = MessageDigest.getInstance("SHA-256").digest(signingCertificate)
        return "android:apk-key-hash:" + b64url(hash)
    }

    fun b64url(bytes: ByteArray): String = Base64.encodeToString(bytes, Base64.URL_SAFE or Base64.NO_PADDING or Base64.NO_WRAP)

    /** The host of a web origin ("https://login.example.com" → "login.example.com"). */
    fun webHost(origin: String): String? {
        if (!origin.startsWith("https://", ignoreCase = true)) return null
        val rest = origin.substring(8)
        val host = rest.substringBefore('/').substringBefore(':').trim().lowercase()
        return host.takeIf { it.isNotEmpty() }
    }
}
