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

import android.net.Uri
import androidx.test.core.app.ApplicationProvider
import androidx.test.ext.junit.runners.AndroidJUnit4
import androidx.test.platform.app.InstrumentationRegistry
import app.qafl.data.SecureClipboard
import app.qafl.data.UnlockResult
import app.qafl.data.VaultFiles
import app.qafl.data.VaultRef
import app.qafl.data.VaultSession
import java.io.File
import kotlinx.coroutines.ExperimentalCoroutinesApi
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.test.StandardTestDispatcher
import kotlinx.coroutines.test.TestScope
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith

/**
 * Unlock hands the vault to the screens as soon as the item list is ready; the
 * Safety check (which hashes every password) runs afterwards. With the large vault
 * it used to add a whole extra step to every unlock.
 */
@OptIn(ExperimentalCoroutinesApi::class)
@RunWith(AndroidJUnit4::class)
class UnlockBeforeSafetyTest {
    @Test
    fun theListIsOpenBeforeSafetyRuns() {
        val context = ApplicationProvider.getApplicationContext<android.content.Context>()
        val background = TestScope(StandardTestDispatcher())
        val session = VaultSession(context, VaultFiles(context), SecureClipboard(context), background)
        val file = File(context.filesDir, "large-640-session.kdbx")
        InstrumentationRegistry.getInstrumentation().context.assets.open("large/large-640.kdbx").use { input ->
            file.outputStream().use { input.copyTo(it) }
        }
        val ref = VaultRef(Uri.fromFile(file).toString(), file.name, "Large test vault", "This phone")

        val result = runBlocking { session.unlockWithPassword(ref, "large".toByteArray(), null) }

        assertEquals(UnlockResult.Success, result)
        val open = session.open.value
        assertNotNull(open)
        assertTrue(open!!.items.size >= 640)
        assertNull("Safety must not hold up the unlock", open.safety)

        background.testScheduler.advanceUntilIdle()
        val report = session.open.value?.safety
        assertNotNull("Safety runs once the list is open", report)
        assertTrue(report!!.attention.toInt() in 300..420)
        session.forget(ref)
    }
}
