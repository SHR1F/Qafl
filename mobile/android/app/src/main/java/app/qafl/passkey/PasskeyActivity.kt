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

package app.qafl.passkey

import android.app.Activity
import android.content.Intent
import android.content.pm.Signature
import android.content.pm.SigningInfo
import android.os.Bundle
import android.view.WindowManager
import androidx.activity.compose.setContent
import androidx.activity.enableEdgeToEdge
import androidx.annotation.RequiresApi
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.credentials.CreatePublicKeyCredentialRequest
import androidx.credentials.CreatePublicKeyCredentialResponse
import androidx.credentials.GetCredentialResponse
import androidx.credentials.GetPublicKeyCredentialOption
import androidx.credentials.PublicKeyCredential
import androidx.credentials.exceptions.CreateCredentialUnknownException
import androidx.credentials.exceptions.GetCredentialUnknownException
import androidx.credentials.exceptions.domerrors.InvalidStateError
import androidx.credentials.exceptions.publickeycredential.CreatePublicKeyCredentialDomException
import androidx.credentials.provider.BeginGetCredentialResponse
import androidx.credentials.provider.BeginGetPublicKeyCredentialOption
import androidx.credentials.provider.CallingAppInfo
import androidx.credentials.provider.PendingIntentHandler
import androidx.fragment.app.FragmentActivity
import androidx.lifecycle.lifecycleScope
import app.qafl.QaflApplication
import app.qafl.R
import app.qafl.autofill.SheetUnlocker
import app.qafl.core.PasskeyCreate
import app.qafl.core.QaflException
import app.qafl.core.rpIdMatchesHost
import app.qafl.data.SaveOutcome
import app.qafl.ui.theme.QaflTheme
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.NonCancellable
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

/**
 * Makes or uses a passkey after the system's passkey sheet picked Qafl. It works out who
 * is asking (a browser on Android's privileged list, which vouches for the website, or
 * an app, identified by its signing certificate), unlocks the vault when needed, and
 * confirms it is the phone's owner before signing anything.
 */
@RequiresApi(34)
class PasskeyActivity : FragmentActivity() {
    private val graph get() = (application as QaflApplication).graph
    private var state by mutableStateOf(PasskeyUiState())
    private lateinit var unlocker: SheetUnlocker

    /** The request, read once. */
    private var create: CreatePublicKeyCredentialRequest? = null
    private var createOptions: CreationOptions? = null
    private var get: GetPublicKeyCredentialOption? = null
    private var caller: Caller? = null
    private var itemId: String? = null
    private var verifying = false
    private var verifiedInSession = false
    private var autoPrompted = false

    /** Who asked: a website (via a privileged browser) or an app. */
    private data class Caller(val origin: String, val webHost: String?, val packageName: String)

    override fun attachBaseContext(newBase: android.content.Context) {
        super.attachBaseContext(app.qafl.ui.theme.LatinDigitsContext(newBase))
    }

