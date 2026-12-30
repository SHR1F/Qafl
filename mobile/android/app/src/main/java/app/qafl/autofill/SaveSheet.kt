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

import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.Immutable
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import app.qafl.R
import app.qafl.ui.components.ChoiceMark
import app.qafl.ui.components.QaflIcons
import app.qafl.ui.components.SheetButtons
import app.qafl.ui.components.focusRing
import app.qafl.ui.components.groupedRow
import app.qafl.ui.components.selectableRow
import app.qafl.ui.screens.InputField
import app.qafl.ui.screens.PromptOrigin
import app.qafl.ui.screens.PromptRow
import app.qafl.ui.screens.PromptSheet
import app.qafl.ui.screens.SheetUnlock
import app.qafl.ui.screens.promptAccount
import app.qafl.ui.screens.promptStop
import app.qafl.ui.theme.Qafl

/** An item the saved password can update (id null: a new item). */
@Immutable
data class SaveChoice(val itemId: String?, val title: String, val subtitle: String, val tileLetter: String, val tileHue: Int)

@Immutable
data class SaveUiState(
    /** The site's host or the app's name. */
    val title: String = "",
    val username: String = "",
    val itemTitle: String = "",
    val locked: Boolean = true,
    val vaultName: String = "",
    val biometricReady: Boolean = false,
    val working: Boolean = false,
    val error: String? = null,
    val choices: List<SaveChoice> = emptyList(),
    val chosen: String? = null,
    /** An existing item will get the new password ("Update password"), not a new item. */
    val updating: Boolean = false,
    val stop: String? = null,
)

/** "Save to Qafl" after a sign-in (MOBILE.md §6.2): update the matching item or make a new one. */
@Composable
fun SaveSheet(
    state: SaveUiState,
    onDismiss: () -> Unit,
    onPassword: (ByteArray) -> Unit,
    onBiometric: () -> Unit,
    onChoose: (String?) -> Unit,
    onItemTitle: (String) -> Unit,
    onSave: () -> Unit,
) = PromptSheet(
    title = stringResource(if (state.updating) R.string.save_title_update else R.string.save_title),
    origin = PromptOrigin(stringResource(R.string.save_for, state.title), sure = false),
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
        else -> {
            if (state.username.isNotEmpty()) promptAccount(R.string.field_username, state.username)
            itemsIndexed(state.choices, key = { _, choice -> choice.itemId ?: "new" }) { i, choice ->
                val selected = choice.itemId == state.chosen
                PromptRow(
                    choice.tileLetter,
                    choice.tileHue,
                    if (choice.itemId == null) stringResource(R.string.save_new) else stringResource(R.string.save_update, choice.title),
                    choice.subtitle,
                    Modifier
                        .groupedRow(i == 0, i == state.choices.lastIndex, Qafl.colors.card)
                        .focusRing(Qafl.metrics.radiusRow)
                        .selectableRow(selected) { onChoose(choice.itemId) },
                    fresh = choice.itemId == null,
                    end = { ChoiceMark(selected) },
                )
            }
            if (state.chosen == null) {
                item(key = "item_title") {
                    Box(Modifier.fillMaxWidth().padding(top = Qafl.metrics.space12)) {
                        InputField(stringResource(R.string.save_item_title), state.itemTitle, onItemTitle, QaflIcons.Login)
                    }
                }
            }
            if (state.error != null) {
                item(key = "error") {
                    Text(state.error, style = Qafl.type.bodySmall, color = Qafl.colors.danger, modifier = Modifier.padding(start = Qafl.metrics.space6, top = Qafl.metrics.space10))
                }
            }
            item(key = "save") {
                SheetButtons(
                    stringResource(if (state.updating) R.string.save_button_update else R.string.save_button),
                    onSave,
                    other = stringResource(R.string.not_now),
                    onOther = onDismiss,
                    loading = state.working,
                )
            }
        }
    }
}
