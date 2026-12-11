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

package app.qafl.ui.screens

import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import app.qafl.R
import app.qafl.core.FieldKind
import app.qafl.core.FieldView
import app.qafl.core.ItemDetail
import app.qafl.core.PasswordQuality
import app.qafl.ui.components.BarRow
import app.qafl.ui.components.CalmNote
import app.qafl.ui.components.CountdownRing
import app.qafl.ui.components.GhostIconButton
import app.qafl.ui.components.GroupCard
import app.qafl.ui.components.LetterTile
import app.qafl.ui.components.LtrText
import app.qafl.ui.components.QIcon
import app.qafl.ui.components.QaflButton
import app.qafl.ui.components.QaflIcons
import app.qafl.ui.components.RowDivider
import app.qafl.ui.components.SectionLabel
import app.qafl.ui.components.fieldLabel
import app.qafl.ui.components.tapRow
import app.qafl.ui.components.DirectionalIcon
import app.qafl.ui.theme.Qafl

/** A one-time code as shown (the bytes from Rust become text only while on screen). */
data class CodeUi(val code: String, val next: String, val remaining: Int, val period: Int, val steam: Boolean)

/** Health shown under the fields (MOBILE.md §5.3, the reassurance note). */
data class HealthUi(val quality: PasswordQuality?, val reusedWith: Int, val expired: Boolean = false)

data class ItemScreenState(
    val detail: ItemDetail,
    /** "Last used today", already translated. */
    val lastUsed: String,
    /** "Created 3 Jan 2026 · Changed 2 days ago", already translated. */
    val dates: String,
    val code: CodeUi? = null,
    val health: HealthUi? = null,
    /** Protected values the user revealed, by field key. Cleared when the screen closes. */
    val revealed: Map<String, String> = emptyMap(),
    val canEdit: Boolean = false,
)

class ItemActions(
    val onBack: () -> Unit,
    val onCopy: (key: String) -> Unit,
    val onCopyCode: () -> Unit,
    val onToggleReveal: (key: String) -> Unit,
    val onLargeType: (key: String) -> Unit,
    val onOpenSite: () -> Unit,
    val onShowWifiQr: () -> Unit,
    val onEdit: () -> Unit,
    val onFix: () -> Unit,
    val onMore: (() -> Unit)? = null,
    val onFavorite: (() -> Unit)? = null,
)

