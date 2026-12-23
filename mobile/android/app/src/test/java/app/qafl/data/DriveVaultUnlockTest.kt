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

package app.qafl.data

import android.app.Activity
import android.content.Context
import android.content.Intent
import android.net.Uri
import android.provider.DocumentsContract
import androidx.core.content.IntentCompat
import androidx.test.core.app.ApplicationProvider
import app.qafl.CreatePersistableDocument
import app.qafl.OpenPersistableDocument
import app.qafl.R
import app.qafl.core.ItemEdit
import app.qafl.core.QaflVault
import java.io.File
import java.io.IOException
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.async
import kotlinx.coroutines.awaitAll
import kotlinx.coroutines.cancel
import kotlinx.coroutines.runBlocking
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [35])
class DriveVaultUnlockTest {
    private class FakeVaultFiles(context: Context) : VaultFiles(context) {
        val store = mutableMapOf<String, ByteArray>()
        val persisted = mutableSetOf<String>()
        val readErrors = mutableMapOf<String, ArrayDeque<Exception>>()
        var readAttempts = 0
        var writeDelayMs = 0L

        /** The next write stops after this many bytes, as when the connection drops halfway. */
        var cutNextWriteAt: Int? = null

        override fun hasPersistedPermission(uri: String): Boolean = uri in persisted

        override fun canOpenRead(uri: String): Boolean = uri in store && readErrors[uri].isNullOrEmpty()

        override fun read(uri: String): ByteArray {
            readAttempts++
            val err = readErrors[uri]?.removeFirstOrNull()
            if (err != null) throw err
            return store[uri]?.copyOf() ?: throw IOException("not reachable: $uri")
        }

        override fun writeChecked(uri: String, bytes: ByteArray) {
            if (writeDelayMs > 0L) Thread.sleep(writeDelayMs)
            cutNextWriteAt?.let {
                cutNextWriteAt = null
                store[uri] = bytes.copyOf(it)
                throw IOException("connection lost")
            }
            store[uri] = bytes.copyOf()
        }

        override fun displayName(uri: Uri): String? = uri.lastPathSegment
    }

    private fun sampleVaultBytes(name: String = "Personal", password: String = "secret"): ByteArray {
        val vault = QaflVault.create(name, password.encodeToByteArray(), 8u, 1u)
        return try {
            vault.save()
        } finally {
            vault.lock()
            vault.destroy()
        }
    }

    @Test
    fun unlockRetriesTransientCloudReadFailuresWithBackoff() = runBlocking {
        val context = ApplicationProvider.getApplicationContext<Context>()
        val files = FakeVaultFiles(context)
        val uri = "content://com.google.android.apps.docs.storage/document/acc%3D1%3Bdoc%3D100"
        files.store[uri] = sampleVaultBytes()
        files.persisted += uri
        files.readErrors[uri] = ArrayDeque(
            listOf(IOException("Drive waking up 1"), IOException("Drive waking up 2")),
        )
        val waits = mutableListOf<Long>()
        val bg = CoroutineScope(SupervisorJob() + Dispatchers.Default)
        val io = CoroutineScope(SupervisorJob() + Dispatchers.IO)
        val session = VaultSession(
            context = context,
            files = files,
            clipboard = SecureClipboard(context),
            background = bg,
            io = io,
            readBackoffsMs = VaultFiles.READ_BACKOFFS_MS,
            readWait = { waits += it },
        )
        try {
            val ref = VaultRef(uri, "Personal.kdbx", "Personal", "Google Drive")
            val result = session.unlockWithPassword(ref, "secret".encodeToByteArray(), null)
            assertEquals(UnlockResult.Success, result)
            assertEquals(3, files.readAttempts)
            assertEquals(listOf(300L, 900L), waits)
            assertNull(session.open.value?.banner)
            assertTrue(session.saver.hasOfflineCopy(uri))
            assertFalse(session.saver.hasPendingEdits(uri))
        } finally {
            session.lock()
            bg.cancel()
            io.cancel()
        }
    }

