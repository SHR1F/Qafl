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

import org.junit.Assert.assertEquals
import org.junit.Assert.assertFalse
import org.junit.Assert.assertNull
import org.junit.Assert.assertTrue
import org.junit.Test

class FormParserTest {
    private val textPassword = 0x81 // TYPE_CLASS_TEXT | TYPE_TEXT_VARIATION_PASSWORD
    private val textEmail = 0x21
    private val text = 0x01

    @Test
    fun hintsWin() {
        val form = FormParser.parse(
            listOf(
                FieldNode("search", hintText = "Search"),
                FieldNode("user", autofillHints = listOf("username")),
                FieldNode("pass", autofillHints = listOf("password")),
            ),
        )
        assertEquals("user", form.username)
        assertEquals("pass", form.password)
    }

    @Test
    fun inputTypesAndTheFieldBeforeThePassword() {
        val form = FormParser.parse(
            listOf(
                FieldNode("q", inputType = text, hintText = "Search"),
                FieldNode("id", inputType = text),
                FieldNode("pw", inputType = textPassword),
            ),
        )
        assertEquals("id", form.username)
        assertEquals("pw", form.password)
    }

    @Test
    fun webPagesUseHtmlAttributes() {
        val form = FormParser.parse(
            listOf(
                FieldNode("e", html = mapOf("type" to "email", "name" to "login"), webDomain = "lumenbank.example"),
                FieldNode("p", html = mapOf("type" to "password", "autocomplete" to "current-password"), webDomain = "lumenbank.example"),
            ),
        )
        assertEquals("e", form.username)
        assertEquals("p", form.password)
        assertEquals("lumenbank.example", form.webDomain)
    }

    @Test
    fun arabicLabelsAreUnderstood() {
        val form = FormParser.parse(
            listOf(
                FieldNode("u", inputType = text, hintText = "اسم المستخدم"),
                FieldNode("p", inputType = text, hintText = "كلمة المرور"),
            ),
        )
        assertEquals("u", form.username)
        assertEquals("p", form.password)
    }

    @Test
    fun hiddenAndOnePixelFieldsAreNeverFilled() {
        val form = FormParser.parse(
            listOf(
                FieldNode("trap-user", inputType = textEmail, widthPx = 1, heightPx = 1),
                FieldNode("trap-pass", inputType = textPassword, visible = false),
            ),
        )
        assertFalse(form.fillable)
    }

    @Test
    fun changePasswordFormsKeepTheNewFieldsApart() {
        val form = FormParser.parse(
            listOf(
                FieldNode("old", inputType = textPassword, idEntry = "current_password"),
                FieldNode("new", inputType = textPassword, idEntry = "new_password"),
                FieldNode("again", inputType = textPassword, idEntry = "confirm_password"),
            ),
        )
        assertEquals("old", form.password)
        assertEquals(listOf("new", "again"), form.newPasswords)
    }

    @Test
    fun oneTimeCodeFieldsAreNotPasswords() {
        val form = FormParser.parse(listOf(FieldNode("otp", inputType = text, idEntry = "otp_code")))
        assertNull(form.password)
    }

    @Test
    fun onlyKnownBrowsersReportADomain() {
        val chrome = FillTarget.of("com.android.chrome", "LumenBank.example", browsersAllowed = true)
        assertEquals("lumenbank.example", chrome?.webHost)
        // Any other app that claims a domain is matched by its package only.
        val app = FillTarget.of("com.fake.bank", "lumenbank.example", browsersAllowed = true)
        assertNull(app?.webHost)
        assertEquals("com.fake.bank", app?.packageName)
        // Browsers off in Settings: no fill there at all.
        assertNull(FillTarget.of("org.mozilla.firefox", "lumenbank.example", browsersAllowed = false))
        assertTrue(FillTarget.KNOWN_BROWSERS.contains("com.sec.android.app.sbrowser"))
    }

    @Test
    fun oneTimeCodeFields() {
        val byHint = FormParser.parse(listOf(FieldNode("c", autofillHints = listOf("smsOTPCode"))))
        assertEquals("c", byHint.otp)
        assertNull(byHint.username)
        val byHtml = FormParser.parse(
            listOf(FieldNode("c", inputType = text, html = mapOf("autocomplete" to "one-time-code"), webDomain = "x.example")),
        )
        assertEquals("c", byHtml.otp)
        assertTrue(byHtml.fillable)
        val signIn = FormParser.parse(
            listOf(FieldNode("u", autofillHints = listOf("username")), FieldNode("p", autofillHints = listOf("password"))),
        )
        assertNull(signIn.otp)
    }

    @Test
    fun signUpFormsAreRecognised() {
        val form = FormParser.parse(
            listOf(
                FieldNode("e", html = mapOf("type" to "email")),
                FieldNode("p", html = mapOf("type" to "password", "autocomplete" to "new-password")),
            ),
        )
        assertTrue(form.signUp)
        assertEquals(listOf("p"), form.newPasswords)
    }
}
