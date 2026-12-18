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

import android.app.PendingIntent
import android.content.Intent
import android.graphics.BlendMode
import android.graphics.drawable.Icon
import android.os.Build
import android.os.Bundle
import android.os.CancellationSignal
import android.service.autofill.AutofillService
import android.service.autofill.Dataset
import android.service.autofill.FillCallback
import android.service.autofill.FillRequest
import android.service.autofill.FillResponse
import android.service.autofill.InlinePresentation
import android.service.autofill.SaveCallback
import android.service.autofill.SaveInfo
import android.service.autofill.SaveRequest
import android.view.autofill.AutofillId
import android.view.autofill.AutofillValue
import android.widget.RemoteViews
import android.widget.inline.InlinePresentationSpec
import androidx.annotation.RequiresApi
import androidx.autofill.inline.UiVersions
import androidx.autofill.inline.v1.InlineSuggestionUi
import app.qafl.QaflApplication
import app.qafl.R
import app.qafl.core.ItemSummary
import app.qafl.data.OpenVault
import java.util.concurrent.atomic.AtomicInteger
import java.util.concurrent.atomic.AtomicLong

/**
 * Qafl's autofill service (MOBILE.md §6). With the vault open and one clear match, the
 * suggestion fills in one tap. Otherwise (locked, several accounts, no match) the
 * suggestion opens the Qafl sheet over the app. Matching runs on the index built in
 * Rust at unlock, so the answer is ready well under 100 ms.
 */
class QaflAutofillService : AutofillService() {
    private val graph get() = (application as QaflApplication).graph
    private val selectionTracker = SelectionTracker()
    private val nextResponseId = AtomicLong(0L)
    private val nextPendingCode = AtomicInteger(0x1000)

    override fun onFillRequest(request: FillRequest, cancellationSignal: CancellationSignal, callback: FillCallback) {
        val response = runCatching { respond(request) }.getOrNull()
        callback.onSuccess(response)
    }

    private fun respond(request: FillRequest): FillResponse? {
        val structure = request.fillContexts.lastOrNull()?.structure ?: return null
        val packageName = structure.activityComponent?.packageName ?: return null
        if (packageName == this.packageName) return null // Never fill Qafl itself.
        val form = FormParser.parse(AssistReader.read(structure))
        if (!form.fillable && !form.signUp) return null
        val settings = graph.settings.value
        val target = FillTarget.of(packageName, form.webDomain, settings.autofillInBrowsers) ?: return null
        // Never autofill explicit non-HTTPS pages (e.g. plaintext http:// downgrade or file://).
        if (target.isWeb && form.webScheme != null && !form.webScheme.equals("https", ignoreCase = true)) {
            return null
        }
        graph.autoLock.enforceTimeout()
        val inline = if (Build.VERSION.SDK_INT >= 30 && settings.inlineSuggestions) InlineRequest(request) else null
        val open = graph.session.open.value
        noteSignInStep(structure, form, target, open)

        val response = FillResponse.Builder()
        val label = target.webHost ?: appLabel(packageName)
        val fillIds = listOfNotNull(form.username, form.password, form.otp)
        // Room on the strip for items, keeping the last slot for "Open Qafl".
        val inlineMax = if (Build.VERSION.SDK_INT >= 30) inline?.maxSuggestions ?: 0 else 0
        val room = if (inlineMax > 0) (inlineMax - 1).coerceIn(0, MAX_ITEMS) else MAX_ITEMS
        var index = 0
        if (open == null) {
            if (graph.session.selected.value == null && graph.session.knownVaults().isEmpty()) {
                return null
            }
            // Locked: one suggestion that opens the sheet; after the fingerprint it fills
            // the clear match by itself.
            val ids = lockedFillIds(form)
            if (ids.isNotEmpty()) {
                response.addDataset(
                    sheetDataset(ids, form, target, getString(R.string.autofill_unlock), label, inline, index++, autoFill = !form.signUp),
                )
            }
        } else {
            val matches = matches(open, target)
            val session = SignInSessions.get(target.sessionKey)
            when {
                form.otp != null && form.password == null -> {
                    val item = session?.itemId?.let { id -> matches.firstOrNull { it.id == id } }
                        ?: matches.singleOrNull { it.hasCode }
                    if (item != null && item.hasCode) {
                        codeDataset(open, item, form.otp, inline, index++)?.let { response.addDataset(it) }
                    }
                }
                form.signUp -> {
                    strongPasswordDataset(form, inline, index++)?.let { response.addDataset(it) }
                }
                else -> {
                    val plan = Suggestions.plan(
                        matches = matches,
                        webHost = target.webHost,
                        session = session,
                        passwordStep = form.password != null && form.username == null,
                        max = room,
                    )
                    for (item in plan.items) {
                        fillDataset(open, item, form, target, inline, index)?.let {
                            response.addDataset(it)
                            index++
                        }
                    }
                    val (title, subtitle) = when (plan.openLabel) {
                        Suggestions.OpenLabel.OpenQafl -> getString(R.string.autofill_open_qafl) to getString(R.string.autofill_open_qafl_sub)
                        Suggestions.OpenLabel.OtherAccounts -> getString(R.string.autofill_other_accounts) to label
                        Suggestions.OpenLabel.NoSavedPassword ->
                            getString(R.string.autofill_no_saved, plan.identifier.orEmpty()) to getString(R.string.autofill_search_or_save)
                    }
                    if (fillIds.isNotEmpty()) {
                        response.addDataset(sheetDataset(fillIds, form, target, title, subtitle, inline, index++, autoFill = false))
                    }
                }
            }
            // Always end with "Open Qafl" on one-time code and sign-up screens too.
            if ((form.otp != null && form.password == null) || form.signUp) {
                val ids = (fillIds + form.newPasswords).distinct()
                if (ids.isNotEmpty()) {
                    response.addDataset(
                        sheetDataset(ids, form, target, getString(R.string.autofill_open_qafl), getString(R.string.autofill_open_qafl_sub), inline, index++, autoFill = false),
                    )
                }
            }
        }
        if (index == 0) return null
        response.setClientState(
            Bundle().apply {
                putString(STATE_SESSION_KEY, target.sessionKey)
                putLong(STATE_RESPONSE_ID, nextResponseId.incrementAndGet())
            },
        )
        saveInfo(form)?.let { response.setSaveInfo(it) }
        return response.build()
    }

