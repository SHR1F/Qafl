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
import android.view.WindowManager
import android.view.autofill.AutofillId
import android.view.autofill.AutofillManager
import android.view.autofill.AutofillValue
import android.widget.RemoteViews
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.biometric.BiometricManager.Authenticators.BIOMETRIC_STRONG
import androidx.biometric.BiometricPrompt
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.core.content.ContextCompat
import androidx.core.content.IntentCompat
import androidx.fragment.app.FragmentActivity
import androidx.lifecycle.lifecycleScope
import app.qafl.QaflApplication
import app.qafl.R
import app.qafl.core.ItemSummary
import app.qafl.data.UnlockResult
import app.qafl.data.VaultRef
import app.qafl.ui.theme.QaflTheme
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

/**
 * The Qafl sheet over the app being filled (MOBILE.md §6.2): unlock when locked, the
 * best match with a Fill button, the other accounts, and search. The user never leaves
 * the app they were in.
 */
class AutofillSheetActivity : FragmentActivity() {
    private val graph get() = (application as QaflApplication).graph
    private lateinit var target: FillTarget
    private var usernameId: AutofillId? = null
    private var passwordId: AutofillId? = null

    private var state by mutableStateOf(SheetUiState())

    override fun attachBaseContext(newBase: Context) {
        super.attachBaseContext(app.qafl.ui.theme.LatinDigitsContext(newBase))
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        window.setFlags(WindowManager.LayoutParams.FLAG_SECURE, WindowManager.LayoutParams.FLAG_SECURE)
        enableEdgeToEdge()
        super.onCreate(savedInstanceState)
        val pkg = intent.getStringExtra(EXTRA_PACKAGE)
        if (pkg == null) {
            finish()
            return
        }
        target = FillTarget(pkg, intent.getStringExtra(EXTRA_HOST))
        usernameId = IntentCompat.getParcelableExtra(intent, EXTRA_USERNAME_ID, AutofillId::class.java)
        passwordId = IntentCompat.getParcelableExtra(intent, EXTRA_PASSWORD_ID, AutofillId::class.java)
        state = state.copy(title = target.webHost ?: appLabel(pkg), packageName = pkg, web = target.isWeb)
        setResult(Activity.RESULT_CANCELED)

        setContent {
            val settings by graph.settings.collectAsState()
            val open by graph.session.open.collectAsState()
            val selected by graph.session.selected.collectAsState()
            LaunchedEffect(open) { refreshMatches() }
            LaunchedEffect(Unit) { if (open == null) selected?.let { promptBiometric(it, auto = true) } }
            QaflTheme(mode = settings.theme, accent = settings.accent) {
                AutofillSheet(
                    state = state.copy(
                        locked = open == null,
                        vaultName = (open?.ref ?: selected)?.name.orEmpty(),
                        biometricReady = selected?.let { biometricReady(it) } == true,
                    ),
                    onDismiss = { finish() },
                    onFill = ::pick,
                    onQuery = ::search,
                    onSearchMode = { state = state.copy(searching = true) },
                    onPassword = { bytes -> selected?.let { unlockWithPassword(it, bytes) } },
                    onBiometric = { selected?.let { promptBiometric(it, auto = false) } },
                    onConfirmLink = ::confirmLink,
                )
            }
        }
    }

    private fun biometricReady(ref: VaultRef): Boolean {
        val s = graph.settings.value
        val bio = graph.biometric
        return s.biometric && bio.available() && bio.hasKey(ref.uri) && !bio.passwordDue(ref.uri, s.passwordEveryDays)
    }

    private fun refreshMatches() {
        val open = graph.session.open.value ?: return
        val ids = runCatching {
            if (target.webHost != null) open.vault.matchesForHost(target.webHost!!) else open.vault.matchesForApp(target.packageName)
        }.getOrDefault(emptyList())
        val byId = open.items.associateBy { it.id }
        val matches = ids.mapNotNull { byId[it] }
        state = state.copy(matches = matches, searching = state.searching || matches.isEmpty())
    }

    private fun search(query: String) {
        state = state.copy(query = query)
        val open = graph.session.open.value ?: return
        lifecycleScope.launch {
            val found = withContext(Dispatchers.Default) {
                if (query.isBlank()) {
                    open.items.sortedByDescending { it.usedUnix }.take(30)
                } else {
                    val byId = open.items.associateBy { it.id }
                    runCatching { open.vault.search(query, 50u) }.getOrDefault(emptyList()).mapNotNull { byId[it] }
                }
            }
            if (state.query == query) state = state.copy(results = found)
        }
    }

