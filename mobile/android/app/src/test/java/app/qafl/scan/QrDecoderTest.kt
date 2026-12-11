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

package app.qafl.scan

import com.google.zxing.BarcodeFormat
import com.google.zxing.qrcode.QRCodeWriter
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Test

class QrDecoderTest {
    private val text = "otpauth://totp/Lumen%20Bank:sara?secret=JBSWY3DPEHPK3PXP&issuer=Lumen%20Bank"

    private fun matrix(size: Int = 300) = QRCodeWriter().encode(text, BarcodeFormat.QR_CODE, size, size)

    @Test
    fun readsAPicture() {
        val m = matrix()
        val pixels = IntArray(m.width * m.height) { i -> if (m[i % m.width, i / m.width]) 0xFF000000.toInt() else 0xFFFFFFFF.toInt() }
        assertEquals(text, QrDecoder.decodePixels(pixels, m.width, m.height)?.decodeToString())
    }

    @Test
    fun readsACameraFrameWithAWideRowStride() {
        val m = matrix()
        val stride = m.width + 64
        val y = ByteArray(stride * m.height) { 0xFF.toByte() }
        for (row in 0 until m.height) for (col in 0 until m.width) if (m[col, row]) y[row * stride + col] = 0
        assertEquals(text, QrDecoder.decodeLuminance(y, m.width, m.height, stride)?.decodeToString())
    }

    @Test
    fun readsALightOnDarkCode() {
        val m = matrix()
        val y = ByteArray(m.width * m.height) { i -> if (m[i % m.width, i / m.width]) 0xFF.toByte() else 0 }
        assertEquals(text, QrDecoder.decodeLuminance(y, m.width, m.height)?.decodeToString())
    }

    @Test
    fun blankFramesFindNothing() {
        assertNull(QrDecoder.decodeLuminance(ByteArray(200 * 200) { 0x7F }, 200, 200))
    }
}
