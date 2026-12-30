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

package app.qafl.ui

import android.content.Context
import android.net.Uri
import androidx.test.core.app.ApplicationProvider
import app.qafl.R
import app.qafl.core.EditField
import app.qafl.core.ItemEdit
import app.qafl.core.QaflVault
import app.qafl.core.SafetyView
import app.qafl.data.AppGraph
import app.qafl.data.BiometricKeys
import app.qafl.data.SecureClipboard
import app.qafl.data.VaultFiles
import app.qafl.data.VaultRef
import app.qafl.data.VaultSession
import java.io.IOException
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.SupervisorJob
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
class AppControllerReviewFixesTest {
    private class FakeFiles(context: Context) : VaultFiles(context) {
        val store = mutableMapOf<String, ByteArray>()
        val persisted = mutableSetOf<String>()
        val keyFiles = mutableMapOf<String, ByteArray>()
        val keyFileErrors = mutableMapOf<String, Exception>()
        val names = mutableMapOf<String, String>()

        override fun hasPersistedPermission(uri: String): Boolean = uri in persisted

        override fun canOpenRead(uri: String): Boolean = uri in store && uri in persisted

        override fun read(uri: String): ByteArray =
            store[uri]?.copyOf() ?: throw IOException("unreachable: $uri")

        override fun writeChecked(uri: String, bytes: ByteArray) {
            store[uri] = bytes.copyOf()
        }

        override fun readKeyFile(uri: Uri): ByteArray {
            keyFileErrors[uri.toString()]?.let { throw it }
            return keyFiles[uri.toString()]?.copyOf() ?: throw IOException("missing key file")
        }

        override fun displayName(uri: Uri): String? = names[uri.toString()] ?: uri.lastPathSegment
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

    private fun newController(files: FakeFiles): Triple<AppController, AppGraph, CoroutineScope> {
        val context = ApplicationProvider.getApplicationContext<Context>()
        val scope = CoroutineScope(SupervisorJob() + Dispatchers.Unconfined)
        val clipboard = SecureClipboard(context)
        val biometric = BiometricKeys(context)
        val session = VaultSession(
            context = context,
            files = files,
            clipboard = clipboard,
            background = scope,
            io = scope,
            readBackoffsMs = VaultFiles.READ_BACKOFFS_MS,
            readWait = {},
        )
        val graph = AppGraph(
            context = context,
            scope = scope,
            files = files,
            clipboard = clipboard,
            biometric = biometric,
            session = session,
        )
        return Triple(AppController(context, graph), graph, scope)
    }

    private fun awaitUntil(timeoutMs: Long = 5_000L, message: String = "timed out", predicate: () -> Boolean) {
        val deadline = System.currentTimeMillis() + timeoutMs
        while (System.currentTimeMillis() < deadline) {
            if (predicate()) return
            Thread.sleep(10L)
        }
        assertTrue(message, predicate())
    }

    @Test
    fun unlockErrorCountResetsOnSwitchVaultAndSuccessfulUnlock() {
        val context = ApplicationProvider.getApplicationContext<Context>()
        val files = FakeFiles(context)
        val uri1 = "content://com.google.android.apps.docs.storage/document/v1"
        val uri2 = "content://com.google.android.apps.docs.storage/document/v2"
        files.store[uri1] = sampleVaultBytes("Personal")
        files.persisted += uri1
        val ref1 = VaultRef(uri1, "Personal.kdbx", "Personal", "Google Drive")
        val ref2 = VaultRef(uri2, "Work.kdbx", "Work", "Google Drive")
        val (controller, graph, scope) = newController(files)
        try {
            controller.unlockWithPassword(ref1, "wrong".encodeToByteArray())
            awaitUntil(message = "first wrong unlock") { !controller.unlockWorking && controller.unlockError != null }
            assertEquals(1, controller.unlockErrorCount)

            controller.switchTo(ref2)
            assertEquals(0, controller.unlockErrorCount)
            assertNull(controller.unlockError)

            controller.unlockWithPassword(ref1, "wrong".encodeToByteArray())
            awaitUntil(message = "second wrong unlock") { !controller.unlockWorking && controller.unlockError != null }
            assertEquals(1, controller.unlockErrorCount)

            controller.unlockWithPassword(ref1, "secret".encodeToByteArray())
            awaitUntil(message = "successful unlock") { graph.session.open.value != null && !controller.unlockWorking }
            assertEquals(0, controller.unlockErrorCount)
            assertNull(controller.unlockError)
        } finally {
            graph.session.lock()
            scope.cancel()
        }
    }