    /**
     * Remembers what step one of a sign-in picked or typed (MOBILE.md §6), so the password
     * step offers that account: the item chosen on the strip last time, and the user name
     * typed now. Nothing secret is kept.
     */
    private fun noteSignInStep(
        structure: android.app.assist.AssistStructure,
        form: ParsedForm<AutofillId>,
        target: FillTarget,
        open: OpenVault?,
    ) {
        val key = target.sessionKey
        if (open != null) {
            runCatching {
                val selected = fillEventHistory?.events
                    ?.lastOrNull { it.type == android.service.autofill.FillEventHistory.Event.TYPE_DATASET_SELECTED }
                if (selected != null) {
                    val state = selected.clientState
                    val responseId = if (state != null && state.containsKey(STATE_RESPONSE_ID)) state.getLong(STATE_RESPONSE_ID) else null
                    selectionTracker.record(
                        sessionKey = key,
                        eventSessionKey = state?.getString(STATE_SESSION_KEY),
                        eventResponseId = responseId,
                        datasetId = selected.datasetId,
                        items = open.items,
                    )
                }
            }
        }
        val usernameId = form.username ?: return
        val typed = runCatching { AssistReader.values(structure, setOf(usernameId))[usernameId] }.getOrNull()
        if (!typed.isNullOrBlank()) SignInSessions.typed(key, typed)
    }

    /** Ask Android to offer "Save to Qafl" after a sign-in or sign-up is submitted. */
    private fun saveInfo(form: ParsedForm<AutofillId>): SaveInfo? {
        if (!graph.settings.value.offerToSave) return null
        val password = form.newPasswords.lastOrNull() ?: form.password ?: return null
        var type = SaveInfo.SAVE_DATA_TYPE_PASSWORD
        if (form.username != null) type = type or SaveInfo.SAVE_DATA_TYPE_USERNAME
        val builder = SaveInfo.Builder(type, arrayOf(password))
        form.username?.let { builder.setOptionalIds(arrayOf(it)) }
        builder.setFlags(SaveInfo.FLAG_SAVE_ON_ALL_VIEWS_INVISIBLE)
        return builder.build()
    }

