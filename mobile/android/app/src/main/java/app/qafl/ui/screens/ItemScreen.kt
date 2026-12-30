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

import androidx.compose.foundation.ExperimentalFoundationApi
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.combinedClickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.IntrinsicSize
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.stateDescription
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextDirection
import androidx.compose.ui.unit.LayoutDirection
import app.qafl.R
import app.qafl.core.FieldKind
import app.qafl.core.FieldView
import app.qafl.core.ItemDetail
import app.qafl.core.PasswordQuality
import app.qafl.ui.components.GhostIconButton
import app.qafl.ui.components.GroupCard
import app.qafl.ui.components.HeaderButton
import app.qafl.ui.components.LetterTile
import app.qafl.ui.components.LineRow
import app.qafl.ui.components.LiveCode
import app.qafl.ui.components.LogoIsland
import app.qafl.ui.components.LtrText
import app.qafl.ui.components.NoteTone
import app.qafl.ui.components.QIcon
import app.qafl.ui.components.QaflIcons
import app.qafl.ui.components.QaflNote
import app.qafl.ui.components.STACK_FONT
import app.qafl.ui.components.SecretDots
import app.qafl.ui.components.TimeBar
import app.qafl.ui.components.fieldLabel
import app.qafl.ui.components.focusRing
import app.qafl.ui.components.isFine
import app.qafl.ui.components.secretText
import app.qafl.ui.components.strengthWord
import app.qafl.ui.components.typeName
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
    /** What was copied a moment ago: a field key, or [COPIED_CODE]. Its row says so. */
    val copied: String? = null,
    /** How many earlier passwords the item keeps. */
    val earlierPasswords: Int = 0,
)

/** [ItemScreenState.copied] for the one-time code. */
const val COPIED_CODE = "otp"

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
    val onHistory: () -> Unit = {},
)

/** One item (MOBILE.md §5.3): its face, the two or three things people come for, and every field as a button that copies. */
@Composable
fun ItemScreen(state: ItemScreenState, actions: ItemActions) {
    val c = Qafl.colors
    val m = Qafl.metrics
    Column(Modifier.fillMaxSize().background(c.screen).statusBarsPadding()) {
        ItemHeader(state, actions)
        Column(
            Modifier
                .weight(1f)
                .fillMaxWidth()
                .verticalScroll(rememberScrollState())
                .navigationBarsPadding()
                .padding(start = m.space16, end = m.space16, bottom = m.space32),
            verticalArrangement = Arrangement.spacedBy(m.space14),
        ) {
            ItemHead(state, actions)
            HealthNote(state, actions)
            ItemFields(state, actions)
            ItemNotes(state, actions)
            AboutItem(state, actions)
        }
    }
}

/** Back, then the star, edit and more. A message takes the middle of it, with the logo it comes out of. */
@Composable
private fun ItemHeader(state: ItemScreenState, actions: ItemActions) {
    val c = Qafl.colors
    val m = Qafl.metrics
    val favorite = state.detail.summary.favorite
    Row(
        Modifier.fillMaxWidth().padding(start = m.space8, end = m.space8, top = m.space4, bottom = m.space4),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        HeaderButton(QaflIcons.Back, stringResource(R.string.back), actions.onBack, directional = true)
        LogoIsland(null, {}, Modifier.weight(1f)) {
            Spacer(Modifier.weight(1f))
            val onFavorite = actions.onFavorite
            if (onFavorite != null) {
                HeaderButton(
                    if (favorite) QaflIcons.StarFilled else QaflIcons.Star,
                    stringResource(if (favorite) R.string.unfavorite else R.string.favorite),
                    onFavorite,
                    tint = if (favorite) c.brass else c.text,
                )
            }
            if (state.canEdit) HeaderButton(QaflIcons.Edit, stringResource(R.string.edit), actions.onEdit)
        }
        val onMore = actions.onMore
        if (onMore != null) HeaderButton(QaflIcons.More, stringResource(R.string.more_actions), onMore)
    }
}

@Composable
private fun ItemHead(state: ItemScreenState, actions: ItemActions) {
    val c = Qafl.colors
    val t = Qafl.type
    val m = Qafl.metrics
    val s = state.detail.summary
    Column(Modifier.fillMaxWidth().padding(bottom = m.space2), horizontalAlignment = Alignment.CenterHorizontally) {
        LetterTile(s.tileLetter, s.tileHue.toInt(), size = m.tileSizeHero)
        Text(
            s.title.ifBlank { stringResource(R.string.untitled) },
            style = t.itemTitle,
            color = c.text,
            textAlign = TextAlign.Center,
            modifier = Modifier.padding(top = m.space8).semantics { heading() },
        )
        val site = (s.host ?: state.detail.url)?.takeIf { s.typeId != "wifi" }
        if (site != null) {
            val open = stringResource(R.string.open_site)
            Box(
                Modifier
                    .focusRing(m.radiusIconButton)
                    .clip(RoundedCornerShape(m.radiusIconButton))
                    .clickable(role = Role.Button, onClickLabel = open, onClick = actions.onOpenSite)
                    .heightIn(min = m.minTouchTarget)
                    .padding(horizontal = m.space12),
                contentAlignment = Alignment.Center,
            ) {
                Text(site, style = t.bodySmallStrong.copy(textDirection = TextDirection.Ltr), color = c.tintText, textAlign = TextAlign.Center)
            }
        } else {
            Text(typeName(s.typeId), style = t.bodySmall, color = c.textSecondary, modifier = Modifier.padding(top = m.space4, bottom = m.space8))
        }
        HeadActions(state, actions)
    }
}

