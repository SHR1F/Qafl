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

import androidx.test.ext.junit.runners.AndroidJUnit4
import androidx.test.platform.app.InstrumentationRegistry
import app.qafl.core.QaflException
import app.qafl.core.QaflVault
import org.junit.Assert.assertEquals
import org.junit.Assert.assertTrue
import org.junit.Assert.fail
import org.junit.Test
import org.junit.runner.RunWith

/** MOBILE.md §9, M1: a KeePassXC fixture opens through the bindings on a phone. */
@RunWith(AndroidJUnit4::class)
class CoreInstrumentedTest {
    private fun fixture(name: String): ByteArray =
        InstrumentationRegistry.getInstrumentation().context.assets.open("fixtures/$name").use { it.readBytes() }

    @Test
    fun opensKeePassXcFixtures() {
        val vault = QaflVault.unlock(fixture("Format400.kdbx"), "t".toByteArray(), null, 256uL)
        assertTrue(vault.items().isNotEmpty())
        vault.lock()

        val rust = QaflVault.unlock(fixture("qafl-core/rust-written.kdbx"), "qafl-core".toByteArray(), null, 256uL)
        assertEquals(5, rust.items().size)
        val saved = rust.save()
        val reopened = QaflVault.unlock(saved, "qafl-core".toByteArray(), null, 256uL)
        assertEquals(5, reopened.items().size)
    }

    @Test
    fun refusesAHeavyKdfBeforeDeriving() {
        try {
            QaflVault.unlock(fixture("KeyFileProtected.kdbx"), "a".toByteArray(), null, 64uL)
            fail("must refuse")
        } catch (expected: QaflException.NeedsTooMuchMemory) {
            assertEquals(128uL, expected.requiredMib)
        }
    }
}