    private fun matches(open: OpenVault, target: FillTarget): List<ItemSummary> {
        val found = runCatching {
            if (target.webHost != null) open.vault.matchesForHost(target.webHost) else open.vault.matchesForApp(target.packageName)
        }.getOrDefault(emptyList())
        val byId = open.items.associateBy { it.id }
        return found.mapNotNull { byId[it] }
    }

    @Suppress("DEPRECATION")
    private fun fillDataset(
        open: OpenVault,
        item: ItemSummary,
        form: ParsedForm<AutofillId>,
        target: FillTarget,
        inline: InlineRequest?,
        index: Int,
    ): Dataset? {
        val presentation = remoteViews(item.title, item.subtitle)
        val builder = Dataset.Builder(presentation)
        builder.setId(ITEM_PREFIX + item.id)
        if (Build.VERSION.SDK_INT >= 30) {
            inline?.presentation(this, item.title, item.subtitle, index, null)?.let { builder.setInlinePresentation(it) }
        }
        val ids = listOfNotNull(form.username, form.password)
        if (ids.isEmpty()) return null
        if (item.hasCode && graph.settings.value.copyCodeAfterFill) {
            // Items with a one-time code fill through a screen with nothing on it, which
            // fills and copies the code in the same tap (no extra step for the user).
            val hasValue = listOf("UserName" to form.username, "Password" to form.password).any { (key, id) ->
                id != null && (runCatching { open.vault.fieldValue(item.id, key) }.getOrNull()?.let { v -> v.isNotEmpty().also { v.fill(0) } } == true)
            }
            if (!hasValue) return null
            for (id in ids) builder.setValue(id, null)
            val intent = AutofillFillActivity.intent(this, target, item.id, form.username, form.password)
            val sender = PendingIntent.getActivity(
                this,
                nextPendingCode.incrementAndGet(),
                intent,
                PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_MUTABLE,
            ).intentSender
            builder.setAuthentication(sender)
            return builder.build()
        }
        var any = false
        form.username?.let { id ->
            val v = runCatching { open.vault.fieldValue(item.id, "UserName") }.getOrNull()
            if (v != null && v.isNotEmpty()) {
                builder.setValue(id, AutofillValue.forText(v.decodeToString()))
                any = true
            }
            v?.fill(0)
        }
        form.password?.let { id ->
            val v = runCatching { open.vault.fieldValue(item.id, "Password") }.getOrNull()
            if (v != null && v.isNotEmpty()) {
                builder.setValue(id, AutofillValue.forText(v.decodeToString()))
                any = true
            }
            v?.fill(0)
        }
        return if (any) builder.build() else null
    }

    /** The item's current one-time code for a code field (the next one in its last 5 seconds). */
    @Suppress("DEPRECATION")
    private fun codeDataset(open: OpenVault, item: ItemSummary, otpId: AutofillId, inline: InlineRequest?, index: Int): Dataset? {
        val view = runCatching { open.vault.code(item.id, (System.currentTimeMillis() / 1000).toULong()) }.getOrNull() ?: return null
        val bytes = if (view.remaining.toInt() <= 5) view.nextCode else view.code
        val code = bytes.decodeToString()
        view.code.fill(0)
        view.nextCode.fill(0)
        if (code.isEmpty()) return null
        val title = getString(R.string.autofill_one_time_code)
        val builder = Dataset.Builder(remoteViews(title, item.title))
        builder.setId(CODE_PREFIX + item.id)
        if (Build.VERSION.SDK_INT >= 30) {
            inline?.presentation(this, title, item.title, index, null)?.let { builder.setInlinePresentation(it) }
        }
        builder.setValue(otpId, AutofillValue.forText(code))
        return builder.build()
    }

