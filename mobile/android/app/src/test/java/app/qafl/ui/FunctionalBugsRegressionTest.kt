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

import android.content.ClipboardManager
import android.content.Context
import android.net.Uri
import androidx.compose.foundation.layout.Column
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.semantics.SemanticsProperties
import androidx.compose.ui.test.SemanticsMatcher
import androidx.compose.ui.test.assertIsDisplayed
import androidx.compose.ui.test.junit4.createComposeRule
import androidx.compose.ui.test.longClick
import androidx.compose.ui.test.onNodeWithContentDescription
import androidx.compose.ui.test.onNodeWithTag
import androidx.compose.ui.test.onNodeWithText
import androidx.compose.ui.test.performClick
import androidx.compose.ui.test.performScrollToKey
import androidx.compose.ui.test.performTextInput
import androidx.compose.ui.test.performTouchInput
import androidx.test.core.app.ApplicationProvider
import app.qafl.R
import app.qafl.autofill.AutofillSheet
import app.qafl.autofill.SaveChoice
import app.qafl.autofill.SaveSheet
import app.qafl.autofill.SaveUiState
import app.qafl.autofill.SheetUiState
import app.qafl.autofill.SheetUnlock
import app.qafl.autofill.autofillSearchResults
import app.qafl.autofill.copyCodeAfterFillIfEnabled
import app.qafl.core.EditField
import app.qafl.core.ItemEdit
import app.qafl.core.ItemSummary
import app.qafl.core.QaflVault
import app.qafl.data.SecureClipboard
import app.qafl.data.UnlockResult
import app.qafl.data.VaultFiles
import app.qafl.data.VaultRef
import app.qafl.data.VaultSession
import app.qafl.data.errorMessage
import app.qafl.passkey.PasskeyChoice
import app.qafl.passkey.PasskeyMode
import app.qafl.passkey.PasskeySheet
import app.qafl.passkey.PasskeyUiState
import app.qafl.ui.screens.SafetyListScreen
import app.qafl.ui.screens.safetyRowTag
import app.qafl.ui.theme.QaflTheme
import java.io.File
import kotlinx.coroutines.ExperimentalCoroutinesApi
import kotlinx.coroutines.runBlocking
import kotlinx.coroutines.test.StandardTestDispatcher
import kotlinx.coroutines.test.TestScope
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNotEquals
import org.junit.Assert.assertNotNull
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Rule
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config
import org.robolectric.annotation.GraphicsMode

/** Regression tests for Safety copy, Autofill/Passkey/Save sheets, unlock errors, LazyColumn sheets, and VaultSession. */
@RunWith(RobolectricTestRunner::class)
@GraphicsMode(GraphicsMode.Mode.NATIVE)
@Config(sdk = [35])
class FunctionalBugsRegressionTest {
    @get:Rule
    val compose = createComposeRule()

    private val context: Context get() = ApplicationProvider.getApplicationContext()

    private fun sampleItem(n: Int, usedUnix: Long = 1_000L + n) = ItemSummary(
        id = "00000000-0000-4000-8000-%012d".format(n),
        title = "Item $n",
        subtitle = "user$n@example.com",
        subtitleIsLtr = true,
        host = "example.com",
        typeId = "login",
        tileLetter = "I",
        tileHue = (n % 8).toUByte(),
        favorite = false,
        hasCode = false,
        hasPasskey = false,
        copyKey = "Password",
        folder = "",
        tags = emptyList(),
        modifiedUnix = 1_000L,
        usedUnix = usedUnix,
    )

    @Test
    fun safetyListCopyIconCopiesAndLongPressOpensQuickActionsInsteadOfOpeningItem() {
        val item = sampleItem(1)
        var opened: String? = null
        var copied: String? = null
        var longPressed: String? = null

        compose.setContent {
            QaflTheme {
                SafetyListScreen(
                    title = "Reused passwords",
                    explanation = "Explain",
                    groups = listOf(listOf(item)),
                    onBack = {},
                    onOpen = { opened = it.id },
                    onCopy = { copied = it.id },
                    onLongPress = { longPressed = it.id },
                )
            }
        }

        compose.onNodeWithContentDescription(context.getString(R.string.copy_password)).performClick()
        assertEquals(item.id, copied)
        assertNull("Copy icon must not open the item", opened)
        assertNull(longPressed)

        compose.onNodeWithTag(safetyRowTag(0, 0)).performTouchInput { longClick() }
        assertEquals(item.id, longPressed)
        assertNull("Long press must not open the item directly", opened)

        compose.onNodeWithTag(safetyRowTag(0, 0)).performClick()
        assertEquals(item.id, opened)
    }