    @Test
    fun aDeleteThatCanBeTakenBackIsNotAskedAboutAndCanBeUndone() = runBlocking {
        val context = ApplicationProvider.getApplicationContext<Context>()
        val files = FakeFiles(context)
        val uri = "content://com.google.android.apps.docs.storage/document/bin"
        files.store[uri] = sampleVaultBytes()
        files.persisted += uri
        val ref = VaultRef(uri, "Personal.kdbx", "Personal", "Google Drive")
        val (controller, graph, scope) = newController(files)
        try {
            graph.session.unlockWithPassword(ref, "secret".encodeToByteArray(), null)
            graph.session.change { vault ->
                vault.createItem("login", null, ItemEdit("GitHub", emptyList(), "", ByteArray(0), ByteArray(0), false))
            }
            val item = graph.session.open.value!!.items.single()
            assertTrue(graph.session.open.value!!.vault.deletesToRecycleBin())
            // It can be taken back, so nothing is asked: the message has the way back.
            controller.askDelete(item)
            assertNull(controller.sheet)
            awaitUntil(message = "item in the bin") { graph.session.open.value!!.items.isEmpty() && controller.toast.current?.action != null }
            controller.toast.current!!.action!!.onClick()
            awaitUntil(message = "item back") { graph.session.open.value!!.items.size == 1 }
            assertEquals(item.id, graph.session.open.value!!.items.single().id)
            assertEquals("", graph.session.open.value!!.items.single().folder)
        } finally {
            graph.session.lock()
            scope.cancel()
        }
    }

    @Test
    fun safetyCountsTheItemsThatNeedANewPasswordAndEachOnce() {
        val safety = SafetyView(
            score = 95.toUByte(),
            eligible = 9u,
            attention = 7u,
            reused = listOf(listOf("a", "b")),
            weak = listOf("a"),
            expired = listOf("c"),
            expiring = emptyList(),
            old = listOf("c"),
            noCode = listOf("d"),
            noPasskey = listOf("d", "e", "f", "g"),
        )
        assertEquals(3, itemsToFix(safety))
        // Old passwords and missing codes are worth a look, and leave nothing open: the desktop counts the same way.
        assertEquals(0, itemsToFix(safety.copy(reused = emptyList(), weak = emptyList(), expired = emptyList())))
    }

    /** The password is changed on the site behind the app, which can lock, or be closed, meanwhile. */
    @Test
    fun aNewPasswordWaitsInTheVaultUntilItIsConfirmed() = runBlocking {
        val context = ApplicationProvider.getApplicationContext<Context>()
        val files = FakeFiles(context)
        val uri = "content://com.google.android.apps.docs.storage/document/change"
        files.store[uri] = sampleVaultBytes()
        files.persisted += uri
        val ref = VaultRef(uri, "Personal.kdbx", "Personal", "Google Drive")
        val (controller, graph, scope) = newController(files)
        fun password() = graph.session.open.value!!.let { it.vault.fieldValue(it.items.single().id, "Password").decodeToString() }
        try {
            graph.session.unlockWithPassword(ref, "secret".encodeToByteArray(), null)
            graph.session.change { vault ->
                val fields = listOf(EditField("Password", "old-one".encodeToByteArray(), true))
                vault.createItem("login", null, ItemEdit("GitHub", fields, "", ByteArray(0), ByteArray(0), false))
            }
            controller.startChange(graph.session.open.value!!.items.single())
            val new = controller.change!!.newPassword
            assertTrue(new.isNotEmpty())
            controller.leaveForSite()
            awaitUntil(message = "the new password is kept") { controller.change?.left == true }
            assertEquals("old-one", password())
            assertEquals(1, graph.session.open.value!!.changing.size)

            // The vault locks behind the browser, and the steps are where they were after it opens again.
            graph.session.lock()
            awaitUntil(message = "nothing stays on the screen") { controller.change == null && controller.sheet == null }
            graph.session.unlockWithPassword(ref, "secret".encodeToByteArray(), null)
            controller.onVaultShown()
            assertEquals(Sheet.Change, controller.sheet)
            assertEquals(new, controller.change!!.newPassword)
            assertTrue(controller.change!!.left)

            controller.confirmChange()
            awaitUntil(message = "the change is saved") { graph.session.open.value!!.changing.isEmpty() }
            assertEquals(new, password())
            awaitUntil(message = "the sheet is gone") { controller.sheet == null }

            // One that did not work leaves the password as it is.
            controller.startChange(graph.session.open.value!!.items.single())
            controller.leaveForSite()
            awaitUntil(message = "another one is kept") { controller.change?.left == true }
            controller.dropChange()
            awaitUntil(message = "it is forgotten") { graph.session.open.value!!.changing.isEmpty() }
            assertEquals(new, password())
        } finally {
            graph.session.lock()
            scope.cancel()
        }
    }

