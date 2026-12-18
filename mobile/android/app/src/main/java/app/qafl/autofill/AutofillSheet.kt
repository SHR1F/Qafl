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
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.LiveRegionMode
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.liveRegion
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import app.qafl.R
import app.qafl.core.ItemSummary
import app.qafl.ui.components.Crest
import app.qafl.ui.components.LetterTile
import app.qafl.ui.components.LtrText
import app.qafl.ui.components.QIcon
import app.qafl.ui.components.QaflButton
import app.qafl.ui.components.QaflIcons
import app.qafl.ui.components.SearchField
import app.qafl.ui.screens.InputField
import app.qafl.ui.screens.SheetHandle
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

/** The sheet (MOBILE.md §6.2), drawn on the scrim of a translucent activity. */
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
                        Text(
                            stringResource(R.string.autofill_sign_in_to, state.title),
                            style = t.sheetTitle,
                            color = c.text,
                            modifier = Modifier.semantics { heading() },
                        )
                        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(5.dp)) {
                            val linked = state.matches.isNotEmpty()
                            QIcon(if (state.web || linked) QaflIcons.ShieldOk else QaflIcons.Info, if (state.web || linked) c.accent else c.textSecondary, size = 14.dp)
                            val line = when {
                                state.web -> stringResource(R.string.autofill_website, state.title)
                                linked -> stringResource(R.string.autofill_linked_app, state.packageName)
                                else -> stringResource(R.string.autofill_unlinked_app, state.packageName)
                            }
                            LtrText(line, t.caption, c.textSecondary)
                        }
                    }
                }
            }

            val confirm = state.confirmLink
            when {
                confirm != null -> item(key = "confirm") { LinkQuestion(state, confirm, onConfirmLink) }
                state.locked -> item(key = "locked") {
                    Column(Modifier.fillMaxWidth(), verticalArrangement = Arrangement.spacedBy(14.dp)) {
                        LockedPart(state, onPassword, onBiometric)
                    }
                }
                state.searching -> {
                    item(key = "search_field") {
                        Box(Modifier.fillMaxWidth().padding(bottom = 6.dp)) {
                            SearchField(state.query, onQuery, stringResource(R.string.autofill_search_all), height = 48.dp)
                        }
                    }
                    items(state.results, key = { it.id }) { item ->
                        OptionRow(item, best = false, onFill = onFill)
                    }
                }
                else -> {
                    itemsIndexed(state.matches, key = { _, item -> item.id }) { i, item ->
                        OptionRow(item, best = i == 0, onFill = onFill)
                    }
                }
            }

            if (state.message != null) {
                item(key = "message") {
                    Text(state.message, style = t.caption, color = c.danger, modifier = Modifier.padding(top = 6.dp))
                }
            }

            if (!state.locked && !state.searching && confirm == null) {
                item(key = "footer") {
                    Row(
                        Modifier.fillMaxWidth().padding(start = 4.dp, end = 4.dp, top = 6.dp),
                        verticalAlignment = Alignment.CenterVertically,
                    ) {
                        Row(
                            Modifier
                                .clip(RoundedCornerShape(12.dp))
                                .clickable(role = Role.Button, onClick = onSearchMode)
                                .heightIn(min = 48.dp)
                                .padding(horizontal = 4.dp),
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.spacedBy(6.dp),
                        ) {
                            QIcon(QaflIcons.Search, c.tintText, size = 18.dp)
                            Text(stringResource(R.string.autofill_search_all), style = t.bodyStrong, color = c.tintText)
                        }
                        Spacer(Modifier.weight(1f))
                        if (state.biometricReady) {
                            QIcon(QaflIcons.FingerprintSmall, c.textSecondary, size = 16.dp)
                            Text(stringResource(R.string.autofill_fingerprint_confirms), style = t.caption, color = c.textSecondary, modifier = Modifier.padding(start = 6.dp))
                        }
                    }
                }
            }
        }
    }
}