    @Test
    fun sheetUnlockPreservesTypedPasswordOnError() {
        var error by mutableStateOf<String?>(null)
        var submitted: String? = null

        compose.setContent {
            QaflTheme {
                Column {
                    SheetUnlock(
                        vaultName = "Personal",
                        biometricReady = false,
                        working = false,
                        error = error,
                        onPassword = { bytes ->
                            submitted = bytes.decodeToString()
                            bytes.fill(0)
                        },
                        onBiometric = {},
                    )
                }
            }
        }

        compose.onNodeWithContentDescription(context.getString(R.string.unlock_master_password))
            .performTextInput("typed-secret-123")
        compose.onNodeWithText(context.getString(R.string.unlock_go)).performClick()
        assertEquals("typed-secret-123", submitted)

        // Simulate unlock error: the password must remain in the field so the user can edit or retry.
        submitted = null
        error = context.getString(R.string.error_file_unavailable)
        compose.waitForIdle()
        compose.onNodeWithText(context.getString(R.string.error_file_unavailable)).assertIsDisplayed()

        compose.onNodeWithText(context.getString(R.string.unlock_go)).performClick()
        assertEquals("Password must not be cleared on unlock error", "typed-secret-123", submitted)
    }

    @Test
    fun unlockResultErrorMessageReportsRealErrors() {
        val wrongPw = context.getString(R.string.error_wrong_password)
        assertNull(UnlockResult.Success.errorMessage(context, usesKeyFile = false))
        assertEquals(wrongPw, UnlockResult.WrongKey.errorMessage(context, usesKeyFile = false))
        assertEquals(context.getString(R.string.error_wrong_key), UnlockResult.WrongKey.errorMessage(context, usesKeyFile = true))

        val tooMuchMemory = UnlockResult.NeedsTooMuchMemory(128, 64).errorMessage(context, false)
        assertEquals(context.getString(R.string.error_kdf_memory, 128, 64), tooMuchMemory)
        assertNotEquals(wrongPw, tooMuchMemory)

        assertEquals(context.getString(R.string.error_unsupported), UnlockResult.UnsupportedFormat.errorMessage(context, false))
        assertEquals(context.getString(R.string.error_damaged), UnlockResult.Damaged.errorMessage(context, false))
        assertEquals(context.getString(R.string.error_key_file_invalid), UnlockResult.InvalidKeyFile.errorMessage(context, false))
        assertEquals(context.getString(R.string.error_file_unavailable), UnlockResult.FileUnavailable.errorMessage(context, false))
    }

    @Test
    fun autofillSearchShowsRecentItemsImmediatelyOnEmptyQuery() {
        val vault = QaflVault.create("AutofillSearch", "pw".encodeToByteArray(), 8u, 1u)
        try {
            repeat(35) { i ->
                vault.createItem(
                    "login",
                    null,
                    ItemEdit(
                        title = "Account %02d".format(i),
                        fields = listOf(
                            EditField("UserName", "u$i@example.com".encodeToByteArray(), false),
                            EditField("Password", "pass-$i".encodeToByteArray(), true),
                        ),
                        url = "https://site$i.example",
                        notes = ByteArray(0),
                        otp = ByteArray(0),
                        favorite = false,
                    ),
                )
            }
            val items = vault.items()
            val initial = autofillSearchResults(items, vault, "")
            assertEquals("Blank search must immediately show up to 30 items", 30, initial.size)

            val filtered = autofillSearchResults(items, vault, "Account 07")
            assertTrue(filtered.any { it.title == "Account 07" })
        } finally {
            vault.lock()
        }
    }

