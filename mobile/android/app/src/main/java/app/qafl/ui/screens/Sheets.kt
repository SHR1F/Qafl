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

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import app.qafl.ui.components.groupedRow
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawingPadding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.selection.selectable
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.ExperimentalMaterial3Api
import androidx.compose.material3.ModalBottomSheet
import androidx.compose.material3.Text
import androidx.compose.material3.rememberModalBottomSheetState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextDirection
import androidx.compose.ui.unit.LayoutDirection
import app.qafl.R
import app.qafl.core.ItemSummary
import app.qafl.data.VaultRef
import app.qafl.ui.components.BarRow
import app.qafl.ui.components.Crest
import app.qafl.ui.components.GhostIconButton
import app.qafl.ui.components.LetterTile
import app.qafl.ui.components.LtrText
import app.qafl.ui.components.QIcon
import app.qafl.ui.components.QaflIcons
import app.qafl.ui.components.SoftIcon
import app.qafl.ui.components.focusRing
import app.qafl.ui.theme.Qafl
import com.google.zxing.BarcodeFormat
import com.google.zxing.EncodeHintType
import com.google.zxing.qrcode.QRCodeWriter
import com.google.zxing.qrcode.decoder.ErrorCorrectionLevel

/** A Qafl sheet: 30 dp top corners on a scrim, with the grab handle (MOBILE.md §3.3). */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun QaflSheet(onDismiss: () -> Unit, content: @Composable ColumnScope.() -> Unit) {
    val c = Qafl.colors
    val m = Qafl.metrics
    ModalBottomSheet(
        onDismissRequest = onDismiss,
        sheetState = rememberModalBottomSheetState(skipPartiallyExpanded = true),
        containerColor = c.sheet,
        scrimColor = c.scrim,
        shape = RoundedCornerShape(topStart = m.radiusSheet, topEnd = m.radiusSheet),
        dragHandle = { SheetHandle() },
    ) {
        // Scrolls, so a long folder list, a long password history, big text or landscape
        // never pushes rows out of reach below the screen.
        Column(
            Modifier
                .navigationBarsPadding()
                .verticalScroll(rememberScrollState())
                .padding(start = m.sheetHorizontal, end = m.sheetHorizontal, bottom = m.sheetBottom)
                .testTag(SHEET_BODY_TAG),
            content = content,
        )
    }
}

/**
 * A sheet whose body is a lazy list, for lists that can grow without limit (folders, password
 * history): only the rows on screen are composed.
 */
@OptIn(ExperimentalMaterial3Api::class)
@Composable
fun QaflListSheet(onDismiss: () -> Unit, content: androidx.compose.foundation.lazy.LazyListScope.() -> Unit) {
    val c = Qafl.colors
    val m = Qafl.metrics
    ModalBottomSheet(
        onDismissRequest = onDismiss,
        sheetState = rememberModalBottomSheetState(skipPartiallyExpanded = true),
        containerColor = c.sheet,
        scrimColor = c.scrim,
        shape = RoundedCornerShape(topStart = m.radiusSheet, topEnd = m.radiusSheet),
        dragHandle = { SheetHandle() },
    ) {
        androidx.compose.foundation.lazy.LazyColumn(
            Modifier.navigationBarsPadding().testTag(SHEET_BODY_TAG),
            contentPadding = androidx.compose.foundation.layout.PaddingValues(
                start = m.sheetHorizontal,
                end = m.sheetHorizontal,
                bottom = m.sheetBottom,
            ),
            content = content,
        )
    }
}

const val SHEET_BODY_TAG = "qafl-sheet-body"

@Composable
fun SheetHandle() {
    val m = Qafl.metrics
    Box(
        Modifier
            .padding(top = m.space10, bottom = m.space14)
            .size(width = m.handleWidth, height = m.handleHeight)
            .clip(RoundedCornerShape(m.radiusXs))
            .background(Qafl.colors.strong),
    )
}

/** A sheet as drawn for screenshot tests and previews (no window, no scrim). */
@Composable
fun SheetFrame(content: @Composable ColumnScope.() -> Unit) {
    val c = Qafl.colors
    val m = Qafl.metrics
    Box(Modifier.fillMaxSize().background(c.scrim), contentAlignment = Alignment.BottomCenter) {
        Column(
            Modifier
                .fillMaxWidth()
                .clip(RoundedCornerShape(topStart = m.radiusSheet, topEnd = m.radiusSheet))
                .background(c.sheet)
                .navigationBarsPadding()
                .padding(start = m.sheetHorizontal, end = m.sheetHorizontal, bottom = m.sheetBottom),
            horizontalAlignment = Alignment.CenterHorizontally,
        ) {
            SheetHandle()
            Column(Modifier.fillMaxWidth(), content = content)
        }
    }
}