    @Test
    fun searchResultsRefreshWhenMatchingItemIsDeleted() = runBlocking {
        val context = ApplicationProvider.getApplicationContext<Context>()
        val files = FakeFiles(context)
        val uri = "content://com.google.android.apps.docs.storage/document/search"
        files.store[uri] = sampleVaultBytes()
        files.persisted += uri
        val ref = VaultRef(uri, "Personal.kdbx", "Personal", "Google Drive")
        val (controller, graph, scope) = newController(files)
        try {
            graph.session.unlockWithPassword(ref, "secret".encodeToByteArray(), null)
            graph.session.change { vault ->
                vault.createItem("login", null, ItemEdit("GitHub", emptyList(), "https://github.com", ByteArray(0), ByteArray(0), false))
                vault.createItem("login", null, ItemEdit("GitLab", emptyList(), "https://gitlab.com", ByteArray(0), ByteArray(0), false))
            }

            controller.changeQuery("Git")
            awaitUntil(message = "initial search results") { controller.results?.size == 2 }

            val github = graph.session.open.value!!.items.first { it.title == "GitHub" }
            controller.delete(github)
            awaitUntil(message = "search results refreshed after delete") {
                graph.session.open.value!!.items.size == 1 && controller.results?.size == 1
            }
            assertEquals(listOf("GitLab"), controller.results?.map { it.title })
        } finally {
            graph.session.lock()
            scope.cancel()
        }
    }