@Composable
private fun OptionRow(item: ItemSummary, best: Boolean, onFill: (ItemSummary) -> Unit) {
    val c = Qafl.colors
    val t = Qafl.type
    Row(
        Modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(18.dp))
            .background(if (best) c.tint else c.sheet)
            .border(if (best) 2.dp else 1.dp, if (best) c.accent else c.hairline, RoundedCornerShape(18.dp))
            .clickable(role = Role.Button) { onFill(item) }
            .heightIn(min = 70.dp)
            .padding(horizontal = 14.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        LetterTile(item.tileLetter, item.tileHue.toInt())
        Column(Modifier.weight(1f)) {
            val name = item.subtitle.ifEmpty { item.title }
            if (item.subtitleIsLtr) {
                LtrText(name, t.bodyStrong.copy(fontWeight = if (best) FontWeight.SemiBold else FontWeight.Medium), c.text)
            } else {
                Text(name, style = t.bodyStrong, color = c.text, maxLines = 1, overflow = TextOverflow.Ellipsis)
            }
            Text(
                item.title + if (item.folder.isNotEmpty()) " · " + item.folder else "",
                style = t.caption,
                color = c.textSecondary,
                maxLines = 1,
                overflow = TextOverflow.Ellipsis,
            )
        }
        if (best) {
            Box(
                Modifier
                    .clip(RoundedCornerShape(17.dp))
                    .background(c.accent)
                    .heightIn(min = 34.dp)
                    .padding(horizontal = 14.dp, vertical = 7.dp),
                contentAlignment = Alignment.Center,
            ) {
                Text(stringResource(R.string.autofill_fill), style = t.actionStrong, color = c.onAccent)
            }
        }
    }
}

@Composable
private fun LockedPart(state: SheetUiState, onPassword: (ByteArray) -> Unit, onBiometric: () -> Unit) {
    SheetUnlock(state.vaultName, state.biometricReady, state.working, state.error, onPassword, onBiometric)
}

/** Unlock inside a sheet: the fingerprint when it is set up, and the master password. */
@Composable
fun SheetUnlock(
    vaultName: String,
    biometricReady: Boolean,
    working: Boolean,
    error: String?,
    onPassword: (ByteArray) -> Unit,
    onBiometric: () -> Unit,
) {
    val c = Qafl.colors
    var password by remember { mutableStateOf("") }
    fun submit() {
        if (password.isNotEmpty() && !working) {
            onPassword(password.encodeToByteArray())
        }
    }
    Text(stringResource(R.string.autofill_locked, vaultName), style = Qafl.type.subtitle, color = c.textSecondary)
    if (biometricReady) {
        QaflButton(stringResource(R.string.unlock_touch), onBiometric, Modifier.fillMaxWidth(), icon = QaflIcons.FingerprintSmall, enabled = !working)
    }
    InputField(
        stringResource(R.string.unlock_master_password),
        password,
        { password = it },
        QaflIcons.Lock,
        secret = true,
        error = error != null,
        imeAction = ImeAction.Go,
        onSubmit = ::submit,
    )
    if (error != null) {
        Text(
            error,
            style = Qafl.type.caption,
            color = c.danger,
            modifier = Modifier.semantics { liveRegion = LiveRegionMode.Assertive },
        )
    }
    QaflButton(
        stringResource(R.string.unlock_go),
        ::submit,
        Modifier.fillMaxWidth(),
        primary = !biometricReady,
        enabled = !working && password.isNotEmpty(),
        loading = working,
    )
}

@Composable
private fun LinkQuestion(state: SheetUiState, item: ItemSummary, onConfirm: (ItemSummary, Boolean) -> Unit) {
    val c = Qafl.colors
    Column(
        Modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(18.dp))
            .background(c.tint)
            .padding(16.dp),
        verticalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(12.dp)) {
            LetterTile(item.tileLetter, item.tileHue.toInt())
            val question = if (state.web) {
                stringResource(R.string.autofill_fill_unmatched, item.title.ifBlank { stringResource(R.string.untitled) }, state.title)
            } else {
                stringResource(R.string.autofill_link_question, item.title, state.title)
            }
            Text(question, style = Qafl.type.bodyStrong, color = c.text, modifier = Modifier.weight(1f))
        }
        Text(
            stringResource(if (state.web) R.string.autofill_link_explain_web else R.string.autofill_link_explain),
            style = Qafl.type.caption,
            color = c.textSecondary,
        )
        Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
            QaflButton(stringResource(R.string.autofill_link_once), { onConfirm(item, false) }, Modifier.weight(1f), primary = false)
            QaflButton(stringResource(R.string.autofill_link_yes), { onConfirm(item, true) }, Modifier.weight(1f))
        }
    }
}