    /** A new strong password for a sign-up form, filled into every new password field. */
    @Suppress("DEPRECATION")
    private fun strongPasswordDataset(form: ParsedForm<AutofillId>, inline: InlineRequest?, index: Int): Dataset? {
        if (form.newPasswords.isEmpty()) return null
        val bytes = runCatching {
            app.qafl.core.generatePassword(app.qafl.core.GeneratorOptions(20u, true, true, true, true, true))
        }.getOrNull() ?: return null
        val password = bytes.decodeToString()
        bytes.fill(0)
        val title = getString(R.string.autofill_strong_password)
        val subtitle = getString(R.string.autofill_strong_password_sub)
        val builder = Dataset.Builder(remoteViews(title, subtitle))
        builder.setId(GENERATED_ID)
        if (Build.VERSION.SDK_INT >= 30) {
            inline?.presentation(this, title, subtitle, index, null)?.let { builder.setInlinePresentation(it) }
        }
        for (id in form.newPasswords) builder.setValue(id, AutofillValue.forText(password))
        return builder.build()
    }

    @Suppress("DEPRECATION")
    private fun sheetDataset(
        ids: List<AutofillId>,
        form: ParsedForm<AutofillId>,
        target: FillTarget,
        title: String,
        subtitle: String,
        inline: InlineRequest?,
        index: Int,
        autoFill: Boolean,
    ): Dataset {
        val intent = AutofillSheetActivity.intent(
            this,
            target,
            form.username,
            form.password,
            form.otp,
            autoFill,
            form.newPasswords,
        )
        val sender = PendingIntent.getActivity(
            this,
            nextPendingCode.incrementAndGet(),
            intent,
            PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_MUTABLE,
        ).intentSender
        val presentation = remoteViews(title, subtitle)
        val builder = Dataset.Builder(presentation)
        if (Build.VERSION.SDK_INT >= 30) {
            inline?.presentation(this, title, subtitle, index, null)?.let { builder.setInlinePresentation(it) }
        }
        for (id in ids) builder.setValue(id, null)
        builder.setAuthentication(sender)
        return builder.build()
    }

    private fun remoteViews(title: String, subtitle: String) = RemoteViews(packageName, R.layout.autofill_suggestion).apply {
        setTextViewText(R.id.autofill_title, title)
        setTextViewText(R.id.autofill_subtitle, subtitle)
    }

    private fun appLabel(packageName: String): String = runCatching {
        val info = packageManager.getApplicationInfo(packageName, 0)
        packageManager.getApplicationLabel(info).toString()
    }.getOrDefault(packageName)

    override fun onSaveRequest(request: SaveRequest, callback: SaveCallback) {
        val sender = runCatching { saveSender(request) }.getOrNull()
        if (sender == null) callback.onSuccess() else callback.onSuccess(sender)
    }

    /** Opens the save sheet with what was typed; the values wait in memory, never in the intent. */
    private fun saveSender(request: SaveRequest): android.content.IntentSender? {
        val contexts = request.fillContexts
        val structure = contexts.lastOrNull()?.structure ?: return null
        val packageName = structure.activityComponent?.packageName ?: return null
        if (packageName == this.packageName) return null
        val form = FormParser.parse(AssistReader.read(structure), includeHiddenOrDisabled = true)
        val target = FillTarget.of(packageName, form.webDomain, graph.settings.value.autofillInBrowsers) ?: return null
        val passwordId = form.newPasswords.lastOrNull() ?: form.password ?: return null
        val values = AssistReader.values(structure, setOfNotNull(form.username, passwordId))
        val password = values[passwordId]?.takeIf { it.isNotEmpty() } ?: return null
        var username = form.username?.let { values[it] }.orEmpty().trim()
        if (username.isEmpty() && contexts.size > 1) {
            // Two-step sign-in: recover the typed username from an earlier step's structure.
            for (i in contexts.size - 2 downTo 0) {
                val prevStructure = contexts[i].structure
                val prevForm = FormParser.parse(AssistReader.read(prevStructure), includeHiddenOrDisabled = true)
                val prevUserId = prevForm.username ?: continue
                val prevVal = AssistReader.values(prevStructure, setOf(prevUserId))[prevUserId]?.trim()
                if (!prevVal.isNullOrEmpty()) {
                    username = prevVal
                    break
                }
            }
        }
        if (username.isEmpty()) {
            username = SignInSessions.get(target.sessionKey)?.identifier.orEmpty().trim()
        }
        val token = PendingSaves.put(PendingSave(target, username, password.encodeToByteArray()))
        val intent = AutofillSaveActivity.intent(this, token)
        return PendingIntent.getActivity(
            this,
            nextPendingCode.incrementAndGet(),
            intent,
            PendingIntent.FLAG_UPDATE_CURRENT or PendingIntent.FLAG_IMMUTABLE,
        ).intentSender
    }

