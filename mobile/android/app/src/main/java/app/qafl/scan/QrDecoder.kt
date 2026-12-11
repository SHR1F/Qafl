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
import com.google.zxing.BinaryBitmap
import com.google.zxing.DecodeHintType
import com.google.zxing.LuminanceSource
import com.google.zxing.NotFoundException
import com.google.zxing.PlanarYUVLuminanceSource
import com.google.zxing.RGBLuminanceSource
import com.google.zxing.ReaderException
import com.google.zxing.common.HybridBinarizer
import com.google.zxing.qrcode.QRCodeReader
import java.util.EnumMap

/**
 * Finds a QR code in a camera frame or a picture, on the phone (MOBILE.md §5.4: the
 * image never leaves the phone and is not kept). Returns the code's text as UTF-8 bytes,
 * so the caller can wipe it once Rust has read it.
 */
object QrDecoder {
    private val hints: Map<DecodeHintType, Any> = EnumMap<DecodeHintType, Any>(DecodeHintType::class.java).apply {
        put(DecodeHintType.POSSIBLE_FORMATS, listOf(BarcodeFormat.QR_CODE))
        put(DecodeHintType.TRY_HARDER, true)
        put(DecodeHintType.CHARACTER_SET, "UTF-8")
    }

    /** A camera frame's luminance (Y) plane. [rowStride] may be wider than [width]. */
    fun decodeLuminance(y: ByteArray, width: Int, height: Int, rowStride: Int = width): ByteArray? {
        val source = PlanarYUVLuminanceSource(y, rowStride, height, 0, 0, width, height, false)
        return decode(source) ?: decode(source.invert())
    }

    /** ARGB pixels of a picture. */
    fun decodePixels(pixels: IntArray, width: Int, height: Int): ByteArray? {
        val source = RGBLuminanceSource(width, height, pixels)
        return decode(source) ?: decode(source.invert())
    }

    private fun decode(source: LuminanceSource): ByteArray? = try {
        val result = QRCodeReader().decode(BinaryBitmap(HybridBinarizer(source)), hints)
        result.text?.takeIf { it.isNotEmpty() }?.encodeToByteArray()
    } catch (_: NotFoundException) {
        null
    } catch (_: ReaderException) {
        null
    }
}