    private fun pick(item: ItemSummary) {
        val matched = state.matches.any { it.id == item.id }
        if (!matched && !target.isWeb) {
            // Picked by search for an unlinked app: ask once before linking (§6.2).
            state = state.copy(confirmLink = item)
            return
        }
        finishWith(item)
    }

    private fun confirmLink(item: ItemSummary, link: Boolean) {
        state = state.copy(confirmLink = null)
        if (link) {
            lifecycleScope.launch {
                val ok = graph.session.linkApp(item.id, target.packageName)
                if (!ok) state = state.copy(message = getString(R.string.autofill_link_failed))
                finishWith(item)
            }
        } else {
            finishWith(item)
        }
    }

    @Suppress("DEPRECATION")
    private fun finishWith(item: ItemSummary) {
        val open = graph.session.open.value ?: return
        val presentation = RemoteViews(packageName, R.layout.autofill_suggestion).apply {
            setTextViewText(R.id.autofill_title, item.title)
            setTextViewText(R.id.autofill_subtitle, item.subtitle)
        }
        val builder = Dataset.Builder(presentation)
        var any = false
        for ((id, key) in listOf(usernameId to "UserName", passwordId to "Password")) {
            if (id == null) continue
            val bytes = runCatching { open.vault.fieldValue(item.id, key) }.getOrNull() ?: continue
            if (bytes.isNotEmpty()) {
                builder.setValue(id, AutofillValue.forText(bytes.decodeToString()))
                any = true
            }
            bytes.fill(0)
        }
        if (any) {
            setResult(Activity.RESULT_OK, Intent().putExtra(AutofillManager.EXTRA_AUTHENTICATION_RESULT, builder.build()))
        }
        finish()
    }

    private fun unlockWithPassword(ref: VaultRef, password: ByteArray) {
        state = state.copy(working = true, error = null)
        lifecycleScope.launch {
            val result = graph.session.unlockWithPassword(ref, password, null)
            state = state.copy(working = false)
            if (result == UnlockResult.Success) {
                graph.biometric.notePasswordUnlock(ref.uri)
            } else {
                state = state.copy(error = getString(R.string.error_wrong_password), errorCount = state.errorCount + 1)
            }
        }
    }

    @Suppress("UNUSED_PARAMETER")
    private fun promptBiometric(ref: VaultRef, auto: Boolean) {
        if (!biometricReady(ref)) return
        val cipher = graph.biometric.decryptCipher(ref.uri) ?: return
        val info = BiometricPrompt.PromptInfo.Builder()
            .setTitle(getString(R.string.autofill_sign_in_to, state.title))
            .setSubtitle(getString(R.string.biometric_unlock_sub))
            .setNegativeButtonText(getString(R.string.biometric_use_password))
            .setAllowedAuthenticators(BIOMETRIC_STRONG)
            .setConfirmationRequired(false)
            .build()
        BiometricPrompt(
            this,
            ContextCompat.getMainExecutor(this),
            object : BiometricPrompt.AuthenticationCallback() {
                override fun onAuthenticationSucceeded(result: BiometricPrompt.AuthenticationResult) {
                    val approved = result.cryptoObject?.cipher ?: return
                    val raw = runCatching { graph.biometric.load(ref.uri, approved) }.getOrNull() ?: return
                    lifecycleScope.launch {
                        state = state.copy(working = true)
                        graph.session.unlockWithRawKey(ref, raw)
                        state = state.copy(working = false)
                    }
                }
            },
        ).authenticate(info, BiometricPrompt.CryptoObject(cipher))
    }

    private fun appLabel(packageName: String): String = runCatching {
        val info = packageManager.getApplicationInfo(packageName, 0)
        packageManager.getApplicationLabel(info).toString()
    }.getOrDefault(packageName)

    companion object {
        private const val EXTRA_PACKAGE = "app.qafl.autofill.PACKAGE"
        private const val EXTRA_HOST = "app.qafl.autofill.HOST"
        private const val EXTRA_USERNAME_ID = "app.qafl.autofill.USERNAME_ID"
        private const val EXTRA_PASSWORD_ID = "app.qafl.autofill.PASSWORD_ID"

        fun intent(context: Context, target: FillTarget, username: AutofillId?, password: AutofillId?): Intent =
            Intent(context, AutofillSheetActivity::class.java)
                .putExtra(EXTRA_PACKAGE, target.packageName)
                .putExtra(EXTRA_HOST, target.webHost)
                .putExtra(EXTRA_USERNAME_ID, username)
                .putExtra(EXTRA_PASSWORD_ID, password)
    }
}