private class HeadAction(val label: String, val description: String, val icon: ImageVector, val tag: String, val onClick: () -> Unit)

/** What people open an item for, as up to three tiles. The first is the screen's one filled green. */
@Composable
private fun HeadActions(state: ItemScreenState, actions: ItemActions) {
    val m = Qafl.metrics
    val d = state.detail
    val has = { key: String -> d.fields.any { it.key == key } }
    // Cards, networks, notes and people are read, not signed in with: their rows are enough.
    if (d.summary.typeId !in setOf("login", "api-key", "server")) return
    val list = buildList {
        if (has("Password")) add(HeadAction(fieldLabel("Password"), stringResource(R.string.copy_password), QaflIcons.PasswordBox, "password") { actions.onCopy("Password") })
        if (has("UserName")) add(HeadAction(fieldLabel("UserName"), stringResource(R.string.copy_username), QaflIcons.Login, "username") { actions.onCopy("UserName") })
        if (d.url != null) add(HeadAction(stringResource(R.string.open_site), stringResource(R.string.open_site), QaflIcons.Open, "site", actions.onOpenSite))
    }
    if (list.isEmpty()) return
    if (LocalDensity.current.fontScale >= STACK_FONT) {
        Column(Modifier.fillMaxWidth().padding(top = m.space8), verticalArrangement = Arrangement.spacedBy(m.space8)) {
            list.forEachIndexed { i, action -> HeadTile(action, main = i == 0, stacked = true, Modifier.fillMaxWidth()) }
        }
    } else {
        Row(Modifier.fillMaxWidth().height(IntrinsicSize.Max).padding(top = m.space8), horizontalArrangement = Arrangement.spacedBy(m.space8)) {
            list.forEachIndexed { i, action -> HeadTile(action, main = i == 0, stacked = false, Modifier.weight(1f).fillMaxHeight()) }
        }
    }
}

@Composable
private fun HeadTile(action: HeadAction, main: Boolean, stacked: Boolean, modifier: Modifier) {
    val c = Qafl.colors
    val m = Qafl.metrics
    val ink = if (main) c.onAccent else c.text
    val lead = if (main) m.radiusBolt else m.radiusDock
    val shape = RoundedCornerShape(topStart = lead, bottomStart = lead, topEnd = m.radiusDock, bottomEnd = m.radiusDock)
    val press = modifier
        .focusRing(shape)
        .clip(shape)
        .background(if (main) c.accent else c.card)
        .clickable(role = Role.Button, onClick = action.onClick)
        .semantics { contentDescription = action.description }
        .testTag("item-quick-${action.tag}")
    if (stacked) {
        Row(
            press.heightIn(min = m.lineHeight).padding(horizontal = m.space18, vertical = m.space12),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(m.space14),
        ) {
            QIcon(action.icon, if (main) c.onAccent else c.tintText, size = m.iconNav)
            Text(action.label, style = Qafl.type.bodyStrong, color = ink)
        }
    } else {
        Column(
            press.heightIn(min = m.choiceHeight).padding(horizontal = m.space6, vertical = m.space12),
            horizontalAlignment = Alignment.CenterHorizontally,
            verticalArrangement = Arrangement.spacedBy(m.space6, Alignment.CenterVertically),
        ) {
            QIcon(action.icon, if (main) c.onAccent else c.tintText, size = m.iconNav)
            Text(action.label, style = Qafl.type.caption.copy(fontWeight = Qafl.type.bodyStrong.fontWeight), color = ink, textAlign = TextAlign.Center)
        }
    }
}

