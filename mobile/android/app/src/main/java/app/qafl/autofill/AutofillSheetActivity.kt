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
import android.widget.Toast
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
import app.qafl.core.QaflVault
import app.qafl.data.SecureClipboard
import app.qafl.data.UnlockResult
import app.qafl.data.VaultRef
import app.qafl.data.errorMessage
import app.qafl.ui.theme.QaflTheme
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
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
    private var newPasswordIds: List<AutofillId> = emptyList()
    private var otpId: AutofillId? = null
    /** Fill the one clear match by itself once the vault is open (the "Unlock Qafl" chip). */
    private var autoFill = false
    private var autoPrompted = false
    private var searchJob: Job? = null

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
        newPasswordIds = IntentCompat.getParcelableArrayListExtra(intent, EXTRA_NEW_PASSWORD_IDS, AutofillId::class.java).orEmpty()
        otpId = IntentCompat.getParcelableExtra(intent, EXTRA_OTP_ID, AutofillId::class.java)
        autoFill = intent.getBooleanExtra(EXTRA_AUTO_FILL, false)
        state = state.copy(title = target.webHost ?: appLabel(pkg), packageName = pkg, web = target.isWeb)
        setResult(Activity.RESULT_CANCELED)

        setContent {
            val settings by graph.settings.collectAsState()
            val open by graph.session.open.collectAsState()
            val selected by graph.session.selected.collectAsState()
            LaunchedEffect(open?.vault) { refreshMatches() }
            LaunchedEffect(selected?.uri) {
                val ref = selected
                if (open == null && ref != null && !autoPrompted) {
                    graph.awaitSettings()
                    if (graph.session.open.value == null && !autoPrompted) {
                        autoPrompted = true
                        promptBiometric(ref, auto = true)
                    }
                }
            }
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
                    onSearchMode = {
                        state = state.copy(searching = true)
                        search(state.query)
                    },
                    onPassword = { bytes -> selected?.let { unlockWithPassword(it, bytes) } ?: bytes.fill(0) },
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
        val found = ids.mapNotNull { byId[it] }
        // The same order as the keyboard strip; on a password step, the account from step one.
        val plan = Suggestions.plan(
            matches = found,
            webHost = target.webHost,
            session = SignInSessions.get(target.sessionKey),
            passwordStep = passwordId != null && usernameId == null,
            max = found.size.coerceAtLeast(1),
        )
        val rest = Suggestions.rank(found, target.webHost).filterNot { m -> plan.items.any { it.id == m.id } }
        val matches = plan.items + rest
        val shouldSearch = state.searching || matches.isEmpty()
        state = state.copy(matches = matches, searching = shouldSearch)
        if (shouldSearch) search(state.query)
        if (autoFill) {
            autoFill = false
            // After "Unlock Qafl" and the fingerprint: fill the clear match with no extra tap.
            val clear = plan.items.singleOrNull()?.takeIf { plan.openLabel == Suggestions.OpenLabel.OtherAccounts || found.size == 1 }
            if (clear != null) finishWith(clear)
        }
    }

    private fun search(query: String) {
        state = state.copy(query = query)
        searchJob?.cancel()
        val open = graph.session.open.value ?: return
        searchJob = lifecycleScope.launch {
            val found = withContext(Dispatchers.Default) {
                autofillSearchResults(open.items, open.vault, query)
            }
            if (state.query == query) state = state.copy(results = found)
        }
    }

    private fun pick(item: ItemSummary) {
        val matched = state.matches.any { it.id == item.id }
        if (!matched) {
            // Picked by search for an app or site it isn't saved for: ask before filling,
            // and offer to remember the link (§6.2).
            state = state.copy(confirmLink = item)
            return
        }
        finishWith(item)
    }

    private fun confirmLink(item: ItemSummary, link: Boolean) {
        state = state.copy(confirmLink = null)
        if (link) {
            lifecycleScope.launch {
                val host = target.webHost
                val ok = if (host != null) graph.session.linkWeb(item.id, host) else graph.session.linkApp(item.id, target.packageName)
                if (!ok) Toast.makeText(this@AutofillSheetActivity, R.string.autofill_link_failed, Toast.LENGTH_SHORT).show()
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
        val passwordTargets = if (passwordId != null) listOf(passwordId!!) else newPasswordIds
        usernameId?.let { id ->
            val bytes = runCatching { open.vault.fieldValue(item.id, "UserName") }.getOrNull()
            if (bytes != null && bytes.isNotEmpty()) {
                builder.setValue(id, AutofillValue.forText(bytes.decodeToString()))
                any = true
            }
            bytes?.fill(0)
        }
        if (passwordTargets.isNotEmpty()) {
            val bytes = runCatching { open.vault.fieldValue(item.id, "Password") }.getOrNull()
            if (bytes != null && bytes.isNotEmpty()) {
                val value = AutofillValue.forText(bytes.decodeToString())
                for (id in passwordTargets) builder.setValue(id, value)
                any = true
            }
            bytes?.fill(0)
        }
        val otp = otpId
        var filledOtp = false
        if (otp != null && item.hasCode) {
            runCatching { open.vault.code(item.id, (System.currentTimeMillis() / 1000).toULong()) }.getOrNull()?.let { view ->
                val code = (if (view.remaining.toInt() <= 5) view.nextCode else view.code).decodeToString()
                view.code.fill(0)
                view.nextCode.fill(0)
                if (code.isNotEmpty()) {
                    builder.setValue(otp, AutofillValue.forText(code))
                    any = true
                    filledOtp = true
                }
            }
        }
        if (any) {
            SignInSessions.picked(target.sessionKey, item.id, item.subtitle.takeIf { it.isNotBlank() })
            val settings = graph.settings.value
            copyCodeAfterFillIfEnabled(
                vault = open.vault,
                item = item,
                filledOtp = filledOtp,
                copyCodeAfterFill = settings.copyCodeAfterFill,
                clipboard = graph.clipboard,
                clipboardSeconds = settings.clipboardSeconds,
            )
            setResult(Activity.RESULT_OK, Intent().putExtra(AutofillManager.EXTRA_AUTHENTICATION_RESULT, builder.build()))
        }
        finish()
    }

    private fun unlockWithPassword(ref: VaultRef, password: ByteArray) {
        if (state.working) {
            password.fill(0)
            return
        }
        state = state.copy(working = true, error = null)
        lifecycleScope.launch {
            try {
                val result = graph.session.unlockWithPassword(ref, password, null)
                val error = result.errorMessage(this@AutofillSheetActivity, ref.usesKeyFile)
                if (error == null) {
                    graph.biometric.notePasswordUnlock(ref.uri)
                    state = state.copy(working = false, error = null)
                } else {
                    state = state.copy(working = false, error = error, errorCount = state.errorCount + 1)
                }
            } finally {
                if (state.working) state = state.copy(working = false)
            }
        }
    }

    private fun promptBiometric(ref: VaultRef, auto: Boolean) {
        if (state.working || !biometricReady(ref)) return
        val cipher = graph.biometric.decryptCipher(ref.uri)
        if (cipher == null) {
            if (!auto) state = state.copy(error = getString(R.string.error_biometric_changed), errorCount = state.errorCount + 1)
            return
        }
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
                    if (state.working) return
                    val approved = result.cryptoObject?.cipher ?: return
                    val raw = try {
                        graph.biometric.load(ref.uri, approved)
                    } catch (e: Exception) {
                        graph.biometric.delete(ref.uri)
                        state = state.copy(
                            working = false,
                            error = getString(R.string.error_biometric_changed),
                            errorCount = state.errorCount + 1,
                        )
                        return
                    }
                    state = state.copy(working = true, error = null)
                    lifecycleScope.launch {
                        try {
                            val unlockResult = graph.session.unlockWithRawKey(ref, raw)
                            if (unlockResult is UnlockResult.WrongKey) {
                                // Master password changed elsewhere: drop stale wrapped key.
                                graph.biometric.delete(ref.uri)
                            }
                            val error = unlockResult.errorMessage(this@AutofillSheetActivity, ref.usesKeyFile)
                            state = state.copy(
                                working = false,
                                error = error,
                                errorCount = if (error != null) state.errorCount + 1 else state.errorCount,
                            )
                        } finally {
                            if (state.working) state = state.copy(working = false)
                        }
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
        private const val EXTRA_NEW_PASSWORD_IDS = "app.qafl.autofill.NEW_PASSWORD_IDS"
        private const val EXTRA_OTP_ID = "app.qafl.autofill.OTP_ID"
        private const val EXTRA_AUTO_FILL = "app.qafl.autofill.AUTO_FILL"

        fun intent(
            context: Context,
            target: FillTarget,
            username: AutofillId?,
            password: AutofillId?,
            otp: AutofillId? = null,
            autoFill: Boolean = false,
            newPasswords: List<AutofillId> = emptyList(),
        ): Intent =
            Intent(context, AutofillSheetActivity::class.java)
                .putExtra(EXTRA_PACKAGE, target.packageName)
                .putExtra(EXTRA_HOST, target.webHost)
                .putExtra(EXTRA_USERNAME_ID, username)
                .putExtra(EXTRA_PASSWORD_ID, password)
                .putParcelableArrayListExtra(EXTRA_NEW_PASSWORD_IDS, ArrayList(newPasswords))
                .putExtra(EXTRA_OTP_ID, otp)
                .putExtra(EXTRA_AUTO_FILL, autoFill)
    }
}

/**
 * Search results for the autofill sheet: a blank query returns the 30 most recently used
 * items immediately; a non-blank query delegates to the Rust search index.
 */
internal fun autofillSearchResults(
    items: List<ItemSummary>,
    vault: QaflVault,
    query: String,
    byId: Map<String, ItemSummary> = items.associateBy { it.id },
): List<ItemSummary> = if (query.isBlank()) {
    items.sortedByDescending { it.usedUnix }.take(30)
} else {
    runCatching { vault.search(query, 50u) }.getOrDefault(emptyList()).mapNotNull { byId[it] }
}

/**
 * Copies [item]'s current one-time code (or the next code in its last 5 seconds) to
 * [clipboard] when [copyCodeAfterFill] is on, [item] has a code, and no OTP field was
 * already filled directly. Wipes both code buffers before returning.
 */
internal fun copyCodeAfterFillIfEnabled(
    vault: QaflVault,
    item: ItemSummary,
    filledOtp: Boolean,
    copyCodeAfterFill: Boolean,
    clipboard: SecureClipboard,
    clipboardSeconds: Int,
    nowSec: Long = System.currentTimeMillis() / 1000L,
): Boolean {
    if (filledOtp || !item.hasCode || !copyCodeAfterFill) return false
    val view = runCatching { vault.code(item.id, nowSec.toULong()) }.getOrNull() ?: return false
    val bytes = if (view.remaining.toInt() <= 5) view.nextCode else view.code
    val copied = bytes.isNotEmpty()
    if (copied) clipboard.copy(bytes, true, clipboardSeconds)
    view.code.fill(0)
    view.nextCode.fill(0)
    return copied
}
