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

import java.util.Locale

/**
 * One input of a screen, reduced to what matching needs. Built from an
 * AssistStructure.ViewNode on the phone and by hand in tests.
 */
data class FieldNode<Id>(
    val id: Id,
    val autofillHints: List<String> = emptyList(),
    /** android.text.InputType bits. */
    val inputType: Int = 0,
    /** HTML attributes from a web page: type, name, id, autocomplete. */
    val html: Map<String, String> = emptyMap(),
    /** The view's resource entry name ("et_password"). */
    val idEntry: String? = null,
    /** The hint text shown in the empty field. */
    val hintText: String? = null,
    val visible: Boolean = true,
    val widthPx: Int = 100,
    val heightPx: Int = 40,
    val focused: Boolean = false,
    val webDomain: String? = null,
    val isEditable: Boolean = true,
    val webScheme: String? = null,
)

/** What a screen asks for: where the username and password go, and who asks. */
data class ParsedForm<Id>(
    val username: Id?,
    val password: Id?,
    /** Newer password fields on a change-password form (filled with nothing). */
    val newPasswords: List<Id>,
    val webDomain: String?,
    /** The field the user tapped, when the framework says. */
    val focused: Id?,
    /** A one-time code field (two-step sign-in), when there is one. */
    val otp: Id? = null,
    /** Explicit scheme reported by the browser (e.g. "https", "http"), when known. */
    val webScheme: String? = null,
) {
    val fillable: Boolean get() = username != null || password != null || otp != null

    /** A sign-up or change-password form: new password fields and no current one. */
    val signUp: Boolean get() = newPasswords.isNotEmpty() && password == null
}

/**
 * Finds the sign-in fields of a screen (MOBILE.md §6). Autofill hints win; then HTML
 * attributes; then input types; then id and hint words in several languages. Hidden
 * and 1-pixel fields are never used (§6.3).
 */
object FormParser {
    // android.text.InputType values, copied so this file has no Android dependency.
    private const val TYPE_MASK_CLASS = 0x0000000f
    private const val TYPE_MASK_VARIATION = 0x00000ff0
    private const val TYPE_CLASS_TEXT = 0x00000001
    private const val TYPE_CLASS_NUMBER = 0x00000002
    private const val TYPE_TEXT_VARIATION_EMAIL_ADDRESS = 0x00000020
    private const val TYPE_TEXT_VARIATION_PASSWORD = 0x00000080
    private const val TYPE_TEXT_VARIATION_VISIBLE_PASSWORD = 0x00000090
    private const val TYPE_TEXT_VARIATION_WEB_EMAIL_ADDRESS = 0x000000d0
    private const val TYPE_TEXT_VARIATION_WEB_PASSWORD = 0x000000e0
    private const val TYPE_NUMBER_VARIATION_PASSWORD = 0x00000010

    private val USER_WORDS = listOf(
        "user", "login", "email", "e-mail", "mail", "account", "phone", "identifier", "username",
        "اسم المستخدم", "البريد", "الحساب", "الهاتف", "usuario", "correo", "benutzer", "identifiant", "courriel",
    )
    /** Short Latin tokens matched on word/identifier boundaries (avoids "shipping", "passport", "opinion"). */
    private val PASSWORD_TOKENS = setOf("pass", "pwd", "pin", "passwd", "passcode", "password")
    private val PASSWORD_PHRASES = listOf("password", "كلمة المرور", "كلمة السر", "contraseña", "passwort", "mot de passe", "senha")
    private val NEW_PASSWORD_TOKENS = setOf("new", "confirm", "repeat", "retype")
    private val NEW_PASSWORD_PHRASES = listOf("جديدة", "تأكيد", "nouveau", "neue")
    private val NOT_LOGIN_WORDS = listOf("search", "captcha", "otp", "code", "coupon", "promo", "بحث", "رمز")

    fun <Id> parse(nodes: List<FieldNode<Id>>, includeHiddenOrDisabled: Boolean = false): ParsedForm<Id> {
        val usable = if (includeHiddenOrDisabled) {
            nodes
        } else {
            nodes.filter { it.visible && it.isEditable && it.widthPx > 1 && it.heightPx > 1 }
        }
        val passwords = usable.filter { isPassword(it) }
        val (newOnes, current) = passwords.partition { isNewPassword(it) }
        val password = current.firstOrNull() ?: passwords.firstOrNull().takeIf { newOnes.isEmpty() }
        val primaryPassword = password ?: newOnes.firstOrNull()
        val passwordIndex = primaryPassword?.let { usable.indexOf(it) }
        var username = usable.firstOrNull { isUsername(it, strict = true) && it !in passwords }
            ?: if (passwordIndex != null) {
                usable.take(passwordIndex).lastOrNull { isUsername(it, strict = false) && it !in passwords }
            } else {
                null
            }
        val otp = if (password == null && newOnes.isEmpty()) usable.firstOrNull { isOneTimeCode(it) } else null
        if (otp != null && username === otp) username = null

        // Derive webDomain and webScheme from the matched fillable field(s), never an unrelated hidden node.
        val anchor = password ?: newOnes.firstOrNull() ?: otp ?: username
        val matchedDomain = anchor?.webDomain?.takeIf { it.isNotBlank() }
        val matchedScheme = anchor?.webScheme?.takeIf { it.isNotBlank() }
        // Guard against cross-origin iframes: never pair a username and password from different domains.
        if (username != null && primaryPassword != null) {
            val uDom = username.webDomain?.trim()?.lowercase(Locale.ROOT)?.takeIf { it.isNotEmpty() }
            val pDom = primaryPassword.webDomain?.trim()?.lowercase(Locale.ROOT)?.takeIf { it.isNotEmpty() }
            if (uDom != null && pDom != null && uDom != pDom) {
                username = null
            }
        }
        val safeNewOnes = if (matchedDomain != null) {
            newOnes.filter { d ->
                val nd = d.webDomain?.trim()?.takeIf { it.isNotEmpty() }
                nd == null || nd.equals(matchedDomain, ignoreCase = true)
            }
        } else {
            newOnes
        }

        return ParsedForm(
            username = username?.id,
            password = password?.id,
            newPasswords = safeNewOnes.map { it.id },
            webDomain = matchedDomain,
            focused = nodes.firstOrNull { it.focused }?.id,
            otp = otp?.id,
            webScheme = matchedScheme,
        )
    }