@Composable
private fun SheetTitle(title: String, subtitle: String? = null) {
    val c = Qafl.colors
    val m = Qafl.metrics
    Row(
        Modifier.fillMaxWidth().padding(horizontal = m.space4, vertical = m.space2),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(m.space12),
    ) {
        Crest(m.crestSheet)
        Column(Modifier.weight(1f)) {
            Text(title, style = Qafl.type.sheetTitle, color = c.text, modifier = Modifier.semantics { heading() })
            if (subtitle != null) Text(subtitle, style = Qafl.type.caption, color = c.textSecondary)
        }
    }
}

@Composable
private fun SheetAction(icon: ImageVector, text: String, onClick: () -> Unit, danger: Boolean = false) {
    val c = Qafl.colors
    val m = Qafl.metrics
    Row(
        Modifier
            .fillMaxWidth()
            .focusRing(m.radiusInput)
            .clip(RoundedCornerShape(m.radiusInput))
            .clickable(role = Role.Button, onClick = onClick)
            .heightIn(min = m.sheetActionHeight)
            .padding(horizontal = m.space8),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(m.space14),
    ) {
        SoftIcon(icon, if (danger) c.attention else c.tint, if (danger) c.danger else c.tintText)
        Text(text, style = Qafl.type.bodyStrong, color = if (danger) c.danger else c.text)
    }
}

/** Long-press on a Vault row (MOBILE.md §5.2). */
@Composable
fun QuickActionsContent(
    item: ItemSummary,
    hasUsername: Boolean,
    hasPassword: Boolean,
    onAction: (QuickAction) -> Unit,
) {
    val c = Qafl.colors
    val m = Qafl.metrics
    Row(
        Modifier.fillMaxWidth().padding(horizontal = m.space4, vertical = m.space4),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(m.space12),
    ) {
        LetterTile(item.tileLetter, item.tileHue.toInt())
        Column(Modifier.weight(1f)) {
            Text(item.title, style = Qafl.type.sheetTitle, color = c.text, maxLines = 1)
            if (item.subtitle.isNotEmpty()) {
                if (item.subtitleIsLtr) LtrText(item.subtitle, Qafl.type.caption, c.textSecondary) else Text(item.subtitle, style = Qafl.type.caption, color = c.textSecondary)
            }
        }
    }
    Column(Modifier.padding(top = m.space10)) {
        if (hasUsername) SheetAction(QaflIcons.Login, stringResource(R.string.copy_username), { onAction(QuickAction.CopyUsername) })
        if (hasPassword) SheetAction(QaflIcons.Copy, stringResource(R.string.copy_password), { onAction(QuickAction.CopyPassword) })
        if (item.hasCode) SheetAction(QaflIcons.Timer, stringResource(R.string.copy_code), { onAction(QuickAction.CopyCode) })
        if (item.host != null) SheetAction(QaflIcons.Open, stringResource(R.string.open_site), { onAction(QuickAction.OpenSite) })
        SheetAction(
            if (item.favorite) QaflIcons.StarFilled else QaflIcons.Star,
            stringResource(if (item.favorite) R.string.unfavorite else R.string.favorite),
            { onAction(QuickAction.Favorite) },
        )
    }
}

enum class QuickAction { CopyUsername, CopyPassword, CopyCode, OpenSite, Favorite }

