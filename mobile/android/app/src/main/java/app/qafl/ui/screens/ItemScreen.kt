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
import androidx.compose.material3.DropdownMenu
import androidx.compose.material3.DropdownMenuItem
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.heading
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
import app.qafl.ui.components.focusRing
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
    val m = Qafl.metrics
    val d = state.detail
    val s = d.summary
    Column(
        Modifier
            .fillMaxSize()
            .background(c.screen)
            .statusBarsPadding()
            .verticalScroll(rememberScrollState())
            .navigationBarsPadding()
            .padding(start = m.space16, end = m.space16, top = m.screenVertical, bottom = m.space32),
        verticalArrangement = Arrangement.spacedBy(m.space14),
    ) {
        BarRow {
            GhostIconButton(QaflIcons.Back, stringResource(R.string.back), c.text, actions.onBack, size = m.iconBar, directional = true)
            Spacer(Modifier.weight(1f))
            val onFavorite = actions.onFavorite
            if (onFavorite != null) {
                GhostIconButton(
                    if (s.favorite) QaflIcons.StarFilled else QaflIcons.Star,
                    stringResource(if (s.favorite) R.string.unfavorite else R.string.favorite),
                    c.brass,
                    onFavorite,
                    size = m.iconNav,
                )
            } else if (s.favorite) {
                Box(Modifier.size(m.minTouchTarget), contentAlignment = Alignment.Center) {
                    QIcon(QaflIcons.StarFilled, c.brass, size = m.iconNav, description = stringResource(R.string.favorite))
                }
            }
            val onMore = actions.onMore
            if (onMore != null) GhostIconButton(QaflIcons.More, stringResource(R.string.more_actions), c.text, onMore)
            if (state.canEdit) EditPill(actions.onEdit)
        }
        // Header: the 64 dp tile and the title at 24 sp (spec §1.6).
        Row(
            Modifier.fillMaxWidth().padding(horizontal = m.space4),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(m.space16),
        ) {
            LetterTile(s.tileLetter, s.tileHue.toInt(), size = m.tileSizeHero)
            Column(Modifier.weight(1f)) {
                Text(
                    s.title.ifBlank { stringResource(R.string.untitled) },
                    style = t.itemTitle,
                    color = c.text,
                    modifier = Modifier.semantics { heading() },
                )
                FlowRow(
                    Modifier.padding(top = m.space2),
                    horizontalArrangement = Arrangement.spacedBy(m.space8),
                    verticalArrangement = Arrangement.Center,
                ) {
                    Text(state.lastUsed, style = t.caption, color = c.textSecondary, modifier = Modifier.align(Alignment.CenterVertically))
                    if (s.folder.isNotEmpty()) {
                        Row(
                            Modifier.align(Alignment.CenterVertically),
                            verticalAlignment = Alignment.CenterVertically,
                            horizontalArrangement = Arrangement.spacedBy(m.space4),
                        ) {
                            QIcon(QaflIcons.Folder, c.textSecondary, size = m.iconSmall)
                            Text(s.folder, style = t.caption, color = c.textSecondary)
                        }
                    }
                }
            }
        }
        QuickActions(state, actions)
        FieldsCard(state, actions)
        HealthNote(state, actions)
        val url = d.url
        if (url != null && s.typeId != "wifi") {
            SectionLabel(stringResource(R.string.website))
            GroupCard {
                FieldShell(
                    label = fieldLabel("URL"),
                    onClick = actions.onOpenSite,
                    clickLabel = stringResource(R.string.open_site),
                    menu = listOf(stringResource(R.string.copy_website) to { actions.onCopy("URL") }),
                    trailing = {
                        Box(Modifier.size(m.minTouchTarget), contentAlignment = Alignment.Center) {
                            QIcon(QaflIcons.Open, c.textSecondary, size = m.iconSmall)
                        }
                    },
                ) {
                    LtrText(s.host ?: url, t.body, c.tintText)
                }
            }
        }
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
                        .padding(start = m.space16, end = m.space6, top = m.space12, bottom = m.space12),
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
        if (s.tags.isNotEmpty()) {
            SectionLabel(stringResource(R.string.tags))
            FlowRow(
                Modifier.fillMaxWidth(),
                horizontalArrangement = Arrangement.spacedBy(m.space8),
                verticalArrangement = Arrangement.spacedBy(m.space8),
            ) {
                for (tag in s.tags) TagChip(tag)
            }
        }
        if (d.attachments.isNotEmpty()) {
            SectionLabel(stringResource(R.string.attachments))
            GroupCard {
                d.attachments.forEachIndexed { i, name ->
                    if (i > 0) RowDivider(m.space16)
                    Row(
                        Modifier.fillMaxWidth().heightIn(min = m.buttonHeight).padding(horizontal = m.space16),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(m.space10),
                    ) {
                        QIcon(QaflIcons.Attachment, c.textSecondary)
                        LtrText(name, t.body, c.text)
                    }
                }
            }
        }
        Text(state.dates, style = t.caption, color = c.textSecondary, modifier = Modifier.padding(horizontal = m.space4))
    }
}