    private val OTP_WORDS = listOf(
        "otp", "one-time", "onetime", "2fa", "totp", "mfa", "verification code", "security code", "auth code",
        "authenticator", "رمز التحقق", "رمز الأمان", "الرمز المؤقت",
    )

    /** A field for a one-time code: hints first, then HTML, then words. */
    fun isOneTimeCode(node: FieldNode<*>): Boolean {
        val h = hints(node)
        if (h.any { "otp" in it || "onetimecode" in it || "one-time-code" in it || "2fa" in it }) return true
        if (h.isNotEmpty()) return false
        if (node.html["autocomplete"]?.lowercase(Locale.ROOT)?.contains("one-time-code") == true) return true
        val w = words(node)
        return OTP_WORDS.any { it in w }
    }

    private fun rawLabels(node: FieldNode<*>): String = buildString {
        node.idEntry?.let { append(it).append(' ') }
        node.hintText?.let { append(it).append(' ') }
        for (key in listOf("name", "id", "placeholder", "aria-label", "label")) node.html[key]?.let { append(it).append(' ') }
    }

    private fun words(node: FieldNode<*>): String = rawLabels(node).lowercase(Locale.ROOT)

    /** Splits identifiers/labels (including camelCase, underscores, hyphens) into lowercase tokens. */
    private fun tokens(node: FieldNode<*>): Set<String> {
        val raw = rawLabels(node)
        val out = HashSet<String>()
        val cur = StringBuilder()
        fun flush() {
            if (cur.isNotEmpty()) {
                out += cur.toString().lowercase(Locale.ROOT)
                cur.setLength(0)
            }
        }
        for (ch in raw) {
            when {
                ch.isUpperCase() -> {
                    if (cur.isNotEmpty() && cur.last().isLowerCase()) flush()
                    cur.append(ch)
                }
                ch.isLetterOrDigit() -> cur.append(ch)
                else -> flush()
            }
        }
        flush()
        return out
    }

    private fun hasPasswordWord(node: FieldNode<*>): Boolean {
        val w = words(node)
        if (PASSWORD_PHRASES.any { it in w }) return true
        return tokens(node).any { it in PASSWORD_TOKENS }
    }

    private fun hints(node: FieldNode<*>) = node.autofillHints.map { it.lowercase(Locale.ROOT) }

    fun isPassword(node: FieldNode<*>): Boolean {
        val h = hints(node)
        if (h.any { "password" in it }) return true
        if (h.isNotEmpty()) return false
        val type = node.html["type"]?.lowercase(Locale.ROOT)
        if (type == "password") return true
        val auto = node.html["autocomplete"]?.lowercase(Locale.ROOT).orEmpty()
        if ("current-password" in auto || "new-password" in auto) return true
        val cls = node.inputType and TYPE_MASK_CLASS
        val variation = node.inputType and TYPE_MASK_VARIATION
        if (cls == TYPE_CLASS_TEXT && variation in setOf(TYPE_TEXT_VARIATION_PASSWORD, TYPE_TEXT_VARIATION_WEB_PASSWORD, TYPE_TEXT_VARIATION_VISIBLE_PASSWORD)) return true
        if (cls == TYPE_CLASS_NUMBER && variation == TYPE_NUMBER_VARIATION_PASSWORD) {
            return hasPasswordWord(node)
        }
        val w = words(node)
        return hasPasswordWord(node) && NOT_LOGIN_WORDS.none { it in w } && type != "hidden"
    }

    private fun isNewPassword(node: FieldNode<*>): Boolean {
        if (hints(node).any { it.contains("new") }) return true
        val auto = node.html["autocomplete"]?.lowercase(Locale.ROOT).orEmpty()
        if ("current-password" in auto) return false
        if ("new-password" in auto) return true
        val w = words(node)
        return NEW_PASSWORD_PHRASES.any { it in w } || tokens(node).any { it in NEW_PASSWORD_TOKENS }
    }

    private fun isUsername(node: FieldNode<*>, strict: Boolean): Boolean {
        val h = hints(node)
        if (h.any { it in setOf("username", "emailaddress", "email", "phone", "phonenumber") || it.contains("username") || it.contains("email") }) return true
        if (strict && h.isNotEmpty()) return false
        val auto = node.html["autocomplete"]?.lowercase(Locale.ROOT).orEmpty()
        if ("username" in auto || "email" in auto) return true
        if (node.html["type"]?.lowercase(Locale.ROOT) == "email") return true
        val variation = node.inputType and TYPE_MASK_VARIATION
        if ((node.inputType and TYPE_MASK_CLASS) == TYPE_CLASS_TEXT &&
            variation in setOf(TYPE_TEXT_VARIATION_EMAIL_ADDRESS, TYPE_TEXT_VARIATION_WEB_EMAIL_ADDRESS)
        ) {
            return true
        }
        val w = words(node)
        if (NOT_LOGIN_WORDS.any { it in w }) return false
        if (USER_WORDS.any { it in w }) return true
        // Next to a password field, a plain text field is the username.
        return !strict && (node.inputType and TYPE_MASK_CLASS) == TYPE_CLASS_TEXT && h.isEmpty()
    }
}