    /** The keyboard's inline suggestion slots (Android 11+). */
    @RequiresApi(30)
    private class InlineRequest(request: FillRequest) {
        private val specs: List<InlinePresentationSpec> = request.inlineSuggestionsRequest?.inlinePresentationSpecs.orEmpty()

        /** How many suggestions the keyboard shows; 0 when it has no strip. */
        val maxSuggestions: Int = if (specs.isEmpty()) 0 else request.inlineSuggestionsRequest?.maxSuggestionCount ?: 0

        // InlineSuggestionUi's Content has no public way to hand Android its Slice; reading
        // .slice is how AndroidX's own inline-suggestion samples do it.
        @android.annotation.SuppressLint("RestrictedApi")
        fun presentation(service: AutofillService, title: String, subtitle: String, index: Int, attribution: PendingIntent?): InlinePresentation? {
            if (specs.isEmpty()) return null
            val spec = specs[minOf(index, specs.lastIndex)]
            if (!UiVersions.getVersions(spec.style).contains(UiVersions.INLINE_UI_VERSION_1)) return null
            val pending = attribution ?: PendingIntent.getActivity(
                service,
                0,
                Intent(service, app.qafl.MainActivity::class.java),
                PendingIntent.FLAG_IMMUTABLE,
            )
            val icon = Icon.createWithResource(service, R.drawable.qafl_logo_small).apply { setTintBlendMode(BlendMode.DST) }
            val slice = InlineSuggestionUi.newContentBuilder(pending)
                .setTitle(title)
                .setSubtitle(subtitle)
                .setStartIcon(icon)
                .build()
                .slice
            return InlinePresentation(slice, spec, false)
        }
    }

    internal companion object {
        const val REQUEST_CODE = 0x51
        const val SAVE_REQUEST_CODE = 0x52
        const val FILL_REQUEST_CODE = 0x100

        /**
         * Items offered directly, then "Open Qafl" (spec §1.8): three at most, fewer when the
         * keyboard has less room. More is noise in a keyboard strip.
         */
        const val MAX_ITEMS = 3
        const val ITEM_PREFIX = "item:"
        const val CODE_PREFIX = "code:"
        const val GENERATED_ID = "generated"
        const val STATE_SESSION_KEY = "app.qafl.autofill.SESSION_KEY"
        const val STATE_RESPONSE_ID = "app.qafl.autofill.RESPONSE_ID"
    }
}

/** Fields the locked "Unlock Qafl" chip attaches to, including sign-up-only forms so SaveInfo still fires. */
internal fun <Id> lockedFillIds(form: ParsedForm<Id>): List<Id> =
    listOfNotNull(form.username, form.password, form.otp).ifEmpty { form.newPasswords }

/**
 * Applies a dataset selection from Android's FillEventHistory only when it belongs to the
 * current site/app and has not already been handled, carrying the item's username so a
 * subsequent manual username edit overrides the previous pick.
 */
internal class SelectionTracker {
    private var lastApplied: Pair<Long, String>? = null

    @Synchronized
    fun record(
        sessionKey: String,
        eventSessionKey: String?,
        eventResponseId: Long?,
        datasetId: String?,
        items: List<ItemSummary>,
        now: Long = System.currentTimeMillis(),
    ): Boolean {
        if (eventSessionKey != sessionKey || eventResponseId == null || datasetId == null) return false
        if (!datasetId.startsWith(QaflAutofillService.ITEM_PREFIX)) return false
        val marker = eventResponseId to datasetId
        if (lastApplied == marker) return false
        lastApplied = marker
        val itemId = datasetId.removePrefix(QaflAutofillService.ITEM_PREFIX)
        val identifier = items.firstOrNull { it.id == itemId }?.subtitle?.takeIf { it.isNotBlank() }
        SignInSessions.picked(sessionKey, itemId, identifier, now)
        return true
    }

    @Synchronized
    fun clear() {
        lastApplied = null
    }
}
