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

import androidx.compose.foundation.ExperimentalFoundationApi
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.combinedClickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.RowScope
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.defaultMinSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material3.Icon
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.TextStyle
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.input.ImeAction
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextDirection
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.LayoutDirection
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import app.qafl.ui.theme.Qafl
import app.qafl.ui.theme.tileColors

/** A line icon from [QaflIcons]. Decorative unless [description] is given. */
@Composable
fun QIcon(icon: ImageVector, tint: Color, modifier: Modifier = Modifier, size: Dp = 20.dp, description: String? = null) {
    Icon(icon, contentDescription = description, tint = tint, modifier = modifier.size(size))
}

/** An icon that points along the reading direction (chevrons, arrows): mirrored in Arabic. */
@Composable
fun DirectionalIcon(icon: ImageVector, tint: Color, size: Dp = 20.dp, description: String? = null) {
    val rtl = LocalLayoutDirection.current == LayoutDirection.Rtl
    Icon(
        icon,
        contentDescription = description,
        tint = tint,
        modifier = Modifier.size(size).then(if (rtl) Modifier.mirror() else Modifier),
    )
}

private fun Modifier.mirror(): Modifier = this.graphicsLayer { scaleX = -1f }

/** The solid letter tile (MOBILE.md §3.3): 40 dp with 12 dp corners, or 76 dp with 23. */
@Composable
fun LetterTile(letter: String, hue: Int, modifier: Modifier = Modifier, size: Dp = 40.dp) {
    val colors = tileColors(hue, Qafl.colors.isDark)
    val corner = if (size >= 70.dp) 23.dp else 12.dp
    val fontSize = with(LocalDensity.current) { (size * if (size >= 70.dp) 0.42f else 0.425f).toSp() }
    Box(
        modifier
            .size(size)
            .clip(RoundedCornerShape(corner))
            .background(colors.background)
            .clearAndSetSemantics { },
        contentAlignment = Alignment.Center,
    ) {
        Text(
            letter,
            color = colors.letter,
            fontSize = fontSize,
            lineHeight = fontSize,
            fontWeight = FontWeight.SemiBold,
            fontFamily = Qafl.type.body.fontFamily,
        )
    }
}

/** A grouped card: card colour, hairline border, 20 dp corners, no shadow. */
@Composable
fun GroupCard(modifier: Modifier = Modifier, content: @Composable ColumnScope.() -> Unit) {
    val c = Qafl.colors
    Column(
        modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(20.dp))
            .background(c.card)
            .border(1.dp, c.hairline, RoundedCornerShape(20.dp)),
        content = content,
    )
}

/** The divider between rows, starting after the tile ([start] from the card edge). */
@Composable
fun RowDivider(start: Dp = 66.dp) {
    val c = Qafl.colors
    Box(
        Modifier
            .fillMaxWidth()
            .padding(start = start)
            .height(1.dp)
            .background(c.hairline),
    )
}

/** A section label above a card ("Recently used"). */
@Composable
fun SectionLabel(text: String, modifier: Modifier = Modifier) {
    Text(
        text,
        style = Qafl.type.label,
        color = Qafl.colors.textSecondary,
        modifier = modifier.padding(horizontal = 4.dp).semantics { heading() },
    )
}

/** Text that stays left to right inside an Arabic layout (emails, usernames, codes, URLs). */
@Composable
fun LtrText(
    text: String,
    style: TextStyle,
    color: Color,
    modifier: Modifier = Modifier,
    maxLines: Int = 1,
) {
    val rtl = LocalLayoutDirection.current == LayoutDirection.Rtl
    Text(
        text,
        style = style.copy(textDirection = TextDirection.Ltr, textAlign = if (rtl) TextAlign.Right else TextAlign.Left),
        color = color,
        maxLines = maxLines,
        overflow = TextOverflow.Ellipsis,
        modifier = modifier,
    )
}

