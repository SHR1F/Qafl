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

import android.app.PendingIntent
import android.content.Intent
import android.os.CancellationSignal
import android.os.OutcomeReceiver
import androidx.annotation.RequiresApi
import androidx.credentials.exceptions.ClearCredentialException
import androidx.credentials.exceptions.CreateCredentialException
import androidx.credentials.exceptions.CreateCredentialUnknownException
import androidx.credentials.exceptions.GetCredentialException
import androidx.credentials.exceptions.GetCredentialUnknownException
import androidx.credentials.provider.AuthenticationAction
import androidx.credentials.provider.BeginCreateCredentialRequest
import androidx.credentials.provider.BeginCreateCredentialResponse
import androidx.credentials.provider.BeginCreatePublicKeyCredentialRequest
import androidx.credentials.provider.BeginGetCredentialRequest
import androidx.credentials.provider.BeginGetCredentialResponse
import androidx.credentials.provider.BeginGetPublicKeyCredentialOption
import androidx.credentials.provider.CreateEntry
import androidx.credentials.provider.CredentialEntry
import androidx.credentials.provider.CredentialProviderService
import androidx.credentials.provider.ProviderClearCredentialStateRequest
import androidx.credentials.provider.PublicKeyCredentialEntry
import app.qafl.QaflApplication
import app.qafl.R
import app.qafl.data.OpenVault

/**
 * Qafl as a passkey provider (Android 14+, MOBILE.md §9 M5). Passkeys are stored in
 * KeePassXC's `KPEX_PASSKEY_*` format, so they also work from the desktop browser
 * extension. This service only lists choices; every passkey is made or used in
 * [PasskeyActivity], after the user confirms it is them.
 */
@RequiresApi(34)
class QaflCredentialService : CredentialProviderService() {
    private val graph get() = (application as QaflApplication).graph

    override fun onBeginCreateCredentialRequest(
        request: BeginCreateCredentialRequest,
        cancellationSignal: CancellationSignal,
        callback: OutcomeReceiver<BeginCreateCredentialResponse, CreateCredentialException>,
    ) {
        if (request !is BeginCreatePublicKeyCredentialRequest) {
            callback.onError(CreateCredentialUnknownException("Qafl only saves passkeys"))
            return
        }
        graph.autoLock.enforceTimeout()
        val vault = graph.session.open.value?.ref ?: graph.session.selected.value ?: graph.session.knownVaults().firstOrNull()
        if (vault == null) {
            callback.onResult(BeginCreateCredentialResponse.Builder().build())
            return
        }
        val entry = CreateEntry.Builder(vault.name, pending(PasskeyActivity.ACTION_CREATE, null, CREATE_CODE))
            .setDescription(getString(R.string.passkey_provider_name))
            .build()
        callback.onResult(BeginCreateCredentialResponse.Builder().addCreateEntry(entry).build())
    }

    override fun onBeginGetCredentialRequest(
        request: BeginGetCredentialRequest,
        cancellationSignal: CancellationSignal,
        callback: OutcomeReceiver<BeginGetCredentialResponse, GetCredentialException>,
    ) {
        val options = request.beginGetCredentialOptions.filterIsInstance<BeginGetPublicKeyCredentialOption>()
        if (options.isEmpty()) {
            callback.onResult(BeginGetCredentialResponse.Builder().build())
            return
        }
        graph.autoLock.enforceTimeout()
        val open = graph.session.open.value
        if (open == null) {
            if (graph.session.selected.value == null && graph.session.knownVaults().isEmpty()) {
                callback.onResult(BeginGetCredentialResponse.Builder().build())
                return
            }
            val action = AuthenticationAction(getString(R.string.passkey_unlock_action), pending(PasskeyActivity.ACTION_UNLOCK, null, UNLOCK_CODE))
            callback.onResult(BeginGetCredentialResponse.Builder().addAuthenticationAction(action).build())
            return
        }
        try {
            val fallbackHost = request.callingAppInfo?.let { info ->
                if (info.isOriginPopulated()) {
                    runCatching { info.getOrigin(PrivilegedBrowsers.json(this)) }.getOrNull()?.let { PasskeyJson.webHost(it) }
                } else {
                    null
                }
            }
            callback.onResult(
                BeginGetCredentialResponse.Builder()
                    .setCredentialEntries(entries(this, open, options, fallbackHost))
                    .build(),
            )
        } catch (e: RuntimeException) {
            callback.onError(GetCredentialUnknownException("Qafl could not list passkeys"))
        }
    }

    override fun onClearCredentialStateRequest(
        request: ProviderClearCredentialStateRequest,
        cancellationSignal: CancellationSignal,
        callback: OutcomeReceiver<Void?, ClearCredentialException>,
    ) {
        callback.onResult(null)
    }

    private fun pending(action: String, itemId: String?, code: Int): PendingIntent {
        val intent = Intent(this, PasskeyActivity::class.java).setAction(action)
        if (itemId != null) intent.putExtra(PasskeyActivity.EXTRA_ITEM, itemId)
        return PendingIntent.getActivity(this, code, intent, PendingIntent.FLAG_MUTABLE or PendingIntent.FLAG_UPDATE_CURRENT)
    }

    companion object {
        private const val CREATE_CODE = 0x5101
        private const val UNLOCK_CODE = 0x5102
        private const val GET_CODE_BASE = 0x5200

        /** One entry per stored passkey for the relying parties asked about. */
        fun entries(
            service: android.content.Context,
            open: OpenVault,
            options: List<BeginGetPublicKeyCredentialOption>,
            fallbackRpId: String? = null,
        ): List<CredentialEntry> {
            val out = mutableListOf<CredentialEntry>()
            var code = GET_CODE_BASE
            for (option in options) {
                val parsed = PasskeyJson.request(option.requestJson) ?: continue
                val rpId = parsed.rpId ?: fallbackRpId ?: continue
                val allowed = parsed.allowIds.map { it.trimEnd('=') }.toSet()
                for (match in open.vault.passkeysFor(rpId)) {
                    if (!match.supported) continue
                    if (allowed.isNotEmpty() && match.credentialId.trimEnd('=') !in allowed) continue
                    val intent = Intent(service, PasskeyActivity::class.java)
                        .setAction(PasskeyActivity.ACTION_GET)
                        .putExtra(PasskeyActivity.EXTRA_ITEM, match.itemId)
                    val pending = PendingIntent.getActivity(
                        service,
                        code++,
                        intent,
                        PendingIntent.FLAG_MUTABLE or PendingIntent.FLAG_UPDATE_CURRENT,
                    )
                    out += PublicKeyCredentialEntry.Builder(service, match.username.ifEmpty { match.title }, pending, option)
                        .setDisplayName(match.title)
                        .build()
                }
            }
            return out
        }
    }
}