    override fun onCreate(savedInstanceState: Bundle?) {
        window.setFlags(WindowManager.LayoutParams.FLAG_SECURE, WindowManager.LayoutParams.FLAG_SECURE)
        enableEdgeToEdge()
        super.onCreate(savedInstanceState)
        setResult(Activity.RESULT_CANCELED)
        unlocker = SheetUnlocker(
            this,
            onState = { working, error -> state = state.copy(working = working, error = error) },
            onUnlocked = { verifiedInSession = true },
        )
        itemId = intent.getStringExtra(EXTRA_ITEM)
        val mode = when (intent.action) {
            ACTION_CREATE -> PasskeyMode.Create
            ACTION_GET -> PasskeyMode.Get
            ACTION_UNLOCK -> PasskeyMode.Unlock
            else -> {
                finish()
                return
            }
        }
        state = state.copy(mode = mode)
        when (mode) {
            PasskeyMode.Create -> readCreate()
            PasskeyMode.Get -> readGet()
            PasskeyMode.Unlock -> Unit
        }

        setContent {
            val settings by graph.settings.collectAsState()
            val open by graph.session.open.collectAsState()
            val selected by graph.session.selected.collectAsState()
            LaunchedEffect(open?.vault) { onVaultState(open != null) }
            LaunchedEffect(selected?.uri) {
                val ref = selected
                if (open == null && ref != null && !autoPrompted) {
                    graph.awaitSettings()
                    if (graph.session.open.value == null && !autoPrompted) {
                        autoPrompted = true
                        unlocker.biometric(ref, getString(R.string.biometric_unlock_title), auto = true)
                    }
                }
            }
            QaflTheme(mode = settings.theme, accent = settings.accent) {
                PasskeySheet(
                    state = state.copy(
                        locked = open == null,
                        vaultName = (open?.ref ?: selected)?.name.orEmpty(),
                        biometricReady = selected?.let { unlocker.biometricReady(it) } == true,
                    ),
                    onDismiss = { finish() },
                    onPassword = { bytes -> selected?.let { unlocker.password(it, bytes) } ?: bytes.fill(0) },
                    onBiometric = { selected?.let { unlocker.biometric(it, getString(R.string.biometric_unlock_title)) } },
                    onChoose = { id -> state = state.copy(chosen = id) },
                    onSave = ::save,
                )
            }
        }
    }

    // ------------------------------------------------------------------ who is asking

    private fun resolveCaller(info: CallingAppInfo): Caller? {
        if (info.isOriginPopulated()) {
            // A browser speaking for a website: trusted only when it is on the privileged list.
            val origin = runCatching { info.getOrigin(PrivilegedBrowsers.json(this)) }.getOrNull() ?: return null
            val host = PasskeyJson.webHost(origin) ?: return null
            return Caller(origin.trimEnd('/'), host, info.packageName)
        }
        val cert = callerCertificate(info.signingInfo) ?: return null
        return Caller(PasskeyJson.appOrigin(cert.toByteArray()), null, info.packageName)
    }

    /** The relying party, checked against the website when a browser asked. */
    private fun rpFor(requested: String?, caller: Caller): String? {
        val host = caller.webHost
        if (host == null) return requested?.trim()?.lowercase()?.takeIf { it.isNotEmpty() }
        val rp = (requested ?: host).trim().lowercase()
        return rp.takeIf { rpIdMatchesHost(it, host) }
    }

    private fun readCreate() {
        val request = PendingIntentHandler.retrieveProviderCreateCredentialRequest(intent)
        val call = request?.callingRequest as? CreatePublicKeyCredentialRequest
        val options = call?.let { PasskeyJson.creation(it.requestJson) }
        if (request == null || call == null || options == null) {
            stop(R.string.passkey_failed)
            return
        }
        val who = resolveCaller(request.callingAppInfo)
        if (who == null && request.callingAppInfo.isOriginPopulated()) {
            stop(R.string.passkey_browser_unknown)
            return
        }
        val rp = who?.let { rpFor(options.rpId, it) }
        if (who == null || rp == null) {
            stop(R.string.passkey_wrong_site)
            return
        }
        create = call
        createOptions = options
        caller = who
        state = state.copy(
            site = rp,
            appPackage = if (who.webHost == null) who.packageName else null,
            account = options.userName,
        )
    }

    private fun readGet() {
        val request = PendingIntentHandler.retrieveProviderGetCredentialRequest(intent)
        val option = request?.credentialOptions?.filterIsInstance<GetPublicKeyCredentialOption>()?.firstOrNull()
        val parsed = option?.let { PasskeyJson.request(it.requestJson) }
        if (request == null || option == null || parsed == null || itemId == null) {
            stop(R.string.passkey_failed)
            return
        }
        val who = resolveCaller(request.callingAppInfo)
        if (who == null && request.callingAppInfo.isOriginPopulated()) {
            stop(R.string.passkey_browser_unknown)
            return
        }
        val rp = who?.let { rpFor(parsed.rpId, it) }
        if (who == null || rp == null) {
            stop(R.string.passkey_wrong_site)
            return
        }
        get = option
        caller = who
        state = state.copy(site = rp, appPackage = if (who.webHost == null) who.packageName else null)
    }