/** The 52 dp search field (48 dp on Codes). */
@Composable
fun SearchField(
    value: String,
    onValueChange: (String) -> Unit,
    placeholder: String,
    modifier: Modifier = Modifier,
    height: Dp = 52.dp,
    focusRequester: FocusRequester? = null,
) {
    val c = Qafl.colors
    val t = Qafl.type
    Row(
        modifier
            .fillMaxWidth()
            .heightIn(min = height)
            .clip(RoundedCornerShape(16.dp))
            .background(c.card)
            .border(1.dp, c.hairline, RoundedCornerShape(16.dp))
            .padding(horizontal = 16.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(10.dp),
    ) {
        QIcon(QaflIcons.Search, c.textSecondary)
        Box(Modifier.weight(1f), contentAlignment = Alignment.CenterStart) {
            if (value.isEmpty()) {
                Text(placeholder, style = t.body, color = c.textSecondary, maxLines = 1, overflow = TextOverflow.Ellipsis)
            }
            BasicTextField(
                value = value,
                onValueChange = onValueChange,
                singleLine = true,
                textStyle = t.body.copy(color = c.text),
                cursorBrush = SolidColor(c.accent),
                keyboardOptions = KeyboardOptions(imeAction = ImeAction.Search),
                modifier = Modifier
                    .fillMaxWidth()
                    .semantics { contentDescription = placeholder }
                    .then(if (focusRequester != null) Modifier.focusRequester(focusRequester) else Modifier),
            )
        }
        if (value.isNotEmpty()) {
            Box(
                Modifier
                    .size(40.dp)
                    .clip(RoundedCornerShape(12.dp))
                    .clickable(role = Role.Button) { onValueChange("") },
                contentAlignment = Alignment.Center,
            ) {
                QIcon(QaflIcons.Close, c.textSecondary, size = 18.dp, description = androidx.compose.ui.res.stringResource(app.qafl.R.string.clear_search))
            }
        }
    }
}

/** A filter chip: 36 dp, 18 dp corners; the active one is filled with the text colour. */
@Composable
fun QaflChip(text: String, selected: Boolean, onClick: () -> Unit) {
    val c = Qafl.colors
    Box(
        Modifier
            .heightIn(min = 36.dp)
            .clip(RoundedCornerShape(18.dp))
            .background(if (selected) c.text else c.card)
            .border(1.dp, if (selected) c.text else c.hairline, RoundedCornerShape(18.dp))
            .clickable(role = Role.Tab, onClick = onClick)
            .padding(horizontal = 15.dp, vertical = 6.dp),
        contentAlignment = Alignment.Center,
    ) {
        Text(
            text,
            style = Qafl.type.caption.copy(fontSize = 14.sp, fontWeight = FontWeight.Medium),
            color = if (selected) c.screen else c.text,
            maxLines = 1,
        )
    }
}

/** A 44 dp square button with a hairline border (the lock and scan buttons). */
@Composable
fun SquareIconButton(icon: ImageVector, description: String, onClick: () -> Unit, modifier: Modifier = Modifier) {
    val c = Qafl.colors
    Box(
        modifier
            .size(48.dp)
            .clickable(role = Role.Button, onClickLabel = description, onClick = onClick)
            .semantics { contentDescription = description },
        contentAlignment = Alignment.Center,
    ) {
        Box(
            Modifier
                .size(44.dp)
                .clip(RoundedCornerShape(14.dp))
                .background(c.card)
                .border(1.dp, c.hairline, RoundedCornerShape(14.dp)),
            contentAlignment = Alignment.Center,
        ) {
            QIcon(icon, c.text)
        }
    }
}

/** A 48 dp icon button with no frame (copy, eye, back). */
@Composable
fun GhostIconButton(
    icon: ImageVector,
    description: String,
    tint: Color,
    onClick: () -> Unit,
    modifier: Modifier = Modifier,
    size: Dp = 20.dp,
    directional: Boolean = false,
) {
    Box(
        modifier
            .size(48.dp)
            .clip(RoundedCornerShape(12.dp))
            .clickable(role = Role.Button, onClickLabel = description, onClick = onClick)
            .semantics { contentDescription = description },
        contentAlignment = Alignment.Center,
    ) {
        if (directional) DirectionalIcon(icon, tint, size) else QIcon(icon, tint, size = size)
    }
}

/** Primary (accent) or secondary (card) button, 52 dp tall, 16 dp corners. */
@Composable
fun QaflButton(
    text: String,
    onClick: () -> Unit,
    modifier: Modifier = Modifier,
    icon: ImageVector? = null,
    primary: Boolean = true,
    enabled: Boolean = true,
) {
    val c = Qafl.colors
    Row(
        modifier
            .heightIn(min = 52.dp)
            .clip(RoundedCornerShape(16.dp))
            .background(if (primary) c.accent else c.card)
            .then(if (primary) Modifier else Modifier.border(1.dp, c.hairline, RoundedCornerShape(16.dp)))
            .clickable(enabled = enabled, role = Role.Button, onClick = onClick)
            .padding(horizontal = 14.dp, vertical = 8.dp),
        horizontalArrangement = Arrangement.Center,
        verticalAlignment = Alignment.CenterVertically,
    ) {
        if (icon != null) {
            QIcon(icon, if (primary) c.onAccent else c.text, size = 19.dp)
            Spacer(Modifier.width(8.dp))
        }
        Text(
            text,
            style = Qafl.type.bodyStrong.copy(fontWeight = if (primary) FontWeight.SemiBold else FontWeight.Medium),
            color = if (primary) c.onAccent else c.text,
            textAlign = TextAlign.Center,
        )
    }
}

/** A countdown ring; [label] in the middle (seconds left). Moves because it carries information. */
@Composable
fun CountdownRing(
    fraction: Float,
    color: Color,
    modifier: Modifier = Modifier,
    size: Dp = 34.dp,
    stroke: Dp = 2.5.dp,
    label: String? = null,
) {
    val c = Qafl.colors
    Box(
        modifier
            .size(size)
            .drawBehind {
                val w = stroke.toPx()
                val inset = w / 2
                val diameter = this.size.minDimension - 2 * inset
                val topLeft = Offset(inset, inset)
                val arcSize = androidx.compose.ui.geometry.Size(diameter, diameter)
                drawArc(c.hairline, 0f, 360f, false, topLeft, arcSize, style = Stroke(w))
                drawArc(color, -90f, 360f * fraction.coerceIn(0f, 1f), false, topLeft, arcSize, style = Stroke(w, cap = StrokeCap.Round))
            },
        contentAlignment = Alignment.Center,
    ) {
        if (label != null) {
            Text(
                label,
                style = Qafl.type.tab.copy(fontSize = 11.sp, lineHeight = 11.sp, fontWeight = FontWeight.SemiBold),
                color = c.text,
            )
        }
    }
}

/** The calm tint note ("Strong and unique…", "Checked on this phone…"). */
@Composable
fun CalmNote(text: String, modifier: Modifier = Modifier, icon: ImageVector = QaflIcons.ShieldOk) {
    val c = Qafl.colors
    Row(
        modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(16.dp))
            .background(c.tint)
            .padding(horizontal = 16.dp, vertical = 12.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(10.dp),
    ) {
        QIcon(icon, c.tintText)
        Text(text, style = Qafl.type.caption.copy(fontSize = 14.sp, lineHeight = 20.sp), color = c.text)
    }
}

/** A row that can be tapped and long-pressed, at least 48 dp tall. */
@OptIn(ExperimentalFoundationApi::class)
fun Modifier.tapRow(onClick: () -> Unit, onLongClick: (() -> Unit)? = null, label: String? = null): Modifier =
    this
        .defaultMinSize(minHeight = 48.dp)
        .combinedClickable(onClickLabel = label, onLongClick = onLongClick, onClick = onClick)

/** A top bar row, 44 dp content height. */
@Composable
fun BarRow(modifier: Modifier = Modifier, content: @Composable RowScope.() -> Unit) {
    Row(
        modifier.fillMaxWidth().heightIn(min = 48.dp),
        verticalAlignment = Alignment.CenterVertically,
        content = content,
    )
}

/** Small pill counter used on Safety. */
@Composable
fun CountPill(text: String, background: Color, color: Color) {
    Box(
        Modifier
            .defaultMinSize(minWidth = 28.dp, minHeight = 26.dp)
            .clip(RoundedCornerShape(13.dp))
            .background(background)
            .padding(horizontal = 9.dp),
        contentAlignment = Alignment.Center,
    ) {
        Text(text, style = Qafl.type.label, color = color)
    }
}