/** Edit, top-right: a teal filled pill (spec §1.6). */
@Composable
private fun EditPill(onEdit: () -> Unit) {
    val c = Qafl.colors
    val m = Qafl.metrics
    val shape = RoundedCornerShape(percent = 50)
    Box(
        Modifier
            .heightIn(min = m.minTouchTarget)
            .focusRing(m.minTouchTarget / 2)
            .clip(shape)
            .clickable(role = Role.Button, onClick = onEdit)
            .padding(vertical = m.space6),
        contentAlignment = Alignment.Center,
    ) {
        Text(
            stringResource(R.string.edit),
            style = Qafl.type.bodySmallStrong,
            color = c.onAccent,
            modifier = Modifier
                .clip(shape)
                .background(c.accent)
                .padding(horizontal = m.space16, vertical = m.space8),
        )
    }
}

@Composable
private fun TagChip(tag: String) {
    val c = Qafl.colors
    val m = Qafl.metrics
    val shape = RoundedCornerShape(percent = 50)
    Text(
        tag,
        style = Qafl.type.bodySmallStrong,
        color = c.text,
        modifier = Modifier
            .clip(shape)
            .background(c.field)
            .heightIn(min = m.chipMinHeight)
            .padding(horizontal = m.space14, vertical = m.space8),
    )
}

private class ItemQuickAction(val label: String, val icon: ImageVector, val onClick: () -> Unit, val tag: String)

/**
 * Up to four round tinted buttons with their labels under them (polish guide C, quick
 * actions): Copy password · Copy username · Open website · Copy code, or the type's own pair.
 */
@Composable
private fun QuickActions(state: ItemScreenState, actions: ItemActions) {
    val c = Qafl.colors
    val m = Qafl.metrics
    val d = state.detail
    val has = { key: String -> d.fields.any { it.key == key } }
    val list = buildList {
        when (d.summary.typeId) {
            "card" -> {
                if (has("Card number")) add(ItemQuickAction(stringResource(R.string.copy_number), QaflIcons.Card, { actions.onCopy("Card number") }, "number"))
                if (has("Security code")) add(ItemQuickAction(stringResource(R.string.copy_code), QaflIcons.Key, { actions.onCopy("Security code") }, "cvc"))
            }
            "wifi" -> {
                if (has("Password")) add(ItemQuickAction(stringResource(R.string.copy_password), QaflIcons.Copy, { actions.onCopy("Password") }, "password"))
                add(ItemQuickAction(stringResource(R.string.show_qr), QaflIcons.Qr, actions.onShowWifiQr, "qr"))
            }
            "secure-note" -> {
                if (d.notes != null || d.notesProtected) add(ItemQuickAction(stringResource(R.string.copy_note), QaflIcons.Copy, { actions.onCopy("Notes") }, "note"))
            }
            else -> {
                if (has("Password")) add(ItemQuickAction(stringResource(R.string.copy_password), QaflIcons.Key, { actions.onCopy("Password") }, "password"))
                if (has("UserName")) add(ItemQuickAction(stringResource(R.string.copy_username), QaflIcons.Identity, { actions.onCopy("UserName") }, "username"))
                if (d.url != null) add(ItemQuickAction(stringResource(R.string.open_site), QaflIcons.Open, actions.onOpenSite, "site"))
                if (state.code != null) add(ItemQuickAction(stringResource(R.string.copy_code), QaflIcons.Timer, actions.onCopyCode, "code"))
            }
        }
    }
    if (list.isEmpty()) return
    Row(Modifier.fillMaxWidth().padding(vertical = m.space4), horizontalArrangement = Arrangement.SpaceEvenly) {
        for (action in list.take(4)) {
            Column(
                Modifier
                    .weight(1f)
                    .focusRing(m.radiusInput)
                    .clip(RoundedCornerShape(m.radiusInput))
                    .clickable(role = Role.Button, onClick = action.onClick)
                    .padding(vertical = m.space6)
                    .testTag("item-quick-${action.tag}"),
                horizontalAlignment = Alignment.CenterHorizontally,
                verticalArrangement = Arrangement.spacedBy(m.space6),
            ) {
                Box(Modifier.size(m.inputHeight).clip(CircleShape).background(c.tint), contentAlignment = Alignment.Center) {
                    QIcon(action.icon, c.tintText, size = m.iconBar)
                }
                Text(action.label, style = Qafl.type.caption, color = c.text, textAlign = TextAlign.Center, maxLines = 2)
            }
        }
    }
}