    @Test
    fun editTracksFolderChangeExplicitlyClearsRevealedAndBackWipesSensitiveSheets() = runBlocking {
        val context = ApplicationProvider.getApplicationContext<Context>()
        val files = FakeFiles(context)
        val uri = "content://com.google.android.apps.docs.storage/document/edit"
        files.store[uri] = sampleVaultBytes()
        files.persisted += uri
        val ref = VaultRef(uri, "Personal.kdbx", "Personal", "Google Drive")
        val (controller, graph, scope) = newController(files)
        try {
            graph.session.unlockWithPassword(ref, "secret".encodeToByteArray(), null)
            val id1 = graph.session.change { vault ->
                vault.createItem(
                    "login",
                    null,
                    ItemEdit(
                        "Bank",
                        listOf(EditField("Password", "old-pass".encodeToByteArray(), true)),
                        "https://bank.example",
                        ByteArray(0),
                        ByteArray(0),
                        false,
                    ),
                )
            }!!.first
            val id2 = graph.session.change { vault ->
                vault.createItem("login", null, ItemEdit("Other", emptyList(), "", ByteArray(0), ByteArray(0), false))
            }!!.first

            // Pushing another Route.Item must clear previously revealed secrets.
            controller.toggleReveal(id1, "Password")
            assertEquals("old-pass", controller.revealed["Password"])
            controller.push(Route.Item(id2))
            assertTrue(controller.revealed.isEmpty())
            controller.back()

            // Editing without touching the folder picker keeps isEditFolderChanged == false,
            // and saving clears revealed secrets and guards double-taps.
            controller.toggleReveal(id1, "Password")
            controller.startEdit(id1)
            assertFalse(controller.isEditFolderChanged)
            controller.updateEdit { it.copy(title = "Bank Updated") }
            assertFalse(controller.isEditFolderChanged)
            controller.setEditField("Password", "new-pass")
            controller.saveEdit()
            controller.saveEdit() // second tap while saving is ignored
            awaitUntil(message = "edit saved") { controller.edit == null }
            assertTrue(controller.revealed.isEmpty())
            assertEquals("Bank Updated", graph.session.open.value!!.items.first { it.id == id1 }.title)
            assertNotNull(controller.currentFolderId(id1))

            // Explicitly picking a folder sets isEditFolderChanged == true.
            val rootFolderId = graph.session.open.value!!.vault.folders().first().id
            controller.startEdit(id1)
            controller.pickFolder(null, rootFolderId)
            assertTrue(controller.isEditFolderChanged)
            controller.discardEdit()

            // Back on Sheet.Generator wipes preview; back on Sheet.ScanResult wipes scanCodes.
            controller.openGenerator("Password")
            assertTrue(controller.generator.preview.isNotEmpty())
            assertTrue(controller.back())
            assertNull(controller.sheet)
            assertEquals("", controller.generator.preview)

            controller.onScanned(
                "otpauth://totp/GitHub:sara?secret=JBSWY3DPEHPK3PXP&issuer=GitHub".encodeToByteArray(),
                forEdit = false,
            )
            awaitUntil(message = "scan sheet shown") { controller.sheet == Sheet.ScanResult }
            assertTrue(controller.scanCodes.isNotEmpty())
            assertTrue(controller.back())
            assertNull(controller.sheet)
            assertTrue(controller.scanCodes.isEmpty())
        } finally {
            graph.session.lock()
            scope.cancel()
        }
    }

    @Test
    fun failedKeyFilePickKeepsPreviousKeyFileAndHandlesSecurityException() {
        val context = ApplicationProvider.getApplicationContext<Context>()
        val files = FakeFiles(context)
        val goodUri = "content://com.example.provider/good.keyx"
        val badUri = "content://com.example.provider/revoked.keyx"
        files.keyFiles[goodUri] = "key-bytes".encodeToByteArray()
        files.names[goodUri] = "good.keyx"
        files.keyFileErrors[badUri] = SecurityException("permission denied")

        val (controller, graph, scope) = newController(files)
        try {
            controller.onKeyFilePicked(Uri.parse(goodUri))
            awaitUntil(message = "first key file picked") { controller.keyFileName == "good.keyx" }
            assertNull(controller.unlockError)

            controller.onKeyFilePicked(Uri.parse(badUri))
            awaitUntil(message = "error shown on failed key file pick") { controller.unlockError != null }
            assertEquals("good.keyx", controller.keyFileName)
            assertEquals(context.getString(R.string.error_key_file_unreadable), controller.unlockError)
        } finally {
            graph.session.lock()
            scope.cancel()
        }
    }

    @Test
    fun permissionLostFlagSetsOnUnlockInfoAndClearsAfterRelink() {
        val context = ApplicationProvider.getApplicationContext<Context>()
        val files = FakeFiles(context)
        val oldUri = "content://com.google.android.apps.docs.storage/document/lost"
        val newUri = "content://com.google.android.apps.docs.storage/document/restored"
        val oldRef = VaultRef(oldUri, "Personal.kdbx", "Personal", "Google Drive")
        files.remember(oldRef)

        val (controller, graph, scope) = newController(files)
        try {
            controller.loadUnlockInfo(oldRef)
            awaitUntil(message = "permissionLost detected") { controller.unlockState(oldRef).permissionLost }
            assertEquals("Personal.kdbx", controller.unlockState(oldRef).fileName)

            files.store[newUri] = sampleVaultBytes()
            files.persisted += newUri
            controller.onVaultRelinked(oldUri, Uri.parse(newUri), VaultFiles.DEFAULT_PERSIST_FLAGS)
            awaitUntil(message = "vault relinked") { graph.session.selected.value?.uri == newUri }
            val updated = graph.session.selected.value!!
            assertFalse(controller.unlockState(updated).permissionLost)
        } finally {
            graph.session.lock()
            scope.cancel()
        }
    }
}
