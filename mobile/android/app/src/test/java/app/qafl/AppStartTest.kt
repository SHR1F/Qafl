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

package app.qafl

import android.os.Looper
import androidx.test.core.app.ApplicationProvider
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.Shadows.shadowOf
import org.robolectric.annotation.Config

/** The real application starts with no exception (no vault is involved). */
@RunWith(RobolectricTestRunner::class)
@Config(sdk = [35], application = QaflApplication::class)
class AppStartTest {
    @Test
    fun startsCleanly() {
        val app = ApplicationProvider.getApplicationContext<QaflApplication>()
        assertNotNull(app.graph)
        assertNotNull(app.controller)
        // A coroutine that fails during start-up fails this test with its own stack trace.
        shadowOf(Looper.getMainLooper()).idle()
        assertNull(app.graph.session.open.value)
    }
}
