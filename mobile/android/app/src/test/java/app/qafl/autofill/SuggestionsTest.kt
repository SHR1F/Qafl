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

import app.qafl.core.ItemSummary
import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

/** The keyboard strip's order and the two-step sign-in rules (brief round 2, E2). */
class SuggestionsTest {
    private var n = 0
    private fun login(user: String, host: String, used: Long = 0, favorite: Boolean = false, title: String = host) = ItemSummary(
        id = "00000000-0000-4000-8000-%012d".format(++n),
        title = title,
        subtitle = user,
        subtitleIsLtr = true,
        host = host,
        typeId = "login",
        tileLetter = "G",
        tileHue = 1u,
        favorite = favorite,
        hasCode = false,
        hasPasskey = false,
        copyKey = "Password",
        folder = "",
        tags = emptyList(),
        modifiedUnix = 1_000L,
        usedUnix = used,
    )

    @Test
    fun exactSiteFirstThenRecentlyUsedThenFavourites() {
        val related = login("a@x.com", "accounts.google.com", used = 900)
        val old = login("b@x.com", "google.com")
        val fav = login("c@x.com", "google.com", favorite = true)
        val recent = login("d@x.com", "google.com", used = 500)
        val ranked = Suggestions.rank(listOf(related, old, fav, recent), "google.com")
        assertEquals(listOf(recent, fav, old, related), ranked)
    }

    @Test
    fun identifiersMatchSensibly() {
        assertTrue(Suggestions.sameIdentifier(" Sara.K@Mail.com ", "sara.k@mail.com"))
        assertTrue(Suggestions.sameIdentifier("sara.k", "sara.k@mail.com"))
        assertTrue(Suggestions.sameIdentifier("sara k@mail.com", "sarak@mail.com"))
        assertFalse(Suggestions.sameIdentifier("sara@a.com", "sara@b.com"))
        assertFalse(Suggestions.sameIdentifier("", "sara@b.com"))
    }

    @Test
    fun passwordStepOffersOnlyTheAccountTypedInStepOne() {
        val work = login("sara@work.example", "google.com", used = 900)
        val home = login("sara.home@mail.example", "google.com")
        val session = SignInSession(itemId = null, identifier = "Sara.Home@mail.example", atMillis = 0)
        val plan = Suggestions.plan(listOf(work, home), "google.com", session, passwordStep = true, max = 4)
        assertEquals(listOf(home), plan.items)
        assertEquals(Suggestions.OpenLabel.OtherAccounts, plan.openLabel)
    }

    @Test
    fun passwordStepOffersThePickedItem() {
        val work = login("sara@work.example", "google.com", used = 900)
        val home = login("sara.home@mail.example", "google.com")
        val session = SignInSession(itemId = home.id, identifier = null, atMillis = 0)
        val plan = Suggestions.plan(listOf(work, home), "google.com", session, passwordStep = true, max = 4)
        assertEquals(listOf(home), plan.items)
    }

    @Test
    fun noMatchNeverPutsAnotherAccountFirst() {
        val work = login("sara@work.example", "google.com", used = 900)
        val session = SignInSession(itemId = null, identifier = "someone@else.example", atMillis = 0)
        val plan = Suggestions.plan(listOf(work), "google.com", session, passwordStep = true, max = 4)
        assertTrue(plan.items.isEmpty())
        assertEquals(Suggestions.OpenLabel.NoSavedPassword, plan.openLabel)
        assertEquals("someone@else.example", plan.identifier)
    }

    @Test
    fun thePageWinsOverTheSession() {
        val work = login("sara@work.example", "google.com")
        val home = login("sara.home@mail.example", "google.com")
        val session = SignInSession(itemId = work.id, identifier = "sara@work.example", atMillis = 0)
        val plan = Suggestions.plan(listOf(work, home), "google.com", session, passwordStep = true, pageIdentifier = "sara.home@mail.example", max = 4)
        assertEquals(listOf(home), plan.items)
    }

    @Test
    fun theStripKeepsRoomForOpenQafl() {
        val items = (1..8).map { login("u$it@x.com", "x.com") }
        val plan = Suggestions.plan(items, "x.com", null, passwordStep = false, max = 3)
        assertEquals(3, plan.items.size)
        assertEquals(Suggestions.OpenLabel.OpenQafl, plan.openLabel)
    }

    @Test
    fun sessionsExpireAndForgetAnotherName() {
        SignInSessions.clear()
        SignInSessions.picked("google.com", "id-1", "sara@work.example", now = 0)
        assertEquals("id-1", SignInSessions.get("google.com", now = 1_000)?.itemId)
        SignInSessions.typed("google.com", "other@x.com", now = 2_000)
        assertNull(SignInSessions.get("google.com", now = 3_000)?.itemId)
        assertNull(SignInSessions.get("google.com", now = 2_000 + SignInSessions.LIFETIME_MS + 1))
        SignInSessions.clear()
    }

    @Test
    fun theStripOffersAtMostThreeAccountsMostRecentFirst() {
        assertEquals(3, QaflAutofillService.MAX_ITEMS)
        val matches = (1..6).map { login("user$it@example.com", "example.com", used = it * 100L) }
        val plan = Suggestions.plan(matches, "example.com", session = null, passwordStep = false, max = QaflAutofillService.MAX_ITEMS)
        assertEquals(listOf("user6@example.com", "user5@example.com", "user4@example.com"), plan.items.map { it.subtitle })
        assertEquals(Suggestions.OpenLabel.OpenQafl, plan.openLabel)
    }
}
