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

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.lazy.LazyListScope
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.Immutable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.style.TextAlign
import app.qafl.R
import app.qafl.ui.components.ChoiceMark
import app.qafl.ui.components.QIcon
import app.qafl.ui.components.QaflIcons
import app.qafl.ui.components.SheetButtons
import app.qafl.ui.components.focusRing
import app.qafl.ui.components.groupedRow
import app.qafl.ui.components.selectableRow
import app.qafl.ui.screens.PromptOrigin
import app.qafl.ui.screens.PromptRow
import app.qafl.ui.screens.PromptSheet
import app.qafl.ui.screens.SheetUnlock
import app.qafl.ui.screens.isolated
import app.qafl.ui.screens.promptAccount
import app.qafl.ui.screens.promptStop
import app.qafl.ui.theme.Qafl

enum class PasskeyMode { Create, Get, Unlock }

/** A place to save a new passkey: an existing item for the site, or a new item (id null). */
@Immutable
data class PasskeyChoice(val itemId: String?, val title: String, val subtitle: String, val tileLetter: String, val tileHue: Int)

@Immutable
data class PasskeyUiState(
    val mode: PasskeyMode = PasskeyMode.Create,
    /** The relying party ("example.com"). */
    val site: String = "",
    /** Set for an app caller: its package name. */
    val appPackage: String? = null,
    val account: String = "",
    val locked: Boolean = true,
    val vaultName: String = "",
    val biometricReady: Boolean = false,
    val working: Boolean = false,
    val error: String? = null,
    val choices: List<PasskeyChoice> = emptyList(),
    val chosen: String? = null,
    /** A reason the request can't go ahead; only Close is offered. */
    val stop: String? = null,
)

/** The passkey sheet over the app or browser that asked (MOBILE.md §6.2's sheet, for passkeys). */
@Composable
fun PasskeySheet(
    state: PasskeyUiState,
    onDismiss: () -> Unit,
    onPassword: (ByteArray) -> Unit,
    onBiometric: () -> Unit,
    onChoose: (String?) -> Unit,
    onSave: () -> Unit,
) {
    val app = state.appPackage
    PromptSheet(
        title = when (state.mode) {
            PasskeyMode.Create -> stringResource(R.string.passkey_save_title, state.site)
            PasskeyMode.Unlock -> stringResource(R.string.passkey_unlock_action)
            PasskeyMode.Get -> stringResource(R.string.passkey_sign_in_title, state.site)
        },
        origin = when {
            state.site.isEmpty() -> null
            app == null -> PromptOrigin(stringResource(R.string.passkey_website, isolated(state.site)), sure = true)
            else -> PromptOrigin(stringResource(R.string.passkey_app, isolated(app)), sure = false)
        },
        locked = state.locked,
        working = state.working,
        refusal = state.error,
        onDismiss = onDismiss,
    ) {
        val stop = state.stop
        when {
            stop != null -> promptStop(stop, onDismiss)
            state.locked -> item(key = "locked") {
                SheetUnlock(state.vaultName, state.biometricReady, state.working, state.error, onPassword, onBiometric)
            }
            state.mode == PasskeyMode.Create -> createPart(state, onDismiss, onChoose, onSave)
            // Android's own fingerprint window stands over this.
            else -> item(key = "confirm") {
                val m = Qafl.metrics
                Column(
                    Modifier.fillMaxWidth().padding(vertical = m.space16),
                    horizontalAlignment = Alignment.CenterHorizontally,
                    verticalArrangement = Arrangement.spacedBy(m.space10),
                ) {
                    QIcon(QaflIcons.FingerprintSmall, Qafl.colors.tintText, size = m.space40)
                    Text(stringResource(R.string.passkey_confirm_title), style = Qafl.type.subtitle, color = Qafl.colors.textSecondary, textAlign = TextAlign.Center)
                }
            }
        }
    }
}

private fun LazyListScope.createPart(state: PasskeyUiState, onDismiss: () -> Unit, onChoose: (String?) -> Unit, onSave: () -> Unit) {
    if (state.appPackage != null) {
        item(key = "app_note") {
            Text(
                stringResource(R.string.passkey_app_note, state.site),
                style = Qafl.type.bodySmall,
                color = Qafl.colors.textSecondary,
                modifier = Modifier.padding(start = Qafl.metrics.space6, end = Qafl.metrics.space6, bottom = Qafl.metrics.space14),
            )
        }
    }
    promptAccount(R.string.passkey_account, state.account.ifEmpty { "—" })
    item(key = "where") {
        Text(
            stringResource(R.string.passkey_where),
            style = Qafl.type.caption,
            color = Qafl.colors.textSecondary,
            modifier = Modifier.padding(start = Qafl.metrics.space6, bottom = Qafl.metrics.space8),
        )
    }
    itemsIndexed(state.choices, key = { _, choice -> choice.itemId ?: "new" }) { i, choice ->
        val selected = choice.itemId == state.chosen
        PromptRow(
            choice.tileLetter,
            choice.tileHue,
            choice.title,
            choice.subtitle,
            Modifier
                .groupedRow(i == 0, i == state.choices.lastIndex, Qafl.colors.card)
                .focusRing(Qafl.metrics.radiusRow)
                .selectableRow(selected) { onChoose(choice.itemId) },
            fresh = choice.itemId == null,
            end = { ChoiceMark(selected) },
        )
    }
    if (state.error != null) {
        item(key = "error") {
            Text(state.error, style = Qafl.type.bodySmall, color = Qafl.colors.danger, modifier = Modifier.padding(start = Qafl.metrics.space6, top = Qafl.metrics.space10))
        }
    }
    item(key = "save") {
        SheetButtons(
            stringResource(R.string.passkey_save),
            onSave,
            other = stringResource(R.string.not_now),
            onOther = onDismiss,
            loading = state.working,
            icon = QaflIcons.Passkey,
        )
    }
}