@Composable
private fun FieldsCard(state: ItemScreenState, actions: ItemActions) {
    val c = Qafl.colors
    val t = Qafl.type
    val m = Qafl.metrics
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
            // Information only: nothing happens on a tap.
            Row(
                Modifier.fillMaxWidth().heightIn(min = m.rowHeight).padding(start = m.space16, end = m.space6, top = m.space10, bottom = m.space10),
                verticalAlignment = Alignment.CenterVertically,
            ) {
                Column(Modifier.weight(1f)) {
                    Text(stringResource(R.string.passkey), style = t.caption, color = c.textSecondary)
                    Spacer(Modifier.height(m.space2))
                    Text(stringResource(R.string.passkey_saved_for, passkey.relyingParty), style = t.body, color = c.text)
                }
                Box(Modifier.size(m.minTouchTarget), contentAlignment = Alignment.Center) { QIcon(QaflIcons.Passkey, c.textSecondary) }
            }
        }
    }
    if (rows.isEmpty()) return
    GroupCard {
        rows.forEachIndexed { i, row ->
            if (i > 0) RowDivider(m.space16)
            row()
        }
    }
}

/**
 * A field: the label above the value. A tap copies; a long press opens the field's menu
 * (Reveal, Large type, Copy), which the ⋮ trailing button also opens.
 */
@Composable
private fun FieldShell(
    label: String,
    onClick: () -> Unit,
    clickLabel: String? = null,
    menu: List<Pair<String, () -> Unit>> = emptyList(),
    labelExtra: (@Composable () -> Unit)? = null,
    trailing: @Composable () -> Unit,
    value: @Composable () -> Unit,
) {
    val c = Qafl.colors
    val m = Qafl.metrics
    var menuOpen by remember { mutableStateOf(false) }
    Box {
        Row(
            Modifier
                .fillMaxWidth()
                .tapRow(onClick = onClick, onLongClick = if (menu.isEmpty()) null else ({ menuOpen = true }), label = clickLabel)
                .heightIn(min = m.rowHeight)
                .padding(start = m.space16, end = m.space6, top = m.space10, bottom = m.space10),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            Column(Modifier.weight(1f)) {
                Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(m.space6)) {
                    Text(label, style = Qafl.type.caption, color = c.textSecondary)
                    labelExtra?.invoke()
                }
                Spacer(Modifier.height(m.space2))
                value()
            }
            trailing()
            if (menu.isNotEmpty()) {
                GhostIconButton(QaflIcons.More, stringResource(R.string.field_more, label), c.textSecondary, { menuOpen = true }, size = m.iconSmall)
            }
        }
        DropdownMenu(expanded = menuOpen, onDismissRequest = { menuOpen = false }) {
            for ((text, action) in menu) {
                DropdownMenuItem(
                    text = { Text(text, style = Qafl.type.body, color = c.text) },
                    onClick = {
                        menuOpen = false
                        action()
                    },
                )
            }
        }
    }
}