@OptIn(ExperimentalLayoutApi::class)
@Composable
fun ItemScreen(state: ItemScreenState, actions: ItemActions) {
    val c = Qafl.colors
    val t = Qafl.type
    val d = state.detail
    val s = d.summary
    Column(
        Modifier
            .fillMaxSize()
            .background(c.screen)
            .statusBarsPadding()
            .verticalScroll(rememberScrollState())
            .navigationBarsPadding()
            .padding(start = 20.dp, end = 20.dp, top = 12.dp, bottom = 32.dp),
        verticalArrangement = Arrangement.spacedBy(14.dp),
    ) {
        BarRow {
            GhostIconButton(QaflIcons.Back, stringResource(R.string.back), c.text, actions.onBack, size = 24.dp, directional = true)
            Spacer(Modifier.weight(1f))
            val onFavorite = actions.onFavorite
            if (onFavorite != null) {
                GhostIconButton(
                    if (s.favorite) QaflIcons.StarFilled else QaflIcons.Star,
                    stringResource(if (s.favorite) R.string.unfavorite else R.string.favorite),
                    c.brass,
                    onFavorite,
                    size = 22.dp,
                )
            } else if (s.favorite) {
                Box(Modifier.size(48.dp), contentAlignment = Alignment.Center) {
                    QIcon(QaflIcons.StarFilled, c.brass, size = 22.dp, description = stringResource(R.string.favorite))
                }
            }
            if (state.canEdit) {
                Text(
                    stringResource(R.string.edit),
                    style = t.bodyStrong.copy(fontWeight = FontWeight.SemiBold),
                    color = c.tintText,
                    modifier = Modifier
                        .clip(RoundedCornerShape(12.dp))
                        .clickable(role = Role.Button, onClick = actions.onEdit)
                        .heightIn(min = 48.dp)
                        .padding(horizontal = 12.dp, vertical = 12.dp),
                )
            }
            val onMore = actions.onMore
            if (onMore != null) GhostIconButton(QaflIcons.More, stringResource(R.string.more_actions), c.text, onMore)
        }
        // Hero.
        Column(Modifier.fillMaxWidth().padding(top = 6.dp, bottom = 4.dp), horizontalAlignment = Alignment.CenterHorizontally) {
            LetterTile(s.tileLetter, s.tileHue.toInt(), size = 76.dp)
            Text(
                s.title.ifBlank { stringResource(R.string.untitled) },
                style = t.hero,
                color = c.text,
                textAlign = TextAlign.Center,
                modifier = Modifier.padding(top = 14.dp),
            )
            FlowRow(
                Modifier.padding(top = 3.dp),
                horizontalArrangement = Arrangement.spacedBy(8.dp, Alignment.CenterHorizontally),
                verticalArrangement = Arrangement.Center,
            ) {
                Text(state.lastUsed, style = t.subtitle, color = c.textSecondary, modifier = Modifier.align(Alignment.CenterVertically))
                if (s.folder.isNotEmpty()) {
                    Row(
                        Modifier
                            .align(Alignment.CenterVertically)
                            .clip(RoundedCornerShape(13.dp))
                            .background(c.card)
                            .border(1.dp, c.hairline, RoundedCornerShape(13.dp))
                            .heightIn(min = 26.dp)
                            .padding(horizontal = 10.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(5.dp),
                    ) {
                        QIcon(QaflIcons.Folder, c.textSecondary, size = 13.dp)
                        Text(s.folder, style = t.caption, color = c.text)
                    }
                }
            }
        }
        PrimaryPair(state, actions)
        FieldsCard(state, actions)
        HealthNote(state, actions)
        val notes = d.notes
        if (notes != null || d.notesProtected) {
            SectionLabel(fieldLabel("Notes"))
            GroupCard {
                val revealed = state.revealed["Notes"]
                val shown = notes ?: revealed
                Row(
                    Modifier
                        .fillMaxWidth()
                        .tapRow(onClick = { actions.onCopy("Notes") }, label = stringResource(R.string.copy_note))
                        .padding(start = 16.dp, end = 6.dp, top = 12.dp, bottom = 12.dp),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    Text(
                        shown ?: "••••••••",
                        style = if (shown != null) t.body else t.secretDots,
                        color = c.text,
                        modifier = Modifier.weight(1f),
                    )
                    if (d.notesProtected) {
                        GhostIconButton(
                            if (revealed != null) QaflIcons.EyeOff else QaflIcons.Eye,
                            stringResource(if (revealed != null) R.string.hide else R.string.show),
                            c.textSecondary,
                            { actions.onToggleReveal("Notes") },
                        )
                    }
                }
            }
        }
        if (d.attachments.isNotEmpty()) {
            SectionLabel(stringResource(R.string.attachments))
            GroupCard {
                d.attachments.forEachIndexed { i, name ->
                    if (i > 0) RowDivider(16.dp)
                    Row(
                        Modifier.fillMaxWidth().heightIn(min = 52.dp).padding(horizontal = 16.dp),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(10.dp),
                    ) {
                        QIcon(QaflIcons.Attachment, c.textSecondary)
                        LtrText(name, t.body, c.text)
                    }
                }
            }
        }
        Text(state.dates, style = t.caption, color = c.textSecondary, modifier = Modifier.padding(horizontal = 4.dp))
    }
}

/** The two buttons; the pair depends on the type (MOBILE.md §5.3). No type offers Share. */
@Composable
private fun PrimaryPair(state: ItemScreenState, actions: ItemActions) {
    val d = state.detail
    val has = { key: String -> d.fields.any { it.key == key } }
    val pair: Pair<Triple<String, ImageVector, () -> Unit>?, Triple<String, ImageVector, () -> Unit>?> = when (d.summary.typeId) {
        "card" -> Pair(
            if (has("Card number")) Triple(stringResource(R.string.copy_number), QaflIcons.Copy, { actions.onCopy("Card number") }) else null,
            if (has("Security code")) Triple(stringResource(R.string.copy_code), QaflIcons.Copy, { actions.onCopy("Security code") }) else null,
        )
        "wifi" -> Pair(
            if (has("Password")) Triple(stringResource(R.string.copy_password), QaflIcons.Copy, { actions.onCopy("Password") }) else null,
            Triple(stringResource(R.string.show_qr), QaflIcons.Qr, actions.onShowWifiQr),
        )
        "secure-note" -> Pair(
            if (d.notes != null || d.notesProtected) Triple(stringResource(R.string.copy_note), QaflIcons.Copy, { actions.onCopy("Notes") }) else null,
            if (state.canEdit) Triple(stringResource(R.string.edit), QaflIcons.Note, actions.onEdit) else null,
        )
        else -> Pair(
            if (has("Password")) Triple(stringResource(R.string.copy_password), QaflIcons.Copy, { actions.onCopy("Password") }) else null,
            if (d.url != null) Triple(stringResource(R.string.open_site), QaflIcons.Open, actions.onOpenSite) else null,
        )
    }
    val (first, second) = pair
    if (first == null && second == null) return
    Row(horizontalArrangement = Arrangement.spacedBy(10.dp)) {
        if (first != null) QaflButton(first.first, first.third, Modifier.weight(1f), icon = first.second, primary = true)
        if (second != null) QaflButton(second.first, second.third, Modifier.weight(1f), icon = second.second, primary = first == null)
    }
}

@Composable
private fun FieldsCard(state: ItemScreenState, actions: ItemActions) {
    val c = Qafl.colors
    val t = Qafl.type
    val d = state.detail
    val rows = mutableListOf<@Composable () -> Unit>()
    for (field in d.fields) {
        rows += { FieldRow(field, state, actions) }
        if (field.key == "Password" && state.code != null) rows += { CodeRow(state.code, actions) }
    }
    if (state.code != null && d.fields.none { it.key == "Password" }) rows.add(0) { CodeRow(state.code, actions) }
    val passkey = d.passkey
    if (passkey != null) {
        rows += {
            FieldShell(
                label = stringResource(R.string.passkey),
                onClick = {},
                trailing = { Box(Modifier.size(48.dp), contentAlignment = Alignment.Center) { QIcon(QaflIcons.Passkey, c.textSecondary) } },
            ) {
                Text(stringResource(R.string.passkey_saved_for, passkey.relyingParty), style = t.body, color = c.text)
            }
        }
    }
    val url = d.url
    if (url != null && d.summary.typeId != "wifi") {
        rows += {
            FieldShell(
                label = fieldLabel("URL"),
                onClick = actions.onOpenSite,
                clickLabel = stringResource(R.string.open_site),
                trailing = { Box(Modifier.size(48.dp), contentAlignment = Alignment.Center) { DirectionalIcon(QaflIcons.Chevron, c.textSecondary, size = 18.dp) } },
            ) {
                LtrText(d.summary.host ?: url, t.body, c.tintText)
            }
        }
    }
    if (rows.isEmpty()) return
    GroupCard {
        rows.forEachIndexed { i, row ->
            if (i > 0) RowDivider(16.dp)
            row()
        }
    }
}

@Composable
private fun FieldShell(
    label: String,
    onClick: () -> Unit,
    clickLabel: String? = null,
    onLongClick: (() -> Unit)? = null,
    labelExtra: (@Composable () -> Unit)? = null,
    trailing: @Composable () -> Unit,
    value: @Composable () -> Unit,
) {
    val c = Qafl.colors
    Row(
        Modifier
            .fillMaxWidth()
            .tapRow(onClick = onClick, onLongClick = onLongClick, label = clickLabel)
            .heightIn(min = 64.dp)
            .padding(start = 16.dp, end = 6.dp, top = 11.dp, bottom = 11.dp),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Column(Modifier.weight(1f)) {
            Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                Text(label, style = Qafl.type.caption, color = c.textSecondary)
                labelExtra?.invoke()
            }
            Spacer(Modifier.height(2.dp))
            value()
        }
        trailing()
    }
}

