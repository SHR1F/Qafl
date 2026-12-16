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

package app.qafl.autofill

import android.content.Context
import androidx.test.core.app.ApplicationProvider
import app.qafl.core.ItemSummary
import app.qafl.data.SecureClipboard
import app.qafl.data.VaultFiles
import app.qafl.data.VaultRef
import app.qafl.data.VaultSession
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.SupervisorJob
import kotlinx.coroutines.cancel
import kotlinx.coroutines.test.StandardTestDispatcher
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertSame
import org.junit.Assert.assertTrue
import org.junit.Test
import org.junit.runner.RunWith
import org.robolectric.RobolectricTestRunner
import org.robolectric.annotation.Config

@RunWith(RobolectricTestRunner::class)
@Config(sdk = [35])
class AutofillReviewTest {
    private fun login(id: String, user: String, host: String) = ItemSummary(
        id = id,
        title = host,
        subtitle = user,
        subtitleIsLtr = true,
        host = host,
        typeId = "login",
        tileLetter = "E",
        tileHue = 1u,
        favorite = false,
        hasCode = false,
        hasPasskey = false,
        copyKey = "Password",
        folder = "",
        tags = emptyList(),
        modifiedUnix = 1_000L,
        usedUnix = 1_000L,
    )

    @Test
    fun pendingSavesPeekSurvivesRotationAndDiscardWipesPassword() {
        val pw = "s3cr3t!".encodeToByteArray()
        val save = PendingSave(FillTarget("com.example.shop", null), "sara@example.com", pw)
        val token = PendingSaves.put(save, now = 1_000L)
        assertSame(save, PendingSaves.peek(token, now = 2_000L))
        assertSame(save, PendingSaves.peek(token, now = 3_000L))
        assertFalse(pw.all { it == 0.toByte() })

        PendingSaves.discard(token, now = 4_000L)
        assertNull(PendingSaves.peek(token, now = 5_000L))
        assertTrue(pw.all { it == 0.toByte() })
    }

    @Test
    fun selectionTrackerIgnoresCrossSiteEventsAndAllowsUsernameOverride() {
        SignInSessions.clear()
        val tracker = SelectionTracker()
        val acc1 = login("id-1", "one@example.com", "example.com")
        val acc2 = login("id-2", "two@example.com", "example.com")
        val items = listOf(acc1, acc2)

        // Selection made on example.com must never pollute another site's session.
        assertFalse(
            tracker.record(
                sessionKey = "other.com",
                eventSessionKey = "example.com",
                eventResponseId = 1L,
                datasetId = QaflAutofillService.ITEM_PREFIX + acc1.id,
                items = items,
                now = 100L,
            ),
        )
        assertNull(SignInSessions.get("other.com", now = 100L))

        // Same-site selection records both itemId and the item's username identifier.
        assertTrue(
            tracker.record(
                sessionKey = "example.com",
                eventSessionKey = "example.com",
                eventResponseId = 1L,
                datasetId = QaflAutofillService.ITEM_PREFIX + acc1.id,
                items = items,
                now = 100L,
            ),
        )
        assertEquals("id-1", SignInSessions.get("example.com", now = 100L)?.itemId)
        assertEquals("one@example.com", SignInSessions.get("example.com", now = 100L)?.identifier)

        // User edits the username to a different account; itemId must clear.
        SignInSessions.typed("example.com", "two@example.com", now = 200L)
        assertNull(SignInSessions.get("example.com", now = 200L)?.itemId)
        assertEquals("two@example.com", SignInSessions.get("example.com", now = 200L)?.identifier)

        // Seeing the same FillEventHistory entry again on the password step must not resurrect acc1.
        assertFalse(
            tracker.record(
                sessionKey = "example.com",
                eventSessionKey = "example.com",
                eventResponseId = 1L,
                datasetId = QaflAutofillService.ITEM_PREFIX + acc1.id,
                items = items,
                now = 300L,
            ),
        )
        val plan = Suggestions.plan(
            matches = items,
            webHost = "example.com",
            session = SignInSessions.get("example.com", now = 300L),
            passwordStep = true,
            max = 3,
        )
        assertEquals(listOf(acc2), plan.items)
        SignInSessions.clear()
    }

    @Test
    fun lockedFillIdsIncludesNewPasswordsForSignUpOnlyForms() {
        val signUpOnly = ParsedForm(
            username = null,
            password = null,
            newPasswords = listOf("new1", "new2"),
            webDomain = "shop.example",
            focused = "new1",
            otp = null,
        )
        assertTrue(signUpOnly.signUp)
        assertEquals(listOf("new1", "new2"), lockedFillIds(signUpOnly))

        val standardLogin = ParsedForm(
            username = "u",
            password = "p",
            newPasswords = emptyList(),
            webDomain = "shop.example",
            focused = "p",
        )
        assertEquals(listOf("u", "p"), lockedFillIds(standardLogin))
    }

    @Test
    fun formParserRespectsExplicitCurrentPasswordAndCaseInsensitiveNewPassword() {
        val loginForm = FormParser.parse(
            listOf(
                FieldNode(
                    "p",
                    html = mapOf("type" to "password", "autocomplete" to "current-password", "id" to "renew_password"),
                ),
            ),
        )
        assertEquals("p", loginForm.password)
        assertTrue(loginForm.newPasswords.isEmpty())
        assertFalse(loginForm.signUp)

        val upperSignUp = FormParser.parse(
            listOf(
                FieldNode("p", html = mapOf("type" to "password", "autocomplete" to "NEW-PASSWORD")),
            ),
        )
        assertNull(upperSignUp.password)
        assertEquals(listOf("p"), upperSignUp.newPasswords)
        assertTrue(upperSignUp.signUp)
    }

    @Test
    fun vaultSessionKnownVaultsWorksSynchronouslyBeforeAsyncInitRuns() {
        val context = ApplicationProvider.getApplicationContext<Context>()
        val files = VaultFiles(context)
        val ref = VaultRef("content://com.google.android.apps.docs.storage/document/1", "Personal.kdbx", "Personal", "Google Drive")
        files.remember(ref)

        // Pause the io dispatcher so init's async load has not completed yet (cold-start credential service).
        val pausedIo = CoroutineScope(SupervisorJob() + StandardTestDispatcher())
        val pausedBg = CoroutineScope(SupervisorJob() + StandardTestDispatcher())
        val session = VaultSession(context, files, SecureClipboard(context), background = pausedBg, io = pausedIo)
        try {
            assertNull(session.selected.value)
            assertEquals(listOf(ref), session.knownVaults())
        } finally {
            session.lock()
            pausedBg.cancel()
            pausedIo.cancel()
        }
    }
}