    @Test
    fun unlockFallsBackToLastReadOfflineCopyAndPreservesPendingEdits() = runBlocking {
        val context = ApplicationProvider.getApplicationContext<Context>()
        val files = FakeVaultFiles(context)
        val uri = "content://com.google.android.apps.docs.storage/document/acc%3D1%3Bdoc%3D200"
        val originalBytes = sampleVaultBytes()
        files.store[uri] = originalBytes
        files.persisted += uri
        val bg = CoroutineScope(SupervisorJob() + Dispatchers.Default)
        val io = CoroutineScope(SupervisorJob() + Dispatchers.IO)
        val session = VaultSession(
            context = context,
            files = files,
            clipboard = SecureClipboard(context),
            background = bg,
            io = io,
            readBackoffsMs = VaultFiles.READ_BACKOFFS_MS,
            readWait = {},
        )
        try {
            val ref = VaultRef(uri, "Personal.kdbx", "Personal", "Google Drive")
            assertEquals(UnlockResult.Success, session.unlockWithPassword(ref, "secret".encodeToByteArray(), null))
            assertTrue("Read-only unlock should cache an encrypted offline copy", session.saver.hasOfflineCopy(uri))
            session.lock()

            // Simulate Drive becoming unreachable after an update.
            files.store.remove(uri)
            assertEquals(UnlockResult.Success, session.unlockWithPassword(ref, "secret".encodeToByteArray(), null))
            assertEquals(VaultBanner.OfflineCopy, session.open.value?.banner)

            // Make an edit while offline: goes to offline copy + pending marker.
            val editResult = session.change { vault ->
                vault.createItem(
                    "login",
                    null,
                    ItemEdit("Offline Item", emptyList(), "https://example.com", ByteArray(0), ByteArray(0), false),
                )
            }
            assertNotNull(editResult)
            assertEquals(SaveOutcome.OfflineOnly, editResult!!.second)
            assertTrue(session.saver.hasPendingEdits(uri))

            // cacheReadCopy must never clobber an offline copy with unsynced edits.
            session.saver.cacheReadCopy(uri, originalBytes)
            assertFalse(session.saver.readOfflineCopy(uri)!!.contentEquals(originalBytes))
            session.lock()

            // When Drive is reachable again, unlock merges and syncs the offline edit.
            files.store[uri] = originalBytes
            assertEquals(UnlockResult.Success, session.unlockWithPassword(ref, "secret".encodeToByteArray(), null))
            assertTrue(session.open.value!!.items.any { it.title == "Offline Item" })
            assertFalse(session.saver.hasPendingEdits(uri))
        } finally {
            session.lock()
            bg.cancel()
            io.cancel()
        }
    }

    @Test
    fun unlockReturnsPermissionLostImmediatelyWhenPersistedGrantIsGone() = runBlocking {
        val context = ApplicationProvider.getApplicationContext<Context>()
        val files = FakeVaultFiles(context)
        val uri = "content://com.google.android.apps.docs.storage/document/acc%3D1%3Bdoc%3Drevoked"
        files.readErrors[uri] = ArrayDeque(listOf(SecurityException("Permission Denial")))
        val waits = mutableListOf<Long>()
        val bg = CoroutineScope(SupervisorJob() + Dispatchers.Default)
        val io = CoroutineScope(SupervisorJob() + Dispatchers.IO)
        val session = VaultSession(
            context = context,
            files = files,
            clipboard = SecureClipboard(context),
            background = bg,
            io = io,
            readBackoffsMs = VaultFiles.READ_BACKOFFS_MS,
            readWait = { waits += it },
        )
        try {
            val ref = VaultRef(uri, "Personal.kdbx", "Personal", "Google Drive")
            val result = session.unlockWithPassword(ref, "secret".encodeToByteArray(), null)
            assertEquals(UnlockResult.PermissionLost, result)
            assertEquals(1, files.readAttempts)
            assertTrue("Should not sleep/retry when persisted permission is already gone", waits.isEmpty())
            assertEquals(
                context.getString(R.string.error_permission_lost),
                result.errorMessage(context, usesKeyFile = false),
            )
        } finally {
            session.lock()
            bg.cancel()
            io.cancel()
        }
    }