/** The vault switcher (tap the vault name). */
@Composable
fun VaultSwitcherContent(
    vaults: List<VaultRef>,
    places: Map<String, String>,
    currentUri: String?,
    onPick: (VaultRef) -> Unit,
    onOpenAnother: () -> Unit,
    onCreate: () -> Unit,
) {
    val c = Qafl.colors
    val m = Qafl.metrics
    val rowShape = RoundedCornerShape(m.radiusField)
    SheetTitle(stringResource(R.string.switcher_title))
    Column(Modifier.padding(top = m.space12), verticalArrangement = Arrangement.spacedBy(m.space8)) {
        for (v in vaults) {
            val current = v.uri == currentUri
            Row(
                Modifier
                    .fillMaxWidth()
                    .focusRing(m.radiusField)
                    .clip(rowShape)
                    .background(if (current) c.tint else c.sheet)
                    .border(if (current) m.borderStrong else m.borderThin, if (current) c.accent else c.hairline, rowShape)
                    .selectable(selected = current, role = Role.RadioButton) { onPick(v) }
                    .heightIn(min = m.switcherRowHeight)
                    .padding(horizontal = m.space14),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(m.space12),
            ) {
                SoftIcon(QaflIcons.Vault, if (current) c.accent else c.tint, if (current) c.onAccent else c.tintText)
                Column(Modifier.weight(1f)) {
                    Text(v.name, style = if (current) Qafl.type.actionStrong else Qafl.type.bodyStrong, color = c.text, maxLines = 1)
                    Text(places[v.uri].orEmpty(), style = Qafl.type.caption, color = c.textSecondary, maxLines = 1)
                }
                if (current) QIcon(QaflIcons.Check, c.tintText)
            }
        }
    }
    Column(Modifier.padding(top = m.space8)) {
        SheetAction(QaflIcons.File, stringResource(R.string.open_another_vault), onOpenAnother)
        SheetAction(QaflIcons.Plus, stringResource(R.string.create_vault), onCreate)
    }
}

/** A Wi-Fi item's QR code for guests, in the standard WIFI: format, made on the phone. */
@Composable
fun WifiQrContent(network: String, payload: String) {
    val c = Qafl.colors
    val m = Qafl.metrics
    val matrix = remember(payload) {
        QRCodeWriter().encode(
            payload,
            BarcodeFormat.QR_CODE,
            0,
            0,
            mapOf(EncodeHintType.ERROR_CORRECTION to ErrorCorrectionLevel.M, EncodeHintType.MARGIN to 0),
        )
    }
    val description = stringResource(R.string.wifi_qr_description, network)
    Column(Modifier.fillMaxWidth(), horizontalAlignment = Alignment.CenterHorizontally) {
        Text(stringResource(R.string.wifi_qr_title), style = Qafl.type.sheetTitle, color = c.text, modifier = Modifier.semantics { heading() })
        LtrText(network, Qafl.type.subtitle, c.textSecondary, modifier = Modifier.padding(top = m.space2))
        // Dark modules on white with a quiet zone, in both themes, so any camera reads it.
        Box(
            Modifier
                .padding(top = m.space18)
                .clip(RoundedCornerShape(m.radiusCard))
                .background(c.qrBackground)
                .padding(m.space20)
                .semantics { contentDescription = description },
        ) {
            Canvas(Modifier.size(m.qrSize)) {
                val cell = size.width / matrix.width
                for (y in 0 until matrix.height) {
                    for (x in 0 until matrix.width) {
                        if (matrix.get(x, y)) {
                            drawRect(c.qrModule, Offset(x * cell, y * cell), Size(cell + 0.5f, cell + 0.5f))
                        }
                    }
                }
            }
        }
        Text(
            stringResource(R.string.wifi_qr_hint),
            style = Qafl.type.bodySmall,
            textAlign = TextAlign.Center,
            color = c.textSecondary,
            modifier = Modifier.padding(top = m.space14, start = m.space12, end = m.space12),
        )
    }
}

/**
 * Large type (MOBILE.md §5.3): the whole secret, grouped in fours, with the position of
 * each group's first character under it. Digits and symbols are coloured so look-alikes
 * (O and 0, l and 1) can be told apart.
 */
@OptIn(ExperimentalLayoutApi::class)
@Composable
fun LargeTypeScreen(label: String, value: String, onClose: () -> Unit) {
    val c = Qafl.colors
    val m = Qafl.metrics
    val chars = value.codePoints().toArray().map { String(Character.toChars(it)) }
    Column(
        Modifier
            .fillMaxSize()
            .background(c.card)
            .safeDrawingPadding()
            .verticalScroll(rememberScrollState())
            .padding(horizontal = m.screenHorizontal, vertical = m.screenVertical),
    ) {
        BarRow {
            GhostIconButton(QaflIcons.Close, stringResource(R.string.close), c.text, onClose, size = m.iconBar)
            Text(label, style = Qafl.type.sheetTitle, color = c.text, modifier = Modifier.padding(start = m.space4))
        }
        CompositionLocalProvider(LocalLayoutDirection provides LayoutDirection.Ltr) {
            FlowRow(
                Modifier.fillMaxWidth().padding(top = m.space24),
                horizontalArrangement = Arrangement.spacedBy(m.space14, Alignment.CenterHorizontally),
                verticalArrangement = Arrangement.spacedBy(m.space18),
            ) {
                chars.chunked(4).forEachIndexed { g, group ->
                    Column(horizontalAlignment = Alignment.CenterHorizontally) {
                        Row {
                            for (ch in group) {
                                val color = when {
                                    ch.all { it.isDigit() } -> c.tintText
                                    ch.all { it.isLetter() } -> c.text
                                    else -> c.attentionText
                                }
                                Text(
                                    ch,
                                    style = Qafl.type.secretLarge,
                                    color = color,
                                    modifier = Modifier.width(m.largeTypeCharWidth),
                                    textAlign = TextAlign.Center,
                                )
                            }
                        }
                        Text((g * 4 + 1).toString(), style = Qafl.type.caption, color = c.textSecondary)
                    }
                }
            }
        }
    }
}