    @Test
    fun autofillSheetHonoursCopyCodeAfterFillSetting() {
        val vault = QaflVault.create("AutofillCode", "pw".encodeToByteArray(), 8u, 1u)
        val clipboard = SecureClipboard(context)
        val manager = context.getSystemService(ClipboardManager::class.java)
        try {
            val id = vault.createItem(
                "login",
                null,
                ItemEdit(
                    title = "Lumen Bank",
                    fields = listOf(
                        EditField("UserName", "sara".encodeToByteArray(), false),
                        EditField("Password", "bank-secret".encodeToByteArray(), true),
                    ),
                    url = "https://lumen.example",
                    notes = ByteArray(0),
                    otp = "otpauth://totp/Lumen:sara?secret=JBSWY3DPEHPK3PXP&period=30&digits=6".encodeToByteArray(),
                    favorite = false,
                ),
            )
            val item = vault.items().single { it.id == id }
            assertTrue(item.hasCode)

            assertFalse(
                copyCodeAfterFillIfEnabled(
                    vault = vault,
                    item = item,
                    filledOtp = false,
                    copyCodeAfterFill = false,
                    clipboard = clipboard,
                    clipboardSeconds = 30,
                    nowSec = 60L,
                ),
            )
            assertFalse(
                copyCodeAfterFillIfEnabled(
                    vault = vault,
                    item = item,
                    filledOtp = true,
                    copyCodeAfterFill = true,
                    clipboard = clipboard,
                    clipboardSeconds = 30,
                    nowSec = 60L,
                ),
            )

            // Normal period (> 5 s remaining): copies current code.
            val expectedNow = vault.code(id, 60uL)!!.let { v ->
                val text = v.code.decodeToString()
                v.code.fill(0)
                v.nextCode.fill(0)
                text
            }
            assertTrue(
                copyCodeAfterFillIfEnabled(
                    vault = vault,
                    item = item,
                    filledOtp = false,
                    copyCodeAfterFill = true,
                    clipboard = clipboard,
                    clipboardSeconds = 30,
                    nowSec = 60L,
                ),
            )
            assertEquals(expectedNow, manager.primaryClip?.getItemAt(0)?.text?.toString())

            // Last 5 seconds (remaining = 3): copies next code.
            val expectedNext = vault.code(id, 87uL)!!.let { v ->
                val text = v.nextCode.decodeToString()
                v.code.fill(0)
                v.nextCode.fill(0)
                text
            }
            assertTrue(
                copyCodeAfterFillIfEnabled(
                    vault = vault,
                    item = item,
                    filledOtp = false,
                    copyCodeAfterFill = true,
                    clipboard = clipboard,
                    clipboardSeconds = 30,
                    nowSec = 87L,
                ),
            )
            assertEquals(expectedNext, manager.primaryClip?.getItemAt(0)?.text?.toString())
        } finally {
            clipboard.clearNow()
            vault.lock()
        }
    }

    @Test
    fun autofillSaveAndPasskeySheetsUseLazyColumnKeyedByItemUuid() {
        val items = (1..80).map { sampleItem(it) }
        val lastId = items.last().id
        val lazyVerticalList = SemanticsMatcher.keyIsDefined(SemanticsProperties.VerticalScrollAxisRange)

        // 1. AutofillSheet in search mode.
        var filledId: String? = null
        compose.setContent {
            QaflTheme {
                AutofillSheet(
                    state = SheetUiState(
                        title = "example.com",
                        packageName = "com.example",
                        web = true,
                        locked = false,
                        searching = true,
                        results = items,
                    ),
                    onDismiss = {},
                    onFill = { filledId = it.id },
                    onQuery = {},
                    onSearchMode = {},
                    onPassword = {},
                    onBiometric = {},
                    onConfirmLink = { _, _ -> },
                )
            }
        }
        compose.onNode(lazyVerticalList).performScrollToKey(lastId)
        compose.onNodeWithText("Item 80").assertIsDisplayed().performClick()
        assertEquals(lastId, filledId)
    }