@Composable
private fun FieldRow(field: FieldView, state: ItemScreenState, actions: ItemActions) {
    val c = Qafl.colors
    val t = Qafl.type
    val label = fieldLabel(field.key)
    val copy = stringResource(R.string.copy_field, label)
    if (field.protected) {
        val revealed = state.revealed[field.key]
        val hiddenDescription = stringResource(R.string.hidden_field_description, label)
        FieldShell(
            label = label,
            onClick = { actions.onCopy(field.key) },
            clickLabel = copy,
            onLongClick = { actions.onLargeType(field.key) },
            labelExtra = if (field.key == "Password") ({ StrengthWord(state.health?.quality) }) else null,
            trailing = {
                GhostIconButton(
                    if (revealed != null) QaflIcons.EyeOff else QaflIcons.Eye,
                    stringResource(if (revealed != null) R.string.hide else R.string.show),
                    c.textSecondary,
                    { actions.onToggleReveal(field.key) },
                    size = 21.dp,
                )
            },
        ) {
            if (revealed != null) {
                LtrText(revealed, t.secret, c.text, maxLines = 4)
            } else {
                Text(
                    "••••••••••••••",
                    style = t.secretDots,
                    color = c.text,
                    modifier = Modifier.semantics { contentDescription = hiddenDescription },
                )
            }
        }
    } else {
        val value = field.value.orEmpty()
        FieldShell(
            label = label,
            onClick = { actions.onCopy(field.key) },
            clickLabel = copy,
            trailing = { GhostIconButton(QaflIcons.Copy, copy, c.tintText, { actions.onCopy(field.key) }) },
        ) {
            if (field.kind == FieldKind.USERNAME) LtrText(value, t.body, c.text, maxLines = 3) else Text(value, style = t.body, color = c.text)
        }
    }
}

