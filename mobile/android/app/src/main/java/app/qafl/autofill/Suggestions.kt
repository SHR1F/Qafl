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
import java.util.Locale

/**
 * What the keyboard strip offers (brief round 2, E2): the best matches first, then
 * always "Open Qafl". Plain logic with no Android types, so it is tested on the JVM.
 *
 * Order: exact app or site, then the same site under another address (for example
 * accounts.example.com for example.com), and inside each, recently used, then
 * favourites, then by title.
 *
 * On the password step of a two-step sign-in it never puts another account first:
 * the item picked in step one wins, then the account whose user name matches what was
 * typed. With no such account it offers nothing to fill, only "Open Qafl".
 */
object Suggestions {
    /** How "Open Qafl" is labelled. */
    enum class OpenLabel { OpenQafl, OtherAccounts, NoSavedPassword }

    data class Plan(
        /** Items to offer directly, best first. */
        val items: List<ItemSummary>,
        val openLabel: OpenLabel,
        /** The typed user name the plan is for, when it narrowed the choice. */
        val identifier: String?,
    )

    fun rank(matches: List<ItemSummary>, webHost: String?): List<ItemSummary> {
        val host = webHost?.lowercase(Locale.ROOT)?.removePrefix("www.")
        return matches.withIndex().sortedWith(
            compareBy<IndexedValue<ItemSummary>> { (_, item) ->
                val itemHost = item.host?.lowercase(Locale.ROOT)?.removePrefix("www.")
                if (host == null || itemHost == host) 0 else 1
            }
                .thenByDescending { it.value.usedUnix.coerceAtLeast(0) }
                .thenByDescending { it.value.favorite }
                .thenBy { it.index },
        ).map { it.value }
    }

    /** A user name as people type it: no case, no spaces. */
    fun normalize(identifier: String): String =
        identifier.lowercase(Locale.ROOT).filterNot { it.isWhitespace() || it == '‎' || it == '‏' }

    /**
     * Whether two user names are the same account: equal once normalised, or one is the
     * other's part before "@" (a user name saved without its domain).
     */
    fun sameIdentifier(a: String, b: String): Boolean {
        val x = normalize(a)
        val y = normalize(b)
        if (x.isEmpty() || y.isEmpty()) return false
        if (x == y) return true
        val xLocal = x.substringBefore('@')
        val yLocal = y.substringBefore('@')
        return ('@' !in x && x == yLocal) || ('@' !in y && y == xLocal)
    }

    /**
     * @param matches items for this app or site, best first from the index.
     * @param session what step one of this sign-in chose or typed, if anything.
     * @param passwordStep the screen asks for a password and no user name.
     * @param pageIdentifier a user name the page itself shows (it wins over the session).
     * @param max how many items the strip has room for, "Open Qafl" not counted.
     */
    fun plan(
        matches: List<ItemSummary>,
        webHost: String?,
        session: SignInSession?,
        passwordStep: Boolean,
        pageIdentifier: String? = null,
        max: Int,
    ): Plan {
        val ranked = rank(matches, webHost)
        val room = max.coerceAtLeast(1)
        if (passwordStep) {
            val identifier = pageIdentifier?.takeIf { it.isNotBlank() } ?: session?.identifier
            // If the page and the session disagree, trust the page.
            val picked = session?.itemId?.let { id -> ranked.firstOrNull { it.id == id } }
                ?.takeIf { identifier == null || pageIdentifier == null || sameIdentifier(it.subtitle, identifier) }
            if (picked != null) return Plan(listOf(picked), OpenLabel.OtherAccounts, identifier)
            if (identifier != null) {
                val same = ranked.filter { it.subtitle.isNotBlank() && sameIdentifier(it.subtitle, identifier) }
                return if (same.isEmpty()) {
                    Plan(emptyList(), OpenLabel.NoSavedPassword, identifier)
                } else {
                    Plan(same.take(room), OpenLabel.OtherAccounts, identifier)
                }
            }
        }
        return Plan(ranked.take(room), OpenLabel.OpenQafl, null)
    }
}

/** What step one of a sign-in on one app or site picked or typed. */
data class SignInSession(val itemId: String?, val identifier: String?, val atMillis: Long)

/**
 * Sign-in sessions, in memory only, one per app or site: they remember the item picked
 * or the user name typed in step one, so step two offers that account (MOBILE.md §6,
 * brief round 2 E2). They expire after five minutes and are cleared when the vault
 * locks. They never hold a password.
 */
object SignInSessions {
    const val LIFETIME_MS = 5 * 60_000L
    private val sessions = HashMap<String, SignInSession>()

    @Synchronized
    fun get(key: String, now: Long = System.currentTimeMillis()): SignInSession? {
        val s = sessions[key] ?: return null
        if (now - s.atMillis > LIFETIME_MS) {
            sessions.remove(key)
            return null
        }
        return s
    }

    /** The user picked [itemId] here. */
    @Synchronized
    fun picked(key: String, itemId: String, identifier: String?, now: Long = System.currentTimeMillis()) {
        sessions[key] = SignInSession(itemId, identifier, now)
    }

    /** The user typed [identifier] here; a different name forgets the item picked before. */
    @Synchronized
    fun typed(key: String, identifier: String, now: Long = System.currentTimeMillis()) {
        if (identifier.isBlank()) return
        val old = get(key, now)
        val itemId = old?.itemId?.takeIf { old.identifier == null || Suggestions.sameIdentifier(old.identifier, identifier) }
        sessions[key] = SignInSession(itemId, identifier, now)
    }

    @Synchronized
    fun finished(key: String) {
        sessions.remove(key)
    }

    @Synchronized
    fun clear() = sessions.clear()
}

/** The session key for an app or site. */
val FillTarget.sessionKey: String get() = webHost ?: "app:$packageName"