@Composable
private fun FieldRow(field: FieldView, state: ItemScreenState, actions: ItemActions) {
    val c = Qafl.colors
    val t = Qafl.type
    val m = Qafl.metrics
    val label = fieldLabel(field.key)
    val copy = stringResource(R.string.copy_field, label)
    if (field.protected) {
        val revealed = state.revealed[field.key]
        val hiddenDescription = stringResource(R.string.hidden_field_description, label)
        FieldShell(
            label = label,
            onClick = { actions.onCopy(field.key) },
            clickLabel = copy,
            menu = listOf(
                stringResource(if (revealed != null) R.string.hide else R.string.show) to { actions.onToggleReveal(field.key) },
                stringResource(R.string.large_type) to { actions.onLargeType(field.key) },
                copy to { actions.onCopy(field.key) },
            ),
            labelExtra = if (field.key == "Password") ({ StrengthWord(state.health?.quality) }) else null,
            trailing = {
                GhostIconButton(
                    if (revealed != null) QaflIcons.EyeOff else QaflIcons.Eye,
                    stringResource(if (revealed != null) R.string.hide else R.string.show),
                    c.textSecondary,
                    { actions.onToggleReveal(field.key) },
                    size = m.icon,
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

/** The strength word with a small ring filled to match ("Strong"). */
@Composable
private fun StrengthWord(quality: PasswordQuality?) {
    val c = Qafl.colors
    val m = Qafl.metrics
    val (word, color, fill) = when (quality) {
        PasswordQuality.EXCELLENT -> Triple(stringResource(R.string.strength_strong), c.tintText, 1f)
        PasswordQuality.GOOD -> Triple(stringResource(R.string.strength_good), c.tintText, 0.75f)
        PasswordQuality.WEAK -> Triple(stringResource(R.string.strength_weak), c.attentionText, 0.45f)
        PasswordQuality.POOR, PasswordQuality.BAD -> Triple(stringResource(R.string.strength_very_weak), c.danger, 0.2f)
        null -> return
    }
    val ring = if (color == c.tintText) c.accent else color
    val track = c.hairline
    Box(
        Modifier.size(m.iconSmall - m.space4).drawBehind {
            val w = m.borderStrong.toPx()
            val d = size.minDimension - w
            drawArc(track, 0f, 360f, false, Offset(w / 2, w / 2), Size(d, d), style = Stroke(w))
            drawArc(ring, -90f, 360f * fill, false, Offset(w / 2, w / 2), Size(d, d), style = Stroke(w, cap = StrokeCap.Round))
        },
    )
    Text(word, style = Qafl.type.label, color = color)
}

@Composable
private fun CodeRow(code: CodeUi, actions: ItemActions) {
    val c = Qafl.colors
    val t = Qafl.type
    val m = Qafl.metrics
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
                label = code.remaining.toString(),
            )
            Spacer(Modifier.width(m.space6))
        },
    ) {
        LtrText(code.code, t.code, color)
    }
}

@Composable
private fun HealthNote(state: ItemScreenState, actions: ItemActions) {
    val c = Qafl.colors
    val m = Qafl.metrics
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
            .clip(RoundedCornerShape(m.radiusInput))
            .background(c.attention)
            .padding(start = m.space16, end = m.space8, top = m.space8, bottom = m.space8),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(m.space10),
    ) {
        QIcon(QaflIcons.ShieldWarn, c.attentionText)
        Text(problem, style = Qafl.type.bodySmall, color = c.text, modifier = Modifier.weight(1f).padding(vertical = m.space4))
        if (state.canEdit) {
            Text(
                stringResource(R.string.fix),
                style = Qafl.type.label,
                color = c.attentionText,
                modifier = Modifier
                    .focusRing(m.radiusIconButton)
                    .clip(RoundedCornerShape(m.radiusIconButton))
                    .clickable(role = Role.Button, onClick = actions.onFix)
                    .heightIn(min = m.minTouchTarget)
                    .padding(horizontal = m.space12, vertical = m.space14),
            )
        }
    }
}