    private fun stop(message: Int, invalidState: Boolean = false) {
        val text = getString(message)
        val reply = Intent()
        when (state.mode) {
            PasskeyMode.Create -> {
                val ex = if (invalidState) {
                    CreatePublicKeyCredentialDomException(InvalidStateError(), text)
                } else {
                    CreateCredentialUnknownException(text)
                }
                PendingIntentHandler.setCreateCredentialException(reply, ex)
                setResult(Activity.RESULT_OK, reply)
            }
            PasskeyMode.Get -> {
                PendingIntentHandler.setGetCredentialException(reply, GetCredentialUnknownException(text))
                setResult(Activity.RESULT_OK, reply)
            }
            PasskeyMode.Unlock -> Unit
        }
        state = state.copy(stop = text)
    }

    // ------------------------------------------------------------------ after unlock

    private fun onVaultState(unlocked: Boolean) {
        if (!unlocked || state.stop != null) return
        when (state.mode) {
            PasskeyMode.Create -> prepareCreate()
            PasskeyMode.Get -> confirmAndSign()
            PasskeyMode.Unlock -> finishUnlock()
        }
    }

    private fun prepareCreate() {
        val open = graph.session.open.value ?: return
        val options = createOptions ?: return
        val who = caller ?: return
        val exists = runCatching { open.vault.hasPasskeyCredential(state.site, options.excludeIds) }.getOrDefault(false)
        if (options.excludeIds.isNotEmpty() && exists) {
            stop(R.string.passkey_exists, invalidState = true)
            return
        }
        val ids = runCatching {
            if (who.webHost != null) open.vault.matchesForHost(who.webHost) else open.vault.matchesForApp(who.packageName)
        }.getOrDefault(emptyList())
        val byId = open.items.associateBy { it.id }
        val existing = ids.mapNotNull { byId[it] }.filter { !it.hasPasskey }.map {
            PasskeyChoice(it.id, it.title, it.subtitle, it.tileLetter, it.tileHue.toInt())
        }
        val fresh = PasskeyChoice(null, getString(R.string.passkey_new_item), state.site, "", 0)
        state = state.copy(choices = existing + fresh, chosen = existing.firstOrNull()?.itemId)
    }

    private fun save() {
        val call = create ?: return
        val options = createOptions ?: return
        val who = caller ?: return
        if (state.working || verifying) return
        if (verifiedInSession) {
            commitCreate(call, options, who)
            return
        }
        // WebAuthn registration attests UV=1: verify the phone's owner if the vault was already open.
        verifying = true
        unlocker.verifyUser(
            getString(R.string.passkey_confirm_title),
            getString(R.string.passkey_confirm_sub, state.site, options.userName.ifEmpty { state.site }),
            onVerified = {
                verifying = false
                verifiedInSession = true
                commitCreate(call, options, who)
            },
            onCancel = { verifying = false },
        )
    }

    private fun commitCreate(
        call: CreatePublicKeyCredentialRequest,
        options: CreationOptions,
        who: Caller,
    ) {
        if (state.working) return
        val rp = state.site
        val clientJson = PasskeyJson.clientData("webauthn.create", options.challenge, who.origin, if (who.webHost == null) who.packageName else null)
        val request = PasskeyCreate(
            rpId = rp,
            rpName = options.rpName,
            userId = options.userId,
            userName = options.userName,
            algorithms = options.algorithms,
            clientDataJson = clientJson,
            clientDataHash = call.clientDataHash,
            origin = if (who.webHost != null) "https://$rp" else "androidapp://${who.packageName}",
        )
        state = state.copy(working = true, error = null)
        lifecycleScope.launch {
            val result = withContext(NonCancellable) {
                runCatching { graph.session.change { it.createPasskey(request, state.chosen, null) } }
            }
            val pair = result.getOrNull()
            val created = pair?.first
            val outcome = pair?.second
            if (created == null || outcome == null || outcome == SaveOutcome.Conflict) {
                val message = when {
                    result.exceptionOrNull() is QaflException.UnsupportedPasskey -> R.string.passkey_unsupported
                    outcome == SaveOutcome.Conflict -> R.string.toast_conflict
                    else -> R.string.passkey_failed
                }
                state = state.copy(working = false)
                stop(message)
                return@launch
            }
            val reply = Intent()
            PendingIntentHandler.setCreateCredentialResponse(reply, CreatePublicKeyCredentialResponse(created.responseJson))
            setResult(Activity.RESULT_OK, reply)
            finish()
        }
    }

