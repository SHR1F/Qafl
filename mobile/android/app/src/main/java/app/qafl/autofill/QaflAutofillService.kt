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
import android.os.CancellationSignal
import android.service.autofill.AutofillService
import android.service.autofill.Dataset
import android.service.autofill.FillCallback
import android.service.autofill.FillRequest
import android.service.autofill.FillResponse
import android.service.autofill.InlinePresentation
import android.service.autofill.SaveCallback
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

/**
 * Qafl's autofill service (MOBILE.md §6). With the vault open and one clear match, the
 * suggestion fills in one tap. Otherwise (locked, several accounts, no match) the
 * suggestion opens the Qafl sheet over the app. Matching runs on the index built in
 * Rust at unlock, so the answer is ready well under 100 ms.
 */
class QaflAutofillService : AutofillService() {
    private val graph get() = (application as QaflApplication).graph

    override fun onFillRequest(request: FillRequest, cancellationSignal: CancellationSignal, callback: FillCallback) {
        val response = runCatching { respond(request) }.getOrNull()
        callback.onSuccess(response)
    }

    private fun respond(request: FillRequest): FillResponse? {
        val structure = request.fillContexts.lastOrNull()?.structure ?: return null
        val packageName = structure.activityComponent?.packageName ?: return null
        if (packageName == this.packageName) return null // Never fill Qafl itself.
        val form = FormParser.parse(AssistReader.read(structure))
        if (!form.fillable) return null
        val settings = graph.settings.value
        val target = FillTarget.of(packageName, form.webDomain, settings.autofillInBrowsers) ?: return null
        val ids = listOfNotNull(form.username, form.password)
        val inline = if (Build.VERSION.SDK_INT >= 30 && settings.inlineSuggestions) InlineRequest(request) else null

        val open = graph.session.open.value
        val response = FillResponse.Builder()
        val label = target.webHost ?: appLabel(packageName)
        if (open == null) {
            // Locked: one suggestion that opens the sheet, which asks for the fingerprint.
            response.addDataset(sheetDataset(ids, form, target, getString(R.string.autofill_unlock), label, inline, 0))
        } else {
            val matches = matches(open, target)
            when (matches.size) {
                1 -> response.addDataset(fillDataset(open, matches.first(), form, inline, 0) ?: return null)
                0 -> response.addDataset(sheetDataset(ids, form, target, getString(R.string.autofill_search), label, inline, 0))
                else -> response.addDataset(
                    sheetDataset(ids, form, target, getString(R.string.autofill_choose, matches.size), label, inline, 0),
                )
            }
        }
        return response.build()
    }

    private fun matches(open: OpenVault, target: FillTarget): List<ItemSummary> {
        val found = runCatching {
            if (target.webHost != null) open.vault.matchesForHost(target.webHost) else open.vault.matchesForApp(target.packageName)
        }.getOrDefault(emptyList())
        val byId = open.items.associateBy { it.id }
        return found.mapNotNull { byId[it] }
    }

    @Suppress("DEPRECATION")
    private fun fillDataset(open: OpenVault, item: ItemSummary, form: ParsedForm<AutofillId>, inline: InlineRequest?, index: Int): Dataset? {
        val presentation = remoteViews(item.title, item.subtitle)
        val builder = Dataset.Builder(presentation)
        if (Build.VERSION.SDK_INT >= 30) {
            inline?.presentation(this, item.title, item.subtitle, index, null)?.let { builder.setInlinePresentation(it) }
        }
        var any = false
        form.username?.let { id ->
            val v = runCatching { open.vault.fieldValue(item.id, "UserName") }.getOrNull()
            if (v != null && v.isNotEmpty()) {
                builder.setValue(id, AutofillValue.forText(v.decodeToString()))
                v.fill(0)
                any = true
            }
        }
        form.password?.let { id ->
            val v = runCatching { open.vault.fieldValue(item.id, "Password") }.getOrNull()
            if (v != null && v.isNotEmpty()) {
                builder.setValue(id, AutofillValue.forText(v.decodeToString()))
                v.fill(0)
                any = true
            }
        }
        return if (any) builder.build() else null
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
    ): Dataset {
        val intent = AutofillSheetActivity.intent(this, target, form.username, form.password)
        val sender = PendingIntent.getActivity(
            this,
            REQUEST_CODE,
            intent,
            PendingIntent.FLAG_CANCEL_CURRENT or PendingIntent.FLAG_MUTABLE,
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
        // Saving new logins arrives with editing (M4).
        callback.onSuccess()
    }

    /** The keyboard's inline suggestion slots (Android 11+). */
    @RequiresApi(30)
    private class InlineRequest(request: FillRequest) {
        private val specs: List<InlinePresentationSpec> = request.inlineSuggestionsRequest?.inlinePresentationSpecs.orEmpty()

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
            val icon = Icon.createWithResource(service, R.drawable.ic_autofill_crest).apply { setTintBlendMode(BlendMode.DST) }
            val slice = InlineSuggestionUi.newContentBuilder(pending)
                .setTitle(title)
                .setSubtitle(subtitle)
                .setStartIcon(icon)
                .build()
                .slice
            return InlinePresentation(slice, spec, false)
        }
    }

    private companion object {
        const val REQUEST_CODE = 0x51
    }
}
