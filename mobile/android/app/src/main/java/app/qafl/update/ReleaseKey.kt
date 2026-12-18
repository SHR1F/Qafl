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

import java.util.Base64

/**
 * Pinned Qafl release-signing Ed25519 public key (raw 32 bytes), matching
 * `docs/security/qafl-release-key.pem` and `src/gui/qafl/updater/QaflReleaseKey.h`.
 */
object ReleaseKey {
    /** Standard ASN.1 SubjectPublicKeyInfo prefix for an Ed25519 public key (OID 1.3.101.112). */
    private val ED25519_SPKI_PREFIX = byteArrayOf(
        0x30, 0x2a, 0x30, 0x05, 0x06, 0x03, 0x2b, 0x65, 0x70, 0x03, 0x21, 0x00,
    )

    /** Raw 32-byte Ed25519 public key (base64: In1OnUAwtI+++WkD3pC4gS2fJcecG+aDIFHZjAy5NLs=). */
    val PUBLIC_KEY: ByteArray = byteArrayOf(
        0x22.toByte(), 0x7d.toByte(), 0x4e.toByte(), 0x9d.toByte(),
        0x40.toByte(), 0x30.toByte(), 0xb4.toByte(), 0x8f.toByte(),
        0xbe.toByte(), 0xf9.toByte(), 0x69.toByte(), 0x03.toByte(),
        0xde.toByte(), 0x90.toByte(), 0xb8.toByte(), 0x81.toByte(),
        0x2d.toByte(), 0x9f.toByte(), 0x25.toByte(), 0xc7.toByte(),
        0x9c.toByte(), 0x1b.toByte(), 0xe6.toByte(), 0x83.toByte(),
        0x20.toByte(), 0x51.toByte(), 0xd9.toByte(), 0x8c.toByte(),
        0x0c.toByte(), 0xb9.toByte(), 0x34.toByte(), 0xbb.toByte(),
    )

    /** Extracts the raw 32-byte Ed25519 public key from a SubjectPublicKeyInfo PEM block. */
    fun parseEd25519PublicKeyPem(pem: String): ByteArray {
        val body = pem.lineSequence()
            .map { it.trim() }
            .filter { it.isNotEmpty() && !it.startsWith("-----") }
            .joinToString("")
        val der = Base64.getDecoder().decode(body)
        require(der.size == ED25519_SPKI_PREFIX.size + 32) {
            "Unexpected Ed25519 SPKI DER length: ${der.size}"
        }
        for (i in ED25519_SPKI_PREFIX.indices) {
            require(der[i] == ED25519_SPKI_PREFIX[i]) { "Unexpected Ed25519 SPKI DER header" }
        }
        return der.copyOfRange(ED25519_SPKI_PREFIX.size, der.size)
    }
}
