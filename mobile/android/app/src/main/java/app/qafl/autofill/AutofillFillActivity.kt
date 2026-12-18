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

import android.app.Activity
import android.content.Context
import android.content.Intent
import android.os.Bundle
import android.service.autofill.Dataset
import android.view.autofill.AutofillId
import android.view.autofill.AutofillManager
import android.view.autofill.AutofillValue
import android.widget.RemoteViews
import androidx.core.content.IntentCompat
import app.qafl.QaflApplication
import app.qafl.R

/**
 * Fills an item that has a one-time code and copies the code, in the same tap on the
 * keyboard strip. It draws nothing: it hands Android the values and closes. The code
 * goes to the clipboard Qafl clears after the set time (sensitive, so it is hidden from
 * clipboard previews).
 */
class AutofillFillActivity : Activity() {
    override fun onCreate(savedInstanceState: Bundle?) {
        super.onCreate(savedInstanceState)
        setResult(RESULT_CANCELED)
        val graph = (application as QaflApplication).graph
        graph.autoLock.enforceTimeout()
        val open = graph.session.open.value
        val itemId = intent.getStringExtra(EXTRA_ITEM)
        val usernameId = IntentCompat.getParcelableExtra(intent, EXTRA_USERNAME_ID, AutofillId::class.java)
        val passwordId = IntentCompat.getParcelableExtra(intent, EXTRA_PASSWORD_ID, AutofillId::class.java)
        val pkg = intent.getStringExtra(EXTRA_PACKAGE)
        val host = intent.getStringExtra(EXTRA_HOST)
        if (open == null) {
            // Vault locked between suggestion display and tap: let the user unlock and fill.
            if (pkg != null) {
                val unlockIntent = AutofillSheetActivity.intent(
                    this,
                    FillTarget(pkg, host),
                    usernameId,
                    passwordId,
                    otp = null,
                    autoFill = true,
                ).addFlags(Intent.FLAG_ACTIVITY_FORWARD_RESULT)
                startActivity(unlockIntent)
            }
            finish()
            return
        }
        if (itemId == null) {
            finish()
            return
        }
        val item = open.items.firstOrNull { it.id == itemId }
        @Suppress("DEPRECATION")
        val builder = Dataset.Builder(
            RemoteViews(packageName, R.layout.autofill_suggestion).apply {
                setTextViewText(R.id.autofill_title, item?.title.orEmpty())
                setTextViewText(R.id.autofill_subtitle, item?.subtitle.orEmpty())
            },
        )
        var any = false
        for ((id, key) in listOf(usernameId to "UserName", passwordId to "Password")) {
            if (id == null) continue
            val bytes = runCatching { open.vault.fieldValue(itemId, key) }.getOrNull() ?: continue
            if (bytes.isNotEmpty()) {
                @Suppress("DEPRECATION")
                builder.setValue(id, AutofillValue.forText(bytes.decodeToString()))
                any = true
            }
            bytes.fill(0)
        }
        if (any) {
            if (pkg != null) {
                SignInSessions.picked(
                    FillTarget(pkg, host).sessionKey,
                    itemId,
                    item?.subtitle?.takeIf { it.isNotBlank() },
                )
            }
            runCatching { open.vault.code(itemId, (System.currentTimeMillis() / 1000).toULong()) }.getOrNull()?.let { view ->
                val bytes = if (view.remaining.toInt() <= 5) view.nextCode else view.code
                graph.clipboard.copy(bytes, true, graph.settings.value.clipboardSeconds)
                view.code.fill(0)
                view.nextCode.fill(0)
            }
            setResult(RESULT_OK, Intent().putExtra(AutofillManager.EXTRA_AUTHENTICATION_RESULT, builder.build()))
        }
        finish()
    }

    companion object {
        private const val EXTRA_ITEM = "app.qafl.autofill.ITEM"
        private const val EXTRA_PACKAGE = "app.qafl.autofill.PACKAGE"
        private const val EXTRA_HOST = "app.qafl.autofill.HOST"
        private const val EXTRA_USERNAME_ID = "app.qafl.autofill.USERNAME_ID"
        private const val EXTRA_PASSWORD_ID = "app.qafl.autofill.PASSWORD_ID"

        fun intent(context: Context, target: FillTarget, itemId: String, username: AutofillId?, password: AutofillId?): Intent =
            Intent(context, AutofillFillActivity::class.java)
                .putExtra(EXTRA_ITEM, itemId)
                .putExtra(EXTRA_PACKAGE, target.packageName)
                .putExtra(EXTRA_HOST, target.webHost)
                .putExtra(EXTRA_USERNAME_ID, username)
                .putExtra(EXTRA_PASSWORD_ID, password)
    }
}