    private fun confirmAndSign() {
        val option = get ?: return
        val who = caller ?: return
        val id = itemId ?: return
        if (verifying) return
        val open = graph.session.open.value ?: return
        if (verifiedInSession) {
            verifying = true
            sign(option, who, id)
            return
        }
        verifying = true
        val title = open.items.firstOrNull { it.id == id }?.subtitle.orEmpty()
        unlocker.verifyUser(
            getString(R.string.passkey_confirm_title),
            getString(R.string.passkey_confirm_sub, state.site, title.ifEmpty { state.site }),
            onVerified = { sign(option, who, id) },
            onCancel = { finish() },
        )
    }

    private fun sign(option: GetPublicKeyCredentialOption, who: Caller, id: String) {
        val parsed = PasskeyJson.request(option.requestJson) ?: return finish()
        val clientJson = PasskeyJson.clientData("webauthn.get", parsed.challenge, who.origin, if (who.webHost == null) who.packageName else null)
        lifecycleScope.launch {
            val open = graph.session.open.value ?: return@launch finish()
            val json = withContext(Dispatchers.Default) {
                runCatching { open.vault.passkeyAssertion(id, clientJson, option.clientDataHash) }
            }
            val response = json.getOrNull()
            if (response == null) {
                stop(if (json.exceptionOrNull() is QaflException.UnsupportedPasskey) R.string.passkey_unsupported_key else R.string.passkey_failed)
                return@launch
            }
            val reply = Intent()
            PendingIntentHandler.setGetCredentialResponse(reply, GetCredentialResponse(PublicKeyCredential(response)))
            setResult(Activity.RESULT_OK, reply)
            finish()
        }
    }

    /** After unlocking from the system sheet: hand back the passkeys that are now visible. */
    private fun finishUnlock() {
        val open = graph.session.open.value ?: return
        val begin = PendingIntentHandler.retrieveBeginGetCredentialRequest(intent)
        if (begin == null) {
            finish()
            return
        }
        val options = begin.beginGetCredentialOptions.filterIsInstance<BeginGetPublicKeyCredentialOption>()
        val fallbackHost = begin.callingAppInfo?.let { info ->
            if (info.isOriginPopulated()) {
                runCatching { info.getOrigin(PrivilegedBrowsers.json(this)) }.getOrNull()?.let { PasskeyJson.webHost(it) }
            } else {
                null
            }
        }
        val entries = runCatching { QaflCredentialService.entries(this, open, options, fallbackHost) }.getOrDefault(emptyList())
        val reply = Intent()
        PendingIntentHandler.setBeginGetCredentialResponse(reply, BeginGetCredentialResponse.Builder().setCredentialEntries(entries).build())
        setResult(Activity.RESULT_OK, reply)
        finish()
    }

    companion object {
        const val ACTION_CREATE = "app.qafl.passkey.CREATE"
        const val ACTION_GET = "app.qafl.passkey.GET"
        const val ACTION_UNLOCK = "app.qafl.passkey.UNLOCK"
        const val EXTRA_ITEM = "app.qafl.passkey.ITEM"
    }
}

/**
 * The certificate an app is signed with today, which is the one websites list for their app.
 * The signing history starts with the oldest one, so an app that changed its key would be
 * introduced with a certificate the website no longer knows.
 */
internal fun callerCertificate(signing: SigningInfo): Signature? = signing.apkContentsSigners?.firstOrNull()