    @Test
    fun relinkReplacesUriKeepingNameSettingsBiometricAliasAndOfflineCopy() {
        val context = ApplicationProvider.getApplicationContext<Context>()
        val files = FakeVaultFiles(context)
        val oldUri = "content://com.google.android.apps.docs.storage/document/old-doc"
        val newUri = "content://com.google.android.apps.docs.storage/document/new-doc"
        val oldRef = VaultRef(
            uri = oldUri,
            fileName = "Personal.kdbx",
            name = "Family Vault",
            place = "Google Drive",
            usesKeyFile = true,
            lastOpenedMillis = 123_456L,
        )
        files.remember(oldRef)

        val biometric = BiometricKeys(context)
        val oldAlias = biometric.resolvedAlias(oldUri)
        biometric.notePasswordUnlock(oldUri, nowMillis = 1_000_000L)
        File(File(context.noBackupFilesDir, "biometric").apply { mkdirs() }, oldAlias)
            .writeBytes(byteArrayOf(1, 2, 3, 4))

        val bg = CoroutineScope(SupervisorJob() + Dispatchers.Default)
        val io = CoroutineScope(SupervisorJob() + Dispatchers.IO)
        val session = VaultSession(context, files, SecureClipboard(context), background = bg, io = io)
        try {
            val offlineBytes = sampleVaultBytes("Family Vault")
            session.saver.cacheReadCopy(oldUri, offlineBytes)

            val updated = session.relink(oldUri, Uri.parse(newUri), VaultFiles.DEFAULT_PERSIST_FLAGS, biometric)
            assertEquals(newUri, updated.uri)
            assertEquals("Family Vault", updated.name)
            assertTrue(updated.usesKeyFile)
            assertEquals(123_456L, updated.lastOpenedMillis)
            assertEquals(listOf(newUri), files.known().map { it.uri })
            assertEquals(newUri, session.selected.value?.uri)

            // Biometric alias and password-due schedule survive the URI change.
            assertEquals(oldAlias, biometric.resolvedAlias(newUri))
            assertFalse(biometric.passwordDue(newUri, days = 14, nowMillis = 1_000_000L + 1_000L))
            assertTrue(File(File(context.noBackupFilesDir, "biometric"), biometric.resolvedAlias(newUri)).exists())

            // Offline copy migrates from oldUri to newUri.
            assertFalse(session.saver.hasOfflineCopy(oldUri))
            assertTrue(session.saver.hasOfflineCopy(newUri))
            assertTrue(session.saver.readOfflineCopy(newUri)!!.contentEquals(offlineBytes))
        } finally {
            session.lock()
            bg.cancel()
            io.cancel()
        }
    }

    @Test
    fun documentPickerContractsRequestPersistableGrantAndInitialUri() {
        val context = ApplicationProvider.getApplicationContext<Context>()
        val initial = Uri.parse("content://com.google.android.apps.docs.storage/document/abc")
        val openContract = OpenPersistableDocument()
        val openIntent = openContract.createIntent(context, initial)
        assertEquals(Intent.ACTION_OPEN_DOCUMENT, openIntent.action)
        assertTrue(openIntent.categories.contains(Intent.CATEGORY_OPENABLE))
        assertTrue((openIntent.flags and Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION) != 0)
        assertTrue((openIntent.flags and Intent.FLAG_GRANT_READ_URI_PERMISSION) != 0)
        assertTrue((openIntent.flags and Intent.FLAG_GRANT_WRITE_URI_PERMISSION) != 0)
        assertEquals(
            initial,
            IntentCompat.getParcelableExtra(openIntent, DocumentsContract.EXTRA_INITIAL_URI, Uri::class.java),
        )

        val resultIntent = Intent().setData(initial).addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION)
        assertEquals(initial to Intent.FLAG_GRANT_READ_URI_PERMISSION, openContract.parseResult(Activity.RESULT_OK, resultIntent))
        assertNull(openContract.parseResult(Activity.RESULT_CANCELED, resultIntent))

