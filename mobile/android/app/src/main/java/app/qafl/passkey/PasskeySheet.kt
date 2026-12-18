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

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.selection.selectable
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
import androidx.compose.foundation.lazy.LazyListScope
import androidx.compose.foundation.lazy.items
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
import app.qafl.autofill.SheetUnlock
import app.qafl.ui.components.Crest
import app.qafl.ui.components.LetterTile
import app.qafl.ui.components.LtrText
import app.qafl.ui.components.QIcon
import app.qafl.ui.components.QaflButton
import app.qafl.ui.components.QaflIcons
import app.qafl.ui.screens.SheetHandle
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
                        val title = when (state.mode) {
                            PasskeyMode.Create -> stringResource(R.string.passkey_save_title, state.site)
                            PasskeyMode.Unlock -> stringResource(R.string.passkey_unlock_action)
                            PasskeyMode.Get -> stringResource(R.string.passkey_sign_in_title, state.site)
                        }
                        Text(title, style = t.sheetTitle, color = c.text, modifier = Modifier.semantics { heading() })
                        if (state.site.isNotEmpty()) {
                            Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(5.dp)) {
                                val app = state.appPackage
                                QIcon(if (app == null) QaflIcons.ShieldOk else QaflIcons.Info, if (app == null) c.accent else c.textSecondary, size = 14.dp)
                                LtrText(
                                    if (app == null) stringResource(R.string.passkey_website, state.site) else stringResource(R.string.passkey_app, app),
                                    t.caption,
                                    c.textSecondary,
                                )
                            }
                        }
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
                state.mode == PasskeyMode.Create -> createPart(state, onChoose, onSave)
                else -> item(key = "confirm") {
                    Text(stringResource(R.string.passkey_confirm_title), style = t.subtitle, color = c.textSecondary)
                }
            }
        }
    }
}

private fun LazyListScope.createPart(state: PasskeyUiState, onChoose: (String?) -> Unit, onSave: () -> Unit) {
    if (state.appPackage != null) {
        item(key = "app_note") {
            val c = Qafl.colors
            val t = Qafl.type
            Text(
                stringResource(R.string.passkey_app_note, state.site),
                style = t.bodySmall,
                color = c.textSecondary,
                modifier = Modifier.padding(start = 4.dp, end = 4.dp, bottom = 6.dp),
            )
        }
    }
    item(key = "account") {
        val c = Qafl.colors
        val t = Qafl.type
        Column(
            Modifier
                .fillMaxWidth()
                .padding(bottom = 6.dp)
                .clip(RoundedCornerShape(16.dp))
                .background(c.card)
                .border(1.dp, c.hairline, RoundedCornerShape(16.dp))
                .padding(horizontal = 14.dp, vertical = 10.dp),
        ) {
            Text(stringResource(R.string.passkey_account), style = t.label, color = c.textSecondary)
            LtrText(state.account.ifEmpty { "—" }, t.bodyStrong, c.text)
        }
    }
    item(key = "where") {
        val c = Qafl.colors
        val t = Qafl.type
        Text(
            stringResource(R.string.passkey_where),
            style = t.label,
            color = c.textSecondary,
            modifier = Modifier.padding(start = 4.dp, end = 4.dp, bottom = 6.dp),
        )
    }
    items(state.choices, key = { it.itemId ?: "new" }) { choice ->
        val c = Qafl.colors
        val t = Qafl.type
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
                Box(
                    Modifier.clip(RoundedCornerShape(12.dp)).background(c.tint).padding(10.dp),
                    contentAlignment = Alignment.Center,
                ) { QIcon(QaflIcons.Plus, c.tintText) }
            } else {
                LetterTile(choice.tileLetter, choice.tileHue)
            }
            Column(Modifier.weight(1f)) {
                Text(choice.title, style = t.bodyStrong, color = c.text, maxLines = 1, overflow = TextOverflow.Ellipsis)
                if (choice.subtitle.isNotEmpty()) {
                    Text(choice.subtitle, style = t.caption, color = c.textSecondary, maxLines = 1, overflow = TextOverflow.Ellipsis)
                }
            }
            if (selected) QIcon(QaflIcons.Check, c.accent)
        }
    }
    if (state.error != null) {
        item(key = "error") {
            Text(state.error, style = Qafl.type.caption, color = Qafl.colors.danger, modifier = Modifier.padding(top = 6.dp))
        }
    }
    item(key = "save") {
        Box(Modifier.fillMaxWidth().padding(top = 6.dp)) {
            QaflButton(
                stringResource(R.string.passkey_save),
                onSave,
                Modifier.fillMaxWidth(),
                icon = QaflIcons.Passkey,
                enabled = !state.working,
                loading = state.working,
            )
        }
    }
}