    @Test
    fun saveSheetUsesLazyColumnKeyedByItemUuid() {
        val choices = (1..80).map { SaveChoice("uuid-$it", "Account $it", "user$it@example.com", "A", it % 8) } +
            SaveChoice(null, "", "", "", 0)
        val lazyVerticalList = SemanticsMatcher.keyIsDefined(SemanticsProperties.VerticalScrollAxisRange)
        var chosen: String? = null

        compose.setContent {
            QaflTheme {
                SaveSheet(
                    state = SaveUiState(
                        title = "example.com",
                        username = "sara@example.com",
                        itemTitle = "example.com",
                        locked = false,
                        choices = choices,
                        chosen = "uuid-1",
                        updating = true,
                    ),
                    onDismiss = {},
                    onPassword = {},
                    onBiometric = {},
                    onChoose = { chosen = it },
                    onItemTitle = {},
                    onSave = {},
                )
            }
        }
        compose.onNode(lazyVerticalList).performScrollToKey("uuid-80")
        compose.onNodeWithText(context.getString(R.string.save_update, "Account 80")).assertIsDisplayed().performClick()
        assertEquals("uuid-80", chosen)
    }

    @Test
    fun passkeySheetUsesLazyColumnKeyedByItemUuid() {
        val choices = (1..80).map { PasskeyChoice("pk-uuid-$it", "Account $it", "user$it@example.com", "A", it % 8) } +
            PasskeyChoice(null, "A new item", "example.com", "", 0)
        val lazyVerticalList = SemanticsMatcher.keyIsDefined(SemanticsProperties.VerticalScrollAxisRange)
        var chosen: String? = null

        compose.setContent {
            QaflTheme {
                PasskeySheet(
                    state = PasskeyUiState(
                        mode = PasskeyMode.Create,
                        site = "example.com",
                        account = "sara@example.com",
                        locked = false,
                        choices = choices,
                        chosen = "pk-uuid-1",
                    ),
                    onDismiss = {},
                    onPassword = {},
                    onBiometric = {},
                    onChoose = { chosen = it },
                    onSave = {},
                )
            }
        }
        compose.onNode(lazyVerticalList).performScrollToKey("pk-uuid-80")
        compose.onNodeWithText("Account 80").assertIsDisplayed().performClick()
        assertEquals("pk-uuid-80", chosen)
    }

    @OptIn(ExperimentalCoroutinesApi::class)
    @Test
    fun offlineEditSyncDoesNotDoubleLaunchSafety() {
        val background = TestScope(StandardTestDispatcher())
        val io = TestScope(StandardTestDispatcher())
        val files = VaultFiles(context)
        val clipboard = SecureClipboard(context)
        val session = VaultSession(context, files, clipboard, background, io)
        val file = File(context.filesDir, "offline-sync-once.kdbx")
        val initial = QaflVault.create("Sync", "pw".encodeToByteArray(), 8u, 1u).let { v ->
            val bytes = v.save()
            v.lock()
            bytes
        }
        file.writeBytes(initial)
        val ref = VaultRef(Uri.fromFile(file).toString(), file.name, "Sync", VaultFiles.PHONE)
        try {
            assertEquals(UnlockResult.Success, runBlocking { session.unlockWithPassword(ref, "pw".encodeToByteArray(), null) })
            assertEquals(1L, session.safetyLaunchCount)

            // Simulate unreachable file so save() writes the offline copy + pending marker.
            assertTrue(file.delete())
            runBlocking {
                session.change { v ->
                    v.createItem(
                        "login",
                        null,
                        ItemEdit(
                            title = "Offline item",
                            fields = listOf(EditField("Password", "offline-pass".encodeToByteArray(), true)),
                            url = "https://offline.example",
                            notes = ByteArray(0),
                            otp = ByteArray(0),
                            favorite = false,
                        ),
                    )
                }
            }
            assertTrue(session.saver.hasPendingEdits(ref.uri))
            session.lock()

            // Restore the primary file and unlock again: offline edit syncs via save() and must launch Safety only once.
            file.writeBytes(initial)
            val before = session.safetyLaunchCount
            assertEquals(UnlockResult.Success, runBlocking { session.unlockWithPassword(ref, "pw".encodeToByteArray(), null) })
            assertEquals(
                "Offline-edit sync must launch Safety once (via save()), not twice",
                before + 1L,
                session.safetyLaunchCount,
            )
            assertTrue(session.open.value!!.items.any { it.title == "Offline item" })
            background.testScheduler.advanceUntilIdle()
            assertNotNull(session.open.value?.safety)
        } finally {
            session.forget(ref)
            session.saver.forget(ref.uri)
            file.delete()
        }
    }
}
