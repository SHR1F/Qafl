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

package app.qafl.core

import java.io.File
import org.junit.Assert.assertArrayEquals
import org.junit.Assert.assertEquals
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Assert.fail
import org.junit.Test

/**
 * The UniFFI bindings against the Rust core built for this computer (JNA loads it from
 * `jna.library.path`, set by the Gradle build). The same calls run on a phone in the
 * instrumented test.
 */
class CoreBindingsTest {
    private val repo = File(System.getProperty("qafl.repoRoot") ?: "../../..")
    private fun fixture(name: String) = File(repo, "tests/data/$name").readBytes()

    @Test
    fun opensAKeePassXcFixture() {
        // Format400.kdbx is a KeePassXC test vault (ChaCha20, Argon2d, password "t").
        val vault = QaflVault.unlock(fixture("Format400.kdbx"), "t".toByteArray(), null, 256uL)
        val items = vault.items()
        assertTrue(items.isNotEmpty())
        assertEquals(items.size.toUInt(), vault.info().itemCount)
        vault.lock()
        assertTrue(vault.isLocked())
    }

    @Test
    fun listSearchAndCopyWithoutSecretsInDisplayData() {
        val vault = QaflVault.unlock(fixture("qafl-core/rust-written.kdbx"), "qafl-core".toByteArray(), null, 256uL)
        val arabic = vault.items().single { it.title == "حساب البنك" }
        assertEquals("ح", arabic.tileLetter)
        assertEquals(listOf(arabic.id), vault.search("حساب", 10u))
        val detail = vault.item(arabic.id)
        val password = detail.fields.single { it.key == "Password" }
        assertTrue(password.protected)
        assertNull(password.value)
        val bytes = vault.fieldValue(arabic.id, "Password")
        assertArrayEquals("bank-pass-123".toByteArray(), bytes)
        bytes.fill(0)
        vault.lock()
        try {
            vault.items()
            fail("a locked vault must refuse")
        } catch (expected: QaflException.Locked) {
        }
    }

    @Test
    fun olderFormatIsNamedNotCorrupt() {
        // NewDatabase.kdbx is KDBX 3.1: the app must say so instead of calling it damaged.
        try {
            QaflVault.unlock(fixture("NewDatabase.kdbx"), "a".toByteArray(), null, 256uL)
            fail("KDBX 3.1 is not supported")
        } catch (expected: QaflException.UnsupportedFormat) {
        }
    }

    @Test
    fun wrongPasswordAndMemoryLimit() {
        try {
            QaflVault.unlock(fixture("qafl-core/rust-written.kdbx"), "wrong".toByteArray(), null, 256uL)
            fail("wrong password must fail")
        } catch (expected: QaflException.WrongKey) {
        }
        val heavy = fixture("KeyFileProtected.kdbx")
        assertEquals(128uL, kdfMemoryMib(heavy))
        try {
            QaflVault.unlock(heavy, "a".toByteArray(), null, 64uL)
            fail("a 128 MiB KDF must be refused under a 64 MiB limit")
        } catch (expected: QaflException.NeedsTooMuchMemory) {
            assertEquals(128uL, expected.requiredMib)
        }
    }

    @Test
    fun biometricRawKeyReopens() {
        val file = fixture("qafl-core/rust-written.kdbx")
        val vault = QaflVault.unlock(file, "qafl-core".toByteArray(), null, 256uL)
        val raw = vault.rawKey()
        assertEquals(32, raw.size)
        val again = QaflVault.unlockWithRawKey(file, raw, 256uL)
        raw.fill(0)
        assertEquals(5, again.items().size)
    }

    @Test
    fun generatorAndCodes() {
        val password = generatePassword(GeneratorOptions(24u, true, true, true, true, true))
        assertEquals(24, password.decodeToString().length)
        password.fill(0)
        assertEquals("482 913", formatCode("482913"))
    }

    private fun loginEdit(title: String, user: String, password: String, url: String) = ItemEdit(
        title = title,
        fields = listOf(
            EditField("UserName", user.encodeToByteArray(), protected = false),
            EditField("Password", password.encodeToByteArray(), protected = true),
        ),
        url = url,
        notes = ByteArray(0),
        otp = ByteArray(0),
        favorite = false,
    )

    @Test
    fun itemHealthUsesCachedSafetyWithoutFullReanalysis() {
        val vault = QaflVault.create("Health", "pw".encodeToByteArray(), 8u, 1u)
        try {
            val idA = vault.createItem("login", null, loginEdit("GitHub", "sara", "123456", "https://github.com"))
            vault.createItem("login", null, loginEdit("Other", "sara", "123456", "https://other.example"))
            val now = 1_800_000_000L

            val before = vault.itemHealth(idA, now)
            assertEquals(PasswordQuality.POOR, before.quality)
            assertEquals(0u, before.reusedWith)
            assertTrue(before.missingCode)

            val report = vault.safety(now)
            assertEquals(1, report.reused.size)

            val cached = vault.itemHealth(idA, now)
            assertEquals(PasswordQuality.POOR, cached.quality)
            assertEquals(1u, cached.reusedWith)
            assertTrue(cached.missingCode)

            vault.updateItem(
                idA,
                loginEdit("GitHub", "sara", "k9#Vq2!xLm7@Rt4\$Wp8^Zs3&Hd6*Fb-Qy5%Nc2+Jg7", "https://github.com"),
            )
            val updated = vault.itemHealth(idA, now)
            assertEquals(PasswordQuality.EXCELLENT, updated.quality)
            assertEquals(0u, updated.reusedWith)
        } finally {
            vault.lock()
        }
    }

    @Test
    fun readsAndAutofillDoNotWaitForSafety() {
        val vault = QaflVault.create("Concurrent", "pw".encodeToByteArray(), 8u, 1u)
        try {
            var firstId = ""
            for (i in 0 until 150) {
                val id = vault.createItem(
                    "login",
                    null,
                    loginEdit("Site $i", "sara$i", "pattern-$i-xQ9!mZ$i", "https://login.site$i.example"),
                )
                if (firstId.isEmpty()) firstId = id
            }
            val now = 1_800_000_000L
            var safetyCount = 0u
            var safetyError: Throwable? = null
            val safetyThread = Thread {
                try {
                    safetyCount = vault.safety(now).eligible
                } catch (t: Throwable) {
                    safetyError = t
                }
            }
            safetyThread.start()
            repeat(10) {
                assertEquals(150, vault.items().size)
                assertTrue(vault.search("Site 10", 20u).isNotEmpty())
                assertEquals(firstId, vault.item(firstId).summary.id)
                val pw = vault.fieldValue(firstId, "Password")
                assertTrue(pw.isNotEmpty())
                pw.fill(0)
                assertEquals(listOf(firstId), vault.matchesForHost("login.site0.example"))
                vault.itemHealth(firstId, now)
            }
            safetyThread.join(30_000)
            assertNull(safetyError)
            assertEquals(150u, safetyCount)
        } finally {
            vault.lock()
        }
    }
}
