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

import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import app.qafl.R
import app.qafl.core.ItemSummary
import app.qafl.ui.components.LineRow
import app.qafl.ui.components.NoteTone
import app.qafl.ui.components.QaflIcons
import app.qafl.ui.components.QaflNote
import app.qafl.ui.components.SearchField
import app.qafl.ui.components.SheetButtons
import app.qafl.ui.components.boltShape
import app.qafl.ui.components.focusRing
import app.qafl.ui.components.groupedRow
import app.qafl.ui.screens.PromptOrigin
import app.qafl.ui.screens.PromptRow
import app.qafl.ui.screens.PromptSheet
import app.qafl.ui.screens.SheetUnlock
import app.qafl.ui.screens.isolated
import app.qafl.ui.screens.rowKeys
import app.qafl.ui.theme.Qafl

data class SheetUiState(
    /** The site's host, or the app's name. */
    val title: String = "",
    val packageName: String = "",
    val web: Boolean = false,
    val locked: Boolean = true,
    val vaultName: String = "",
    val biometricReady: Boolean = false,
    val working: Boolean = false,
    val error: String? = null,
    val errorCount: Int = 0,
    val matches: List<ItemSummary> = emptyList(),
    val searching: Boolean = false,
    val query: String = "",
    val results: List<ItemSummary> = emptyList(),
    val confirmLink: ItemSummary? = null,
    val message: String? = null,
)

/** Filling in another app or a website (MOBILE.md §6.2): the accounts that belong there, or a search. */
@Composable
fun AutofillSheet(
    state: SheetUiState,
    onDismiss: () -> Unit,
    onFill: (ItemSummary) -> Unit,
    onQuery: (String) -> Unit,
    onSearchMode: () -> Unit,
    onPassword: (ByteArray) -> Unit,
    onBiometric: () -> Unit,
    onConfirmLink: (ItemSummary, Boolean) -> Unit,
) {
    val linked = state.matches.isNotEmpty()
    val asks = when {
        state.web -> stringResource(R.string.autofill_website, isolated(state.title))
        // Whether the app is linked to an item is only known inside the vault.
        state.locked -> stringResource(R.string.passkey_app, isolated(state.packageName))
        linked -> stringResource(R.string.autofill_linked_app, isolated(state.packageName))
        else -> stringResource(R.string.autofill_unlinked_app, isolated(state.packageName))
    }
    PromptSheet(
        title = stringResource(R.string.autofill_sign_in_to, state.title),
        origin = PromptOrigin(asks, sure = state.web || linked),
        locked = state.locked,
        working = state.working,
        refusal = state.errorCount.takeIf { state.error != null },
        onDismiss = onDismiss,
    ) {
        val confirm = state.confirmLink
        when {
            confirm != null -> item(key = "confirm") { LinkQuestion(state, confirm, onConfirmLink) }
            state.locked -> item(key = "locked") {
                SheetUnlock(state.vaultName, state.biometricReady, state.working, state.error, onPassword, onBiometric)
            }
            state.searching -> {
                item(key = "search_field") {
                    val m = Qafl.metrics
                    Column(Modifier.fillMaxWidth().padding(bottom = m.space12)) {
                        if (!linked) Said(stringResource(R.string.autofill_no_saved, state.title), Modifier.padding(bottom = m.space12))
                        SearchField(state.query, onQuery, stringResource(R.string.autofill_search_all), height = m.minTouchTarget)
                    }
                }
                val keys = rowKeys(state.results.map { it.id })
                itemsIndexed(state.results, key = { i, _ -> keys[i] }) { i, item ->
                    OptionRow(item, Modifier.groupedRow(i == 0, i == state.results.lastIndex, Qafl.colors.card), best = false, onFill = onFill)
                }
                if (state.results.isEmpty() && state.query.isNotBlank()) {
                    item(key = "none") { Said(stringResource(R.string.search_no_results, state.query)) }
                }
            }
            else -> {
                val keys = rowKeys(state.matches.map { it.id })
                itemsIndexed(state.matches, key = { i, _ -> keys[i] }) { i, item ->
                    OptionRow(item, Modifier.groupedRow(i == 0, false, Qafl.colors.card), best = i == 0, onFill = onFill)
                }
                item(key = "footer") {
                    LineRow(
                        stringResource(R.string.autofill_search_all),
                        Modifier.groupedRow(!linked, true, Qafl.colors.card),
                        icon = QaflIcons.Search,
                        onClick = onSearchMode,
                    )
                }
            }
        }
        if (state.message != null) {
            item(key = "message") {
                Text(state.message, style = Qafl.type.bodySmall, color = Qafl.colors.danger, modifier = Modifier.padding(horizontal = Qafl.metrics.space6, vertical = Qafl.metrics.space8))
            }
        }
    }
}

/** A plain sentence between the parts of the sheet. */
@Composable
private fun Said(text: String, modifier: Modifier = Modifier) =
    Text(text, style = Qafl.type.subtitle, color = Qafl.colors.textSecondary, modifier = modifier.padding(horizontal = Qafl.metrics.space6))

/** An account. The whole row fills; the first one says so. */
@Composable
private fun OptionRow(item: ItemSummary, modifier: Modifier, best: Boolean, onFill: (ItemSummary) -> Unit) {
    val name = item.subtitle.ifEmpty { item.title }
    PromptRow(
        item.tileLetter,
        item.tileHue.toInt(),
        name.ifBlank { stringResource(R.string.untitled) },
        item.title + if (item.folder.isNotEmpty()) " · " + item.folder else "",
        modifier.focusRing(Qafl.metrics.radiusRow).clickable(role = Role.Button) { onFill(item) },
        titleLtr = item.subtitleIsLtr && name.isNotBlank(),
        end = if (best) ({ FillMark() }) else null,
    )
}

/** The bolt that says what a tap does. Only the drawing: the row is the button. */
@Composable
private fun FillMark() {
    val c = Qafl.colors
    val m = Qafl.metrics
    Box(Modifier.clip(boltShape()).background(c.accent).padding(horizontal = m.space18, vertical = m.space10)) {
        Text(stringResource(R.string.autofill_fill), style = Qafl.type.bodySmallStrong, color = c.onAccent)
    }
}

/** An account found by search that belongs to another place: once, or from now on. */
@Composable
private fun LinkQuestion(state: SheetUiState, item: ItemSummary, onConfirm: (ItemSummary, Boolean) -> Unit) {
    val m = Qafl.metrics
    val title = item.title.ifBlank { stringResource(R.string.untitled) }
    Column(Modifier.fillMaxWidth()) {
        PromptRow(item.tileLetter, item.tileHue.toInt(), title, item.subtitle, Modifier.groupedRow(true, true, Qafl.colors.card))
        QaflNote(
            if (state.web) QaflIcons.ShieldWarn else QaflIcons.Info,
            if (state.web) stringResource(R.string.autofill_fill_unmatched, title, state.title) else stringResource(R.string.autofill_link_question, state.title),
            stringResource(if (state.web) R.string.autofill_link_explain_web else R.string.autofill_link_explain),
            Modifier.padding(top = m.space10),
            // A site the item was not saved for may only look like the right one.
            tone = if (state.web) NoteTone.Attention else NoteTone.Plain,
        )
        SheetButtons(
            stringResource(R.string.autofill_link_yes),
            { onConfirm(item, true) },
            other = stringResource(R.string.autofill_link_once),
            onOther = { onConfirm(item, false) },
        )
    }
}