        val createContract = CreatePersistableDocument()
        val createIntent = createContract.createIntent(context, "Personal.kdbx")
        assertEquals(Intent.ACTION_CREATE_DOCUMENT, createIntent.action)
        assertTrue(createIntent.categories.contains(Intent.CATEGORY_OPENABLE))
        assertTrue((createIntent.flags and Intent.FLAG_GRANT_PERSISTABLE_URI_PERMISSION) != 0)
        assertEquals("Personal.kdbx", createIntent.getStringExtra(Intent.EXTRA_TITLE))
    }

    @Test
    fun interruptedWriteIsRepairedFromTheOfflineCopy() = runBlocking {
        val context = ApplicationProvider.getApplicationContext<Context>()
        val files = FakeVaultFiles(context)
        val uri = "content://com.google.android.apps.docs.storage/document/acc%3D1%3Bdoc%3D400"
        files.store[uri] = sampleVaultBytes()
        files.persisted += uri
        val bg = CoroutineScope(SupervisorJob() + Dispatchers.Default)
        val io = CoroutineScope(SupervisorJob() + Dispatchers.IO)
        val session = VaultSession(context, files, SecureClipboard(context), background = bg, io = io, readWait = {})
        val ref = VaultRef(uri, "Personal.kdbx", "Personal", "Google Drive")
        suspend fun unlock(password: String = "secret") =
            session.unlockWithPassword(ref, password.encodeToByteArray(), null)
        suspend fun add(title: String) = session.change { vault ->
            vault.createItem(
                "login",
                null,
                ItemEdit(title, emptyList(), "https://example.com", ByteArray(0), ByteArray(0), false),
            )
        }!!.second
        fun titlesInFile(): List<String> {
            val vault = QaflVault.unlock(files.store.getValue(uri), "secret".encodeToByteArray(), null, 64u)
            return try {
                vault.items().map { it.title }
            } finally {
                vault.lock()
                vault.destroy()
            }
        }
        try {
            assertEquals(UnlockResult.Success, unlock())

            // Cut inside the vault's data, inside its header, and before the first byte.
            for ((step, cut) in listOf(400, 40, 0).withIndex()) {
                files.cutNextWriteAt = cut
                assertEquals(SaveOutcome.OfflineOnly, add("Cut $step"))
                assertEquals(cut, files.store.getValue(uri).size)
                session.lock()

                assertEquals(UnlockResult.WrongKey, unlock("not the password"))
                assertEquals(UnlockResult.Success, unlock())
                assertTrue(session.open.value!!.items.any { it.title == "Cut $step" })
                assertNull("The file is whole again, so no banner", session.open.value?.banner)
                assertFalse(session.saver.hasPendingEdits(uri))
                assertTrue(titlesInFile().contains("Cut $step"))
            }

            // Without a lock in between, the next save puts the file right.
            files.cutNextWriteAt = 400
            assertEquals(SaveOutcome.OfflineOnly, add("Fourth"))
            assertTrue(add("Fifth") is SaveOutcome.Saved)
            assertTrue(titlesInFile().containsAll(listOf("Fourth", "Fifth")))

            // A file that someone else damaged is never written over.
            val damaged = files.store.getValue(uri).copyOf(400)
            files.store[uri] = damaged
            assertEquals(SaveOutcome.Conflict, add("Sixth"))
            assertTrue(files.store.getValue(uri).contentEquals(damaged))
            session.lock()
            assertEquals(UnlockResult.Damaged, unlock())
        } finally {
            session.lock()
            bg.cancel()
            io.cancel()
        }
    }

    /** A session on one vault in [files], and helpers that edit it and read what the file holds. */
    private inner class EditedVault(val files: FakeVaultFiles, doc: Int) {
        val uri = "content://com.google.android.apps.docs.storage/document/acc%3D1%3Bdoc%3D$doc"
        val bg = CoroutineScope(SupervisorJob() + Dispatchers.Default)
        val io = CoroutineScope(SupervisorJob() + Dispatchers.IO)
        private val context = ApplicationProvider.getApplicationContext<Context>()
        val session = VaultSession(context, files, SecureClipboard(context), background = bg, io = io, readWait = {})
        val ref = VaultRef(uri, "Personal.kdbx", "Personal", "Google Drive")

        init {
            files.persisted += uri
        }

        suspend fun unlock(password: String) = session.unlockWithPassword(ref, password.encodeToByteArray(), null)

        suspend fun add(title: String, then: () -> Unit = {}) = session.change { vault ->
            vault.createItem(
                "login",
                null,
                ItemEdit(title, emptyList(), "https://example.com", ByteArray(0), ByteArray(0), false),
            ).also { then() }
        }

        fun titlesInFile(password: String): List<String> {
            val vault = QaflVault.unlock(files.store.getValue(uri), password.encodeToByteArray(), null, 64u)
            return try {
                vault.items().map { it.title }
            } finally {
                vault.lock()
                vault.destroy()
            }
        }

        fun close() {
            session.lock()
            session.saver.forget(uri)
            bg.cancel()
            io.cancel()
        }
    }

    @Test
    fun editsFromBeforeAPasswordChangeWaitForTheOldPassword() = runBlocking {
        val v = EditedVault(FakeVaultFiles(ApplicationProvider.getApplicationContext()), 500)
        val session = v.session
        try {
            v.files.store[v.uri] = sampleVaultBytes(password = "old")
            assertEquals(UnlockResult.Success, v.unlock("old"))
            // Edited out of reach of the file, whose password changes on another device meanwhile.
            v.files.store.remove(v.uri)
            assertEquals(SaveOutcome.OfflineOnly, v.add("Made on the phone")!!.second)
            session.lock()
            v.files.store[v.uri] = sampleVaultBytes(password = "new")

            assertEquals(UnlockResult.Success, v.unlock("new"))
            assertTrue(session.open.value!!.oldPasswordEdits)
            // Saves go to the file as usual, and leave the waiting edits alone.
            assertTrue(v.add("Made later")!!.second is SaveOutcome.Saved)
            session.lock()
            assertEquals(UnlockResult.Success, v.unlock("new"))
            assertTrue(session.open.value!!.oldPasswordEdits)

            assertEquals(UnlockResult.WrongKey, session.bringInOldEdits("wrong".encodeToByteArray(), null))
            assertTrue(session.open.value!!.oldPasswordEdits)
            assertEquals(UnlockResult.Success, session.bringInOldEdits("old".encodeToByteArray(), null))
            assertFalse(session.open.value!!.oldPasswordEdits)
            assertTrue(session.saver.oldPasswordCopies(v.uri).isEmpty())
            assertTrue(v.titlesInFile("new").containsAll(listOf("Made on the phone", "Made later")))
        } finally {
            v.close()
        }
    }

    @Test
    fun editsFromBeforeAPasswordChangeCanBeDeleted() = runBlocking {
        val v = EditedVault(FakeVaultFiles(ApplicationProvider.getApplicationContext()), 501)
        try {
            v.files.store[v.uri] = sampleVaultBytes(password = "old")
            assertEquals(UnlockResult.Success, v.unlock("old"))
            v.files.store.remove(v.uri)
            v.add("Made on the phone")
            v.session.lock()
            v.files.store[v.uri] = sampleVaultBytes(password = "new")
            assertEquals(UnlockResult.Success, v.unlock("new"))
            assertTrue(v.session.open.value!!.oldPasswordEdits)
            v.session.deleteOldEdits()
            assertFalse(v.session.open.value!!.oldPasswordEdits)
            assertTrue(v.session.saver.oldPasswordCopies(v.uri).isEmpty())
        } finally {
            v.close()
        }
    }

    @Test
    fun lockingRightAfterAnEditKeepsTheEdit() = runBlocking {
        val v = EditedVault(FakeVaultFiles(ApplicationProvider.getApplicationContext()), 502)
        try {
            v.files.store[v.uri] = sampleVaultBytes()
            assertEquals(UnlockResult.Success, v.unlock("secret"))
            val vault = v.session.open.value!!.vault
            // The screen goes off between the edit and its save.
            val saved = v.add("Last second") { v.session.lock() }!!.second
            assertTrue("$saved", saved is SaveOutcome.Saved)
            assertNull(v.session.open.value)
            assertTrue("The vault is wiped once the edit is stored", vault.isLocked())
            assertTrue(v.titlesInFile("secret").contains("Last second"))
        } finally {
            v.close()
        }
    }

    @Test
    fun concurrentSavesSerializeWithoutCorruptingOfflineCopy() = runBlocking {
        val context = ApplicationProvider.getApplicationContext<Context>()
        val files = FakeVaultFiles(context)
        val uri = "content://com.google.android.apps.docs.storage/document/acc%3D1%3Bdoc%3D300"
        files.store[uri] = sampleVaultBytes()
        files.persisted += uri
        files.writeDelayMs = 10L
        val bg = CoroutineScope(SupervisorJob() + Dispatchers.Default)
        val io = CoroutineScope(SupervisorJob() + Dispatchers.IO)
        val session = VaultSession(context, files, SecureClipboard(context), background = bg, io = io, readWait = {})
        try {
            val ref = VaultRef(uri, "Personal.kdbx", "Personal", "Google Drive")
            assertEquals(UnlockResult.Success, session.unlockWithPassword(ref, "secret".encodeToByteArray(), null))
            val outcomes = (1..4).map { async { session.save() } }.awaitAll()
            assertTrue(outcomes.all { it is SaveOutcome.Saved })
            val offline = session.saver.readOfflineCopy(uri)
            assertNotNull(offline)
            val reopened = QaflVault.unlock(offline!!, "secret".encodeToByteArray(), null, 64u)
            reopened.lock()
            reopened.destroy()
        } finally {
            session.lock()
            bg.cancel()
            io.cancel()
        }
    }
}