@Composable
private fun ItemFields(state: ItemScreenState, actions: ItemActions) {
    val d = state.detail
    val code = state.code
    val passkey = d.passkey
    val wifi = d.summary.typeId == "wifi"
    if (d.fields.isEmpty() && code == null && passkey == null && !wifi) return
    GroupCard {
        val afterPassword = d.fields.any { it.key == "Password" }
        if (code != null && !afterPassword) CodeRow(code, state.copied == COPIED_CODE, actions)
        for (field in d.fields) {
            FieldRow(field, state, actions)
            if (field.key == "Password" && code != null) CodeRow(code, state.copied == COPIED_CODE, actions)
        }
        if (passkey != null) {
            // Information only: nothing happens on a tap.
            LineRow(stringResource(R.string.passkey), detail = stringResource(R.string.passkey_signs_in, passkey.relyingParty), icon = QaflIcons.Passkey)
        }
        if (wifi) {
            LineRow(
                stringResource(R.string.wifi_guest),
                detail = stringResource(R.string.wifi_guest_sub),
                icon = QaflIcons.Qr,
                opens = true,
                onClick = actions.onShowWifiQr,
            )
        }
    }
}

/**
 * A field. The whole row copies it, takes the tint and says so for a moment. A long press on a
 * secret shows it in large type, which TalkBack offers too.
 */
@OptIn(ExperimentalFoundationApi::class, ExperimentalLayoutApi::class)
@Composable
private fun CopyRow(
    label: String,
    copied: Boolean,
    onCopy: () -> Unit,
    copyLabel: String,
    tag: String? = null,
    tagFine: Boolean = true,
    onLong: (() -> Unit)? = null,
    longLabel: String? = null,
    trailing: (@Composable () -> Unit)? = null,
    under: (@Composable (Modifier) -> Unit)? = null,
    value: @Composable () -> Unit,
) {
    val c = Qafl.colors
    val t = Qafl.type
    val m = Qafl.metrics
    val done = stringResource(R.string.copied)
    Box(Modifier.fillMaxWidth().background(if (copied) c.tint else Color.Transparent)) {
        Row(verticalAlignment = Alignment.CenterVertically) {
            Row(
                Modifier
                    .weight(1f)
                    .focusRing(m.radiusRow)
                    .combinedClickable(role = Role.Button, onClickLabel = copyLabel, onLongClickLabel = longLabel, onLongClick = onLong, onClick = onCopy)
                    .then(if (copied) Modifier.semantics { stateDescription = done } else Modifier)
                    .heightIn(min = m.fieldHeight)
                    .padding(start = m.space18, end = if (trailing == null) m.space18 else m.space4, top = m.space10, bottom = if (under == null) m.space10 else m.space14),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(m.space8),
            ) {
                Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(m.space2)) {
                    FlowRow(horizontalArrangement = Arrangement.spacedBy(m.space8)) {
                        Text(label, style = t.caption, color = c.textSecondary)
                        if (tag != null) Text(tag, style = t.label, color = if (tagFine) c.tintText else c.attentionText)
                    }
                    value()
                }
                if (copied) {
                    QIcon(QaflIcons.Check, c.tintText, size = m.iconSmall)
                    if (LocalDensity.current.fontScale < STACK_FONT) Text(done, style = t.label, color = c.tintText)
                }
            }
            if (trailing != null) Box(Modifier.padding(end = m.space8)) { trailing() }
        }
        under?.invoke(Modifier.align(Alignment.BottomCenter).padding(horizontal = m.space18).padding(bottom = m.space6))
    }
}

@Composable
private fun RevealButton(shown: Boolean, onToggle: () -> Unit) = GhostIconButton(
    if (shown) QaflIcons.EyeOff else QaflIcons.Eye,
    stringResource(if (shown) R.string.hide else R.string.show),
    Qafl.colors.textSecondary,
    onToggle,
    size = Qafl.metrics.iconNav,
)

@Composable
private fun FieldRow(field: FieldView, state: ItemScreenState, actions: ItemActions) {
    val c = Qafl.colors
    val t = Qafl.type
    val label = fieldLabel(field.key)
    val copy = stringResource(R.string.copy_field, label)
    val copied = state.copied == field.key
    if (!field.protected) {
        CopyRow(label, copied, { actions.onCopy(field.key) }, copy) {
            val value = field.value.orEmpty()
            if (field.kind == FieldKind.USERNAME) LtrText(value, t.bodyStrong, c.text, maxLines = 3) else Text(value, style = t.bodyStrong, color = c.text)
        }
        return
    }
    val revealed = state.revealed[field.key]
    val health = state.health?.takeIf { field.key == "Password" }
    val quality = health?.quality
    val tag = when {
        health == null || quality == null -> null
        health.reusedWith > 0 && quality.isFine -> stringResource(R.string.strength_reused)
        quality == PasswordQuality.EXCELLENT || quality == PasswordQuality.GOOD -> stringResource(R.string.strength_only_here, strengthWord(quality))
        else -> strengthWord(quality)
    }
    CopyRow(
        label,
        copied,
        { actions.onCopy(field.key) },
        copy,
        tag = tag,
        tagFine = quality?.isFine == true && health.reusedWith == 0,
        onLong = { actions.onLargeType(field.key) },
        longLabel = stringResource(R.string.large_type),
        trailing = { RevealButton(revealed != null) { actions.onToggleReveal(field.key) } },
    ) {
        if (revealed != null) {
            val rtl = LocalLayoutDirection.current == LayoutDirection.Rtl
            Text(
                secretText(revealed),
                style = t.secret.copy(textDirection = TextDirection.Ltr, textAlign = if (rtl) TextAlign.Right else TextAlign.Left),
                color = c.text,
            )
        } else {
            SecretDots(stringResource(R.string.hidden_field_description, label))
        }
    }
}

