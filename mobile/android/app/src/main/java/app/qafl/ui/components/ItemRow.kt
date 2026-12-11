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

package app.qafl.ui.components

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.dp
import app.qafl.R
import app.qafl.core.ItemSummary
import app.qafl.ui.theme.Qafl

/**
 * One row of a grouped card drawn as its own lazy item: the card's border and corners
 * appear only on the first and last rows, so a long list scrolls as one card.
 */
fun Modifier.groupedRow(first: Boolean, last: Boolean, card: Color, line: Color): Modifier {
    val r = 20.dp
    return this
        .clip(
            RoundedCornerShape(
                topStart = if (first) r else 0.dp,
                topEnd = if (first) r else 0.dp,
                bottomStart = if (last) r else 0.dp,
                bottomEnd = if (last) r else 0.dp,
            ),
        )
        .background(card)
        .drawBehind {
            val stroke = 1.dp.toPx()
            val radius = r.toPx()
            val top = if (first) stroke / 2 else -radius * 2
            val bottom = if (last) size.height - stroke / 2 else size.height + radius * 2
            drawRoundRect(
                color = line,
                topLeft = Offset(stroke / 2, top),
                size = Size(size.width - stroke, bottom - top),
                cornerRadius = CornerRadius(radius),
                style = Stroke(stroke),
            )
        }
}

/** The label for an item's copy button: "Copy password", "Copy card number", … */
@Composable
fun copyLabel(copyKey: String): String = when (copyKey) {
    "Password" -> stringResource(R.string.copy_password)
    "UserName" -> stringResource(R.string.copy_username)
    "Notes" -> stringResource(R.string.copy_note)
    else -> stringResource(R.string.copy_field, fieldLabel(copyKey))
}

/** A row of the Vault lists (MOBILE.md §5.2): tile, title, subtitle and a copy button. */
@Composable
fun ItemRow(
    item: ItemSummary,
    onOpen: () -> Unit,
    onLongPress: () -> Unit,
    onCopy: () -> Unit,
    modifier: Modifier = Modifier,
    showDivider: Boolean = false,
) {
    val c = Qafl.colors
    val t = Qafl.type
    Column(modifier) {
        if (showDivider) RowDivider()
        Row(
            Modifier
                .fillMaxWidth()
                .tapRow(onClick = onOpen, onLongClick = onLongPress, label = stringResource(R.string.open_item))
                .heightIn(min = 64.dp)
                .padding(start = 14.dp, end = 6.dp, top = 6.dp, bottom = 6.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(12.dp),
        ) {
            LetterTile(item.tileLetter, item.tileHue.toInt())
            Column(Modifier.weight(1f)) {
                Text(item.title.ifBlank { stringResource(R.string.untitled) }, style = t.bodyStrong, color = c.text, maxLines = 1, overflow = TextOverflow.Ellipsis)
                if (item.subtitle.isNotEmpty()) {
                    if (item.subtitleIsLtr) {
                        LtrText(item.subtitle, t.caption, c.textSecondary)
                    } else {
                        Text(item.subtitle, style = t.caption, color = c.textSecondary, maxLines = 1, overflow = TextOverflow.Ellipsis)
                    }
                }
            }
            GhostIconButton(QaflIcons.Copy, copyLabel(item.copyKey), c.tintText, onCopy)
        }
    }
}

/** An empty "nothing here" panel on the faded lattice (MOBILE.md §3.3). */
@Composable
fun EmptyState(title: String, body: String?, modifier: Modifier = Modifier) {
    val c = Qafl.colors
    Box(
        modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(20.dp))
            .lattice(c.lattice)
            .padding(horizontal = 24.dp, vertical = 40.dp),
        contentAlignment = Alignment.Center,
    ) {
        Column(horizontalAlignment = Alignment.CenterHorizontally, verticalArrangement = Arrangement.spacedBy(6.dp)) {
            Text(title, style = Qafl.type.bodyStrong, color = c.text)
            if (body != null) {
                Text(body, style = Qafl.type.caption.copy(textAlign = androidx.compose.ui.text.style.TextAlign.Center), color = c.textSecondary)
            }
        }
    }
}
