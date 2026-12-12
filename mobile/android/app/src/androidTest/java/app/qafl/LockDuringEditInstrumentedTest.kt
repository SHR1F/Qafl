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
import app.qafl.data.UnlockResult
import app.qafl.data.VaultRef
import java.io.File
import kotlinx.coroutines.runBlocking
import org.junit.After
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith

/**
 * When Qafl locks while an item is being edited, nothing typed into the editor stays in
 * memory, and the next unlock says the changes were not kept. Before, the editor's values
 * (passwords included) outlived the lock.
 */
@RunWith(AndroidJUnit4::class)
class LockDuringEditInstrumentedTest {
    private val app get() = ApplicationProvider.getApplicationContext<QaflApplication>()
    private val instrumentation = InstrumentationRegistry.getInstrumentation()

    private fun openFixture(): VaultRef {
        val file = File(app.filesDir, "lock-during-edit.kdbx")
        instrumentation.context.assets.open("fixtures/Format400.kdbx").use { input ->
            file.outputStream().use { input.copyTo(it) }
        }
        val ref = VaultRef(Uri.fromFile(file).toString(), file.name, "Lock test vault", "This phone")
        app.graph.session.adopt(ref)
        val result = runBlocking { app.graph.session.unlockWithPassword(ref, "t".toByteArray(), null) }
        assertEquals(UnlockResult.Success, result)
        return ref
    }

    private fun waitFor(what: String, condition: () -> Boolean) {
        val until = System.currentTimeMillis() + 10_000
        while (System.currentTimeMillis() < until) {
            var ok = false
            instrumentation.runOnMainSync { ok = condition() }
            if (ok) return
            Thread.sleep(50)
        }
        throw AssertionError("timed out waiting for $what")
    }

    @Test
    fun lockingDropsTheOpenEdit() {
        val ref = openFixture()
        val controller = app.controller
        val id = app.graph.session.open.value!!.items.first().id
        instrumentation.runOnMainSync {
            controller.startEdit(id)
            controller.updateEdit { it.copy(title = "Changed title") }
            controller.openGenerator("Password")
        }
        assertNotNull(controller.edit)

        instrumentation.runOnMainSync { app.graph.session.lock() }
        waitFor("the editor to close") { controller.edit == null }
        instrumentation.runOnMainSync {
            assertTrue(controller.generator.preview.isEmpty())
            assertEquals("Changed title", controller.droppedEdit)
        }

        instrumentation.runOnMainSync { controller.unlockWithPassword(ref, "t".toByteArray()) }
        waitFor("the unlock") { app.graph.session.open.value != null && !controller.unlockWorking }
        instrumentation.runOnMainSync { assertNull(controller.droppedEdit) }
    }

    @Test
    fun lockingWithNoChangesSaysNothing() {
        openFixture()
        val controller = app.controller
        val id = app.graph.session.open.value!!.items.first().id
        instrumentation.runOnMainSync { controller.startEdit(id) }
        instrumentation.runOnMainSync { app.graph.session.lock() }
        waitFor("the editor to close") { controller.edit == null }
        instrumentation.runOnMainSync { assertNull(controller.droppedEdit) }
    }

    @After
    fun lock() {
        instrumentation.runOnMainSync { app.graph.session.lock() }
    }
}
