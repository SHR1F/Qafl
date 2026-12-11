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

import app.qafl.autofill.FillTarget
import app.qafl.autofill.PendingSave
import app.qafl.autofill.PendingSaves
import org.json.JSONObject
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [35])
class PasskeyJsonTest {
    @Test
    fun readsCreationOptions() {
        val o = PasskeyJson.creation(
            """
            {"rp":{"id":"shop.example","name":"Shop"},
             "user":{"id":"dXNlci0x","name":"sara@example.com","displayName":"Sara"},
             "challenge":"Y2hhbGxlbmdl",
             "pubKeyCredParams":[{"type":"public-key","alg":-8},{"type":"public-key","alg":-7},{"type":"public-key","alg":-257}],
             "excludeCredentials":[{"type":"public-key","id":"AAAA"}]}
            """.trimIndent(),
        )!!
        assertEquals("shop.example", o.rpId)
        assertEquals("Shop", o.rpName)
        assertEquals("dXNlci0x", o.userId)
        assertEquals("sara@example.com", o.userName)
        assertEquals(listOf(-8L, -7L, -257L), o.algorithms)
        assertEquals(listOf("AAAA"), o.excludeIds)
    }

    @Test
    fun missingRpIdAndBadJson() {
        val o = PasskeyJson.creation("""{"user":{"id":"AA","displayName":"Sara"},"challenge":"x"}""")!!
        assertNull(o.rpId)
        assertEquals("Sara", o.userName)
        assertNull(PasskeyJson.creation("not json"))
        assertNull(PasskeyJson.request("""{"rpId":"x"}"""))
    }

    @Test
    fun readsRequestOptions() {
        val o = PasskeyJson.request("""{"challenge":"abc","rpId":"shop.example","allowCredentials":[{"id":"Zm9v"}]}""")!!
        assertEquals("shop.example", o.rpId)
        assertEquals(listOf("Zm9v"), o.allowIds)
    }

    @Test
    fun clientDataForAnAppAndAWebsite() {
        val app = JSONObject(PasskeyJson.clientData("webauthn.get", "abc", "android:apk-key-hash:xyz", "com.shop"))
        assertEquals("webauthn.get", app.getString("type"))
        assertEquals("com.shop", app.getString("androidPackageName"))
        assertFalse(app.has("crossOrigin"))
        val web = JSONObject(PasskeyJson.clientData("webauthn.create", "abc", "https://shop.example", null))
        assertEquals("https://shop.example", web.getString("origin"))
        assertFalse(web.getBoolean("crossOrigin"))
    }

    @Test
    fun appOriginIsTheCertificateHash() {
        // SHA-256 of an empty certificate, base64url without padding.
        assertEquals("android:apk-key-hash:47DEQpj8HBSa-_TImW-5JCeuQeRkm5NMpJWZG3hSuFU", PasskeyJson.appOrigin(ByteArray(0)))
    }

    @Test
    fun webHosts() {
        assertEquals("login.shop.example", PasskeyJson.webHost("https://login.shop.example:443/path"))
        assertNull(PasskeyJson.webHost("http://shop.example"))
        assertNull(PasskeyJson.webHost("android:apk-key-hash:abc"))
    }

    @Test
    fun pendingSavesAreTakenOnceAndExpire() {
        val save = PendingSave(FillTarget("com.shop", null), "sara", "secret".encodeToByteArray())
        val token = PendingSaves.put(save, now = 1_000)
        assertTrue(PendingSaves.take(token, now = 2_000) === save)
        assertNull(PendingSaves.take(token, now = 2_000))
        val old = PendingSave(FillTarget("com.shop", null), "sara", "secret".encodeToByteArray())
        val oldToken = PendingSaves.put(old, now = 1_000)
        assertNull(PendingSaves.take(oldToken, now = 1_000 + 121_000))
        assertTrue(old.password.all { it == 0.toByte() })
    }
}
