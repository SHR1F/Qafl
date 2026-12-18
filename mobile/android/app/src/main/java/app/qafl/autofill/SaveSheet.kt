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
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.selection.selectable
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.Immutable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import app.qafl.R
import app.qafl.ui.components.Crest
import app.qafl.ui.components.LetterTile
import app.qafl.ui.components.LtrText
import app.qafl.ui.components.QIcon
import app.qafl.ui.components.QaflButton
import app.qafl.ui.components.QaflIcons
import app.qafl.ui.screens.InputField
import app.qafl.ui.screens.SheetHandle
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
) {
    val c = Qafl.colors
    val t = Qafl.type
    Box(
        Modifier
            .fillMaxSize()
            .background(c.scrim)
            .clickable(onClick = onDismiss, indication = null, interactionSource = null),
        contentAlignment = Alignment.BottomCenter,
    ) {
        LazyColumn(
            Modifier
                .fillMaxWidth()
                .clip(RoundedCornerShape(topStart = 30.dp, topEnd = 30.dp))
                .background(c.sheet)
                .clickable(enabled = false) {}
                .navigationBarsPadding()
                .imePadding()
                .heightIn(max = 640.dp),
            contentPadding = PaddingValues(start = 16.dp, end = 16.dp, bottom = 20.dp),
            verticalArrangement = Arrangement.spacedBy(8.dp),
        ) {
            item(key = "handle") {
                Box(Modifier.fillMaxWidth().padding(bottom = 6.dp), contentAlignment = Alignment.Center) { SheetHandle() }
            }
            item(key = "header") {
                Row(
                    Modifier.padding(start = 4.dp, end = 4.dp, bottom = 6.dp),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(12.dp),
                ) {
                    Crest(42.dp)
                    Column(Modifier.weight(1f)) {
                        Text(stringResource(if (state.updating) R.string.save_title_update else R.string.save_title), style = t.sheetTitle, color = c.text, modifier = Modifier.semantics { heading() })
                        Text(stringResource(R.string.save_for, state.title), style = t.caption, color = c.textSecondary, maxLines = 1, overflow = TextOverflow.Ellipsis)
                    }
                }
            }
            val stop = state.stop
            when {
                stop != null -> item(key = "stop") {
                    Column(Modifier.fillMaxWidth(), verticalArrangement = Arrangement.spacedBy(14.dp)) {
                        Text(stop, style = t.body, color = c.text, modifier = Modifier.padding(horizontal = 4.dp))
                        QaflButton(stringResource(R.string.close), onDismiss, Modifier.fillMaxWidth(), primary = false)
                    }
                }
                state.locked -> item(key = "locked") {
                    Column(Modifier.fillMaxWidth(), verticalArrangement = Arrangement.spacedBy(14.dp)) {
                        SheetUnlock(state.vaultName, state.biometricReady, state.working, state.error, onPassword, onBiometric)
                    }
                }
                else -> {
                    if (state.username.isNotEmpty()) {
                        item(key = "username") {
                            Column(
                                Modifier
                                    .fillMaxWidth()
                                    .padding(bottom = 6.dp)
                                    .clip(RoundedCornerShape(16.dp))
                                    .background(c.card)
                                    .border(1.dp, c.hairline, RoundedCornerShape(16.dp))
                                    .padding(horizontal = 14.dp, vertical = 10.dp),
                            ) {
                                Text(stringResource(R.string.field_username), style = t.label, color = c.textSecondary)
                                LtrText(state.username, t.bodyStrong, c.text)
                            }
                        }
                    }
                    items(state.choices, key = { it.itemId ?: "new" }) { choice ->
                        val selected = choice.itemId == state.chosen
                        Row(
                            Modifier
                                .fillMaxWidth()
                                .clip(RoundedCornerShape(18.dp))
                                .background(if (selected) c.tint else c.sheet)
                                .border(if (selected) 2.dp else 1.dp, if (selected) c.accent else c.hairline, RoundedCornerShape(18.dp))
                                .selectable(selected = selected, role = Role.RadioButton) { onChoose(choice.itemId) }
                                .heightIn(min = 64.dp)
                                .padding(horizontal = 14.dp),
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.spacedBy(12.dp),
                        ) {
                            if (choice.itemId == null) {
                                Box(Modifier.clip(RoundedCornerShape(12.dp)).background(c.tint).padding(10.dp)) {
                                    QIcon(QaflIcons.Plus, c.tintText)
                                }
                            } else {
                                LetterTile(choice.tileLetter, choice.tileHue)
                            }
                            Column(Modifier.weight(1f)) {
                                val label = if (choice.itemId == null) {
                                    stringResource(R.string.save_new)
                                } else {
                                    stringResource(R.string.save_update, choice.title)
                                }
                                Text(label, style = t.bodyStrong, color = c.text, maxLines = 1, overflow = TextOverflow.Ellipsis)
                                if (choice.subtitle.isNotEmpty()) {
                                    Text(choice.subtitle, style = t.caption, color = c.textSecondary, maxLines = 1, overflow = TextOverflow.Ellipsis)
                                }
                            }
                            if (selected) QIcon(QaflIcons.Check, c.accent)
                        }
                    }
                    if (state.chosen == null) {
                        item(key = "item_title") {
                            Box(Modifier.fillMaxWidth().padding(top = 6.dp)) {
                                InputField(stringResource(R.string.save_item_title), state.itemTitle, onItemTitle, QaflIcons.Login)
                            }
                        }
                    }
                    if (state.error != null) {
                        item(key = "error") {
                            Text(state.error, style = t.caption, color = c.danger, modifier = Modifier.padding(top = 6.dp))
                        }
                    }
                    item(key = "save") {
                        Box(Modifier.fillMaxWidth().padding(top = 6.dp)) {
                            QaflButton(
                                stringResource(if (state.updating) R.string.save_button_update else R.string.save_button),
                                onSave,
                                Modifier.fillMaxWidth(),
                                enabled = !state.working,
                                loading = state.working,
                            )
                        }
                    }
                }
            }
        }
    }
}