/** The test tag of row [index] in group [group] of a Safety list. */
fun safetyRowTag(group: Int, index: Int) = "safety-row-$group-$index"

/** The items behind one Safety check. */
@Composable
fun SafetyListScreen(
    title: String,
    explanation: String,
    groups: List<List<ItemSummary>>,
    onBack: () -> Unit,
    onOpen: (ItemSummary) -> Unit,
    onCopy: (ItemSummary) -> Unit = {},
    onLongPress: (ItemSummary) -> Unit = {},
) {
    val c = Qafl.colors
    val m = Qafl.metrics
    // Lazy: only the rows on screen exist, so a check with hundreds of items opens at
    // once. An item can sit in more than one group, so a key is its group and its id.
    LazyColumn(
        Modifier
            .fillMaxSize()
            .background(c.screen)
            .safeDrawingPadding()
            .testTag(SAFETY_LIST_TAG),
        contentPadding = PaddingValues(horizontal = m.screenHorizontal, vertical = m.screenVertical),
    ) {
        item(key = "bar") {
            BarRow { GhostIconButton(QaflIcons.Back, stringResource(R.string.back), c.text, onBack, size = m.iconBar, directional = true) }
        }
        item(key = "title") {
            Column(Modifier.padding(top = m.space14), verticalArrangement = Arrangement.spacedBy(m.space14)) {
                Text(title, style = Qafl.type.hero, color = c.text, modifier = Modifier.semantics { heading() })
                Text(explanation, style = Qafl.type.subtitle, color = c.textSecondary)
            }
        }
        groups.forEachIndexed { g, group ->
            item(key = "gap$g") { Spacer(Modifier.height(m.space14)) }
            itemsIndexed(group, key = { i, item -> safetyRowKey(g, i, item.id) }) { i, item ->
                app.qafl.ui.components.ItemRow(
                    item = item,
                    onOpen = { onOpen(item) },
                    onLongPress = { onLongPress(item) },
                    onCopy = { onCopy(item) },
                    modifier = Modifier
                        .groupedRow(i == 0, i == group.lastIndex, c.card, c.hairline)
                        .testTag(safetyRowTag(g, i)),
                    showDivider = i > 0,
                )
            }
        }
    }
}

/**
 * The lazy key of a Safety row: unique even when the same item is listed in two groups,
 * or twice in one (a vault with a repeated item id).
 */
fun safetyRowKey(group: Int, index: Int, id: String) = "g$group:$index:$id"

const val SAFETY_LIST_TAG = "safety-list"

/** Licences: Qafl's GPL and the fonts' OFL, read from the bundled files. */
@Composable
fun LicencesScreen(text: String, onBack: () -> Unit) {
    val c = Qafl.colors
    val m = Qafl.metrics
    Column(
        Modifier
            .fillMaxSize()
            .background(c.screen)
            .safeDrawingPadding()
            .padding(horizontal = m.screenHorizontal, vertical = m.screenVertical),
    ) {
        BarRow {
            GhostIconButton(QaflIcons.Back, stringResource(R.string.back), c.text, onBack, size = m.iconBar, directional = true)
            Text(stringResource(R.string.settings_licences), style = Qafl.type.sheetTitle, color = c.text)
        }
        Column(Modifier.verticalScroll(rememberScrollState()).padding(top = m.space8)) {
            Text(
                text,
                style = Qafl.type.caption.copy(textDirection = TextDirection.Ltr, textAlign = TextAlign.Left),
                color = c.text,
            )
        }
    }
}