@Composable
private fun CodeRow(code: CodeUi, copied: Boolean, actions: ItemActions) {
    val c = Qafl.colors
    val ending = code.remaining <= CODE_ENDING_S
    CopyRow(
        stringResource(R.string.one_time_code),
        copied,
        actions.onCopyCode,
        stringResource(R.string.copy_code),
        tag = if (ending) stringResource(R.string.code_new_in, code.remaining) else null,
        tagFine = false,
        under = { TimeBar(code.remaining.toFloat() / code.period.coerceAtLeast(1), if (ending) c.attentionText else c.accent, it) },
    ) { LiveCode(code.code, Qafl.type.code, c.text) }
}

/** From here on a code is about to change, and copying gives the next one. */
const val CODE_ENDING_S = 5

@Composable
private fun ItemNotes(state: ItemScreenState, actions: ItemActions) {
    val d = state.detail
    if (d.notes == null && !d.notesProtected) return
    val c = Qafl.colors
    val revealed = state.revealed["Notes"]
    val shown = d.notes ?: revealed
    val label = fieldLabel("Notes")
    GroupCard {
        CopyRow(
            label,
            state.copied == "Notes",
            { actions.onCopy("Notes") },
            stringResource(R.string.copy_note),
            trailing = if (d.notesProtected) ({ RevealButton(revealed != null) { actions.onToggleReveal("Notes") } }) else null,
        ) {
            if (shown != null) {
                Text(shown, style = Qafl.type.body.copy(textDirection = TextDirection.Content), color = c.text)
            } else {
                SecretDots(stringResource(R.string.hidden_field_description, label))
            }
        }
    }
}

/** What is known about the item and rarely needed: its folder and tags, files, dates, earlier passwords. */
@Composable
private fun AboutItem(state: ItemScreenState, actions: ItemActions) {
    val d = state.detail
    val s = d.summary
    GroupCard {
        for (name in d.attachments) LineRow(name, detail = stringResource(R.string.attachment_sub), icon = QaflIcons.Attachment)
        if (s.folder.isNotEmpty() || s.tags.isNotEmpty()) {
            val tags = if (s.tags.isEmpty()) null else stringResource(R.string.item_tags, s.tags.joinToString(" · "))
            if (s.folder.isNotEmpty()) {
                LineRow(stringResource(R.string.item_in_folder, s.folder), detail = tags, icon = QaflIcons.Folder)
            } else if (tags != null) {
                LineRow(tags, icon = QaflIcons.Folder)
            }
        }
        if (state.earlierPasswords > 0) {
            LineRow(
                pluralStringResource(R.plurals.earlier_passwords, state.earlierPasswords, state.earlierPasswords),
                detail = stringResource(R.string.earlier_passwords_sub),
                icon = QaflIcons.Clock,
                opens = true,
                onClick = actions.onHistory,
            )
        }
        LineRow(state.lastUsed, detail = state.dates, icon = QaflIcons.Info)
    }
}

/** The one thing about this password that is worth doing something about, and the way to do it. */
@Composable
private fun HealthNote(state: ItemScreenState, actions: ItemActions) {
    val c = Qafl.colors
    val m = Qafl.metrics
    val h = state.health ?: return
    val quality = h.quality
    val (title, body) = when {
        h.reusedWith > 0 -> pluralStringResource(R.plurals.item_reused, h.reusedWith, h.reusedWith) to stringResource(R.string.item_reused_body)
        quality != null && !quality.isFine -> stringResource(R.string.item_weak) to stringResource(R.string.item_weak_body)
        h.expired -> stringResource(R.string.item_expired) to stringResource(R.string.note_expired_body)
        else -> return
    }
    QaflNote(QaflIcons.ShieldWarn, title, body, tone = NoteTone.Attention) {
        if (state.canEdit) {
            Box(
                Modifier
                    .focusRing(m.radiusInput)
                    .clip(RoundedCornerShape(m.radiusInput))
                    .background(c.card)
                    .clickable(role = Role.Button, onClick = actions.onFix)
                    .heightIn(min = m.minTouchTarget)
                    .padding(horizontal = m.space20, vertical = m.space8),
                contentAlignment = Alignment.Center,
            ) { Text(stringResource(R.string.fix), style = Qafl.type.bodyStrong, color = c.text) }
        }
    }
}
