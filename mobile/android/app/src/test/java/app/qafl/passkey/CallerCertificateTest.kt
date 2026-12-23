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

import android.content.pm.Signature
import android.content.pm.SigningInfo
import org.junit.Assert.assertEquals
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [35])
class CallerCertificateTest {
    @Test
    fun anAppThatChangedItsKeyIsKnownByTheNewOne() {
        val old = Signature(byteArrayOf(1, 1, 1))
        val current = Signature(byteArrayOf(2, 2, 2))
        val signing = SigningInfo()
        shadowOf(signing).setSignatures(arrayOf(current))
        shadowOf(signing).setPastSigningCertificates(arrayOf(old, current))
        assertEquals(current, callerCertificate(signing))
    }
}
