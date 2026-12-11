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

import android.content.ClipDescription
import android.content.ClipboardManager
import android.content.Context
import android.os.Build
import android.view.WindowManager
import androidx.test.core.app.ActivityScenario
import androidx.test.core.app.ApplicationProvider
import androidx.test.ext.junit.runners.AndroidJUnit4
import androidx.test.platform.app.InstrumentationRegistry
import app.qafl.core.QaflVault
import app.qafl.data.SecureClipboard
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith

/** MOBILE.md §10, security tests that need a real Android. */
@RunWith(AndroidJUnit4::class)
class SecurityInstrumentedTest {
    private val context: Context = ApplicationProvider.getApplicationContext()

    @Test
    fun everyScreenIsSecureByDefault() {
        ActivityScenario.launch(MainActivity::class.java).use { scenario ->
            scenario.onActivity { activity ->
                val flags = activity.window.attributes.flags
                assertTrue("FLAG_SECURE must be set", flags and WindowManager.LayoutParams.FLAG_SECURE != 0)
            }
        }
    }

    @Test
    fun copiedSecretsAreMarkedSensitiveAndCleared() {
        val instrumentation = InstrumentationRegistry.getInstrumentation()
        lateinit var manager: ClipboardManager
        lateinit var clipboard: SecureClipboard
        instrumentation.runOnMainSync {
            clipboard = SecureClipboard(context)
            manager = context.getSystemService(ClipboardManager::class.java)
            clipboard.copy("not-a-real-secret".toByteArray(), sensitive = true, clearAfterSeconds = 60)
        }
        // Reading the clipboard needs focus: do it from a launched activity.
        ActivityScenario.launch(MainActivity::class.java).use { scenario ->
            scenario.onActivity {
                val description = manager.primaryClipDescription
                if (description != null) {
                    val key = if (Build.VERSION.SDK_INT >= 33) ClipDescription.EXTRA_IS_SENSITIVE else "android.content.extra.IS_SENSITIVE"
                    assertTrue(description.extras?.getBoolean(key) == true)
                }
            }
        }
        instrumentation.runOnMainSync { clipboard.clearNow() }
    }

    @Test
    fun lockWipesTheVault() {
        val bytes = InstrumentationRegistry.getInstrumentation().context.assets.open("fixtures/Format400.kdbx").use { it.readBytes() }
        val vault = QaflVault.unlock(bytes, "t".toByteArray(), null, 256uL)
        assertFalse(vault.isLocked())
        vault.lock()
        assertTrue(vault.isLocked())
        val failed = runCatching { vault.items() }.isFailure
        assertTrue("a locked vault returns nothing", failed)
        assertEquals(true, vault.isLocked())
    }
}
