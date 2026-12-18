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
import android.content.Intent
import android.os.Bundle
import android.view.WindowManager
import android.widget.Toast
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.fragment.app.FragmentActivity
import androidx.lifecycle.lifecycleScope
import app.qafl.QaflApplication
import app.qafl.R
import app.qafl.data.SaveOutcome
import app.qafl.ui.theme.QaflTheme
import kotlinx.coroutines.NonCancellable
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

/** The "Save to Qafl" sheet Android's save prompt opens (MOBILE.md §6.2). */
class AutofillSaveActivity : FragmentActivity() {
    private val graph get() = (application as QaflApplication).graph
    private var token: String? = null
    private var pending: PendingSave? = null
    private var state by mutableStateOf(SaveUiState())
    private lateinit var unlocker: SheetUnlocker
    private var autoPrompted = false

    override fun attachBaseContext(newBase: Context) {
        super.attachBaseContext(app.qafl.ui.theme.LatinDigitsContext(newBase))
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        window.setFlags(WindowManager.LayoutParams.FLAG_SECURE, WindowManager.LayoutParams.FLAG_SECURE)
        enableEdgeToEdge()
        super.onCreate(savedInstanceState)
        unlocker = SheetUnlocker(this) { working, error -> state = state.copy(working = working, error = error) }
        val t = intent.getStringExtra(EXTRA_TOKEN)
        val save = t?.let { PendingSaves.peek(it) }
        if (t == null || save == null) {
            finish()
            return
        }
        token = t
        pending = save
        val label = save.target.webHost ?: appLabel(save.target.packageName)
        state = state.copy(title = label, username = save.username, itemTitle = label)

        setContent {
            val settings by graph.settings.collectAsState()
            val open by graph.session.open.collectAsState()
            val selected by graph.session.selected.collectAsState()
            LaunchedEffect(open?.vault) { if (open != null) loadChoices() }
            LaunchedEffect(selected?.uri) {
                val ref = selected
                if (open == null && ref != null && !autoPrompted) {
                    graph.awaitSettings()
                    if (graph.session.open.value == null && !autoPrompted) {
                        autoPrompted = true
                        unlocker.biometric(ref, getString(R.string.save_title), auto = true)
                    }
                }
            }
            QaflTheme(mode = settings.theme, accent = settings.accent) {
                SaveSheet(
                    state = state.copy(
                        locked = open == null,
                        vaultName = (open?.ref ?: selected)?.name.orEmpty(),
                        biometricReady = selected?.let { unlocker.biometricReady(it) } == true,
                    ),
                    onDismiss = { finish() },
                    onPassword = { bytes -> selected?.let { unlocker.password(it, bytes) } ?: bytes.fill(0) },
                    onBiometric = { selected?.let { unlocker.biometric(it, getString(R.string.save_title)) } },
                    onChoose = { id -> state = state.copy(chosen = id, updating = id != null) },
                    onItemTitle = { title -> state = state.copy(itemTitle = title) },
                    onSave = ::save,
                )
            }
        }
    }

    override fun onDestroy() {
        if (!isChangingConfigurations) {
            token?.let { PendingSaves.discard(it) }
            pending?.password?.fill(0)
        }
        super.onDestroy()
    }

    private fun loadChoices() {
        if (state.working) return
        val open = graph.session.open.value ?: return
        val target = pending?.target ?: return
        val ids = runCatching {
            if (target.webHost != null) open.vault.matchesForHost(target.webHost) else open.vault.matchesForApp(target.packageName)
        }.getOrDefault(emptyList())
        val byId = open.items.associateBy { it.id }
        val matches = Suggestions.rank(ids.mapNotNull { byId[it] }, target.webHost)
        val typedUser = pending?.username.orEmpty()
        // A changed password: the item with the same user name. A new login: a new item.
        val sameUser = matches.filter { typedUser.isNotBlank() && Suggestions.sameIdentifier(it.subtitle, typedUser) }
        val dedupCandidates = when {
            sameUser.isNotEmpty() -> sameUser
            typedUser.isBlank() && matches.size == 1 -> matches
            else -> emptyList()
        }
        val password = pending?.password
        if (password != null && dedupCandidates.any { samePassword(open, it.id, password) }) {
            // Nothing changed: that login is already saved with this password.
            finish()
            return
        }
        val existing = matches.map { SaveChoice(it.id, it.title, it.subtitle, it.tileLetter, it.tileHue.toInt()) }
        val fresh = SaveChoice(null, "", "", "", 0)
        val chosen = when {
            sameUser.isNotEmpty() -> sameUser.first().id
            typedUser.isBlank() && matches.size == 1 -> matches.first().id
            else -> null
        }
        state = state.copy(choices = existing + fresh, chosen = chosen, updating = chosen != null)
    }

    private fun samePassword(open: app.qafl.data.OpenVault, id: String, typed: ByteArray): Boolean {
        val saved = runCatching { open.vault.fieldValue(id, "Password") }.getOrNull() ?: return false
        val same = java.security.MessageDigest.isEqual(saved, typed)
        saved.fill(0)
        return same
    }

    private fun save() {
        val save = pending ?: return
        if (state.working) return
        val chosen = state.chosen
        val title = state.itemTitle.trim().ifEmpty { state.title }
        val usernameBytes = save.username.encodeToByteArray()
        val passwordCopy = save.password.copyOf()
        state = state.copy(working = true, error = null)
        lifecycleScope.launch {
            val result = withContext(NonCancellable) {
                runCatching {
                    graph.session.change {
                        it.saveLogin(
                            chosen,
                            title,
                            usernameBytes,
                            passwordCopy,
                            save.target.webHost,
                            if (save.target.webHost == null) save.target.packageName else null,
                        )
                    }
                }.getOrNull()
            }
            usernameBytes.fill(0)
            passwordCopy.fill(0)
            val outcome = result?.second
            if (result == null || outcome == null) {
                state = state.copy(working = false, error = getString(R.string.error_save_failed))
                return@launch
            }
            token?.let { PendingSaves.discard(it) }
            token = null
            pending = null
            val message = when (outcome) {
                SaveOutcome.Conflict -> R.string.toast_conflict
                SaveOutcome.OfflineOnly -> R.string.toast_saved_phone
                is SaveOutcome.Saved, is SaveOutcome.Merged -> R.string.save_done
            }
            Toast.makeText(this@AutofillSaveActivity, message, Toast.LENGTH_SHORT).show()
            finish()
        }
    }

    private fun appLabel(packageName: String): String = runCatching {
        val info = packageManager.getApplicationInfo(packageName, 0)
        packageManager.getApplicationLabel(info).toString()
    }.getOrDefault(packageName)

    companion object {
        private const val EXTRA_TOKEN = "app.qafl.autofill.SAVE_TOKEN"

        fun intent(context: Context, token: String): Intent =
            Intent(context, AutofillSaveActivity::class.java).putExtra(EXTRA_TOKEN, token)
    }
}