@Composable
private fun StrengthWord(quality: PasswordQuality?) {
    val c = Qafl.colors
    val (word, color) = when (quality) {
        PasswordQuality.EXCELLENT -> stringResource(R.string.strength_strong) to c.tintText
        PasswordQuality.GOOD -> stringResource(R.string.strength_good) to c.tintText
        PasswordQuality.WEAK -> stringResource(R.string.strength_weak) to c.attentionText
        PasswordQuality.POOR, PasswordQuality.BAD -> stringResource(R.string.strength_very_weak) to c.danger
        null -> return
    }
    Box(Modifier.size(6.dp).clip(CircleShape).background(if (color == c.tintText) c.accent else color))
    Text(word, style = Qafl.type.caption.copy(fontWeight = FontWeight.Medium), color = color)
}

@Composable
private fun CodeRow(code: CodeUi, actions: ItemActions) {
    val c = Qafl.colors
    val t = Qafl.type
    val ending = code.remaining <= 5
    val color = if (ending) c.attentionText else c.tintText
    FieldShell(
        label = stringResource(R.string.one_time_code),
        onClick = actions.onCopyCode,
        clickLabel = stringResource(R.string.copy_code),
        trailing = {
            CountdownRing(
                code.remaining.toFloat() / code.period.coerceAtLeast(1),
                if (ending) c.attentionText else c.accent,
                size = 44.dp,
                stroke = 3.dp,
                label = code.remaining.toString(),
            )
            Spacer(Modifier.width(6.dp))
        },
    ) {
        LtrText(code.code, t.code, color)
    }
}

@Composable
private fun HealthNote(state: ItemScreenState, actions: ItemActions) {
    val c = Qafl.colors
    val h = state.health ?: return
    val problem = when {
        h.reusedWith > 0 -> androidx.compose.ui.res.pluralStringResource(R.plurals.item_reused, h.reusedWith, h.reusedWith)
        h.quality == PasswordQuality.BAD || h.quality == PasswordQuality.POOR || h.quality == PasswordQuality.WEAK ->
            stringResource(R.string.item_weak)
        h.expired -> stringResource(R.string.item_expired)
        else -> null
    }
    if (problem == null) {
        if (h.quality == PasswordQuality.EXCELLENT || h.quality == PasswordQuality.GOOD) {
            CalmNote(stringResource(R.string.item_strong_unique))
        }
        return
    }
    Row(
        Modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(16.dp))
            .background(c.attention)
            .padding(start = 16.dp, end = 8.dp, top = 8.dp, bottom = 8.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(10.dp),
    ) {
        QIcon(QaflIcons.ShieldWarn, c.attentionText)
        Text(problem, style = Qafl.type.caption.copy(fontSize = 14.sp, lineHeight = 20.sp), color = c.text, modifier = Modifier.weight(1f).padding(vertical = 4.dp))
        if (state.canEdit) {
            Text(
                stringResource(R.string.fix),
                style = Qafl.type.label,
                color = c.attentionText,
                modifier = Modifier
                    .clip(RoundedCornerShape(12.dp))
                    .clickable(role = Role.Button, onClick = actions.onFix)
                    .heightIn(min = 48.dp)
                    .padding(horizontal = 12.dp, vertical = 14.dp),
            )
        }
    }
}
