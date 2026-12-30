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
import androidx.compose.foundation.selection.selectable
import androidx.compose.foundation.selection.toggleable
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.CornerSize
import androidx.compose.foundation.shape.CutCornerShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material3.CircularProgressIndicator
import androidx.compose.material3.Icon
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
import androidx.compose.ui.focus.FocusEventModifierNode
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.FocusState
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.focus.onFocusChanged
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.Shape
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.ContentDrawScope
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.drawscope.inset
import androidx.compose.ui.graphics.drawscope.translate
import androidx.compose.ui.graphics.drawOutline
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.layout.Layout
import androidx.compose.ui.node.CompositionLocalConsumerModifierNode
import androidx.compose.ui.node.DrawModifierNode
import androidx.compose.ui.node.ModifierNodeElement
import androidx.compose.ui.node.currentValueOf
import androidx.compose.ui.node.invalidateDraw
import androidx.compose.ui.platform.InspectorInfo
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.res.stringResource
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
import app.qafl.R
import app.qafl.ui.theme.DefaultQaflMetrics
import app.qafl.ui.theme.LocalQaflColors
import app.qafl.ui.theme.LocalQaflMetrics
import app.qafl.ui.theme.Qafl
import app.qafl.ui.theme.tileColors
import app.qafl.ui.theme.trackedFor

/**
 * Draws a 2 dp accent focus ring inside the control's bounds when keyboard-focused
 * (DESIGN.md §4, §22). Must be placed before the focusable/clickable modifier in the chain.
 */
fun Modifier.focusRing(radius: Dp = DefaultQaflMetrics.radiusInput): Modifier =
    this then FocusRingElement(RoundedCornerShape(radius))

/** The same ring around a control whose corners differ (the bolt). */
fun Modifier.focusRing(shape: Shape): Modifier = this then FocusRingElement(shape)

private data class FocusRingElement(val shape: Shape) : ModifierNodeElement<FocusRingNode>() {
    override fun create(): FocusRingNode = FocusRingNode(shape)

    override fun update(node: FocusRingNode) {
        if (node.shape != shape) {
            node.shape = shape
            if (node.isAttached) node.invalidateDraw()
        }
    }

    override fun InspectorInfo.inspectableProperties() {
        name = "focusRing"
        properties["shape"] = shape
    }
}

private class FocusRingNode(var shape: Shape) :
    Modifier.Node(),
    FocusEventModifierNode,
    DrawModifierNode,
    CompositionLocalConsumerModifierNode {
    private var focused = false

    override fun onDetach() {
        focused = false
    }

    override fun onFocusEvent(focusState: FocusState) {
        val now = focusState.isFocused
        if (focused != now) {
            focused = now
            invalidateDraw()
        }
    }

    override fun ContentDrawScope.draw() {
        drawContent()
        if (focused) {
            val accent = currentValueOf(LocalQaflColors).accent
            val stroke = currentValueOf(LocalQaflMetrics).focusRingWidth.toPx()
            inset(stroke / 2f) {
                drawOutline(shape.createOutline(size, layoutDirection, this), accent, style = Stroke(stroke))
            }
        }
    }
}

/** A line icon from [QaflIcons]. Decorative unless [description] is given. */
@Composable
fun QIcon(
    icon: ImageVector,
    tint: Color,
    modifier: Modifier = Modifier,
    size: Dp = DefaultQaflMetrics.icon,
    description: String? = null,
) {
    Icon(icon, contentDescription = description, tint = tint, modifier = modifier.size(size))
}

/** An icon that points along the reading direction (chevrons, arrows): mirrored in Arabic. */
@Composable
fun DirectionalIcon(
    icon: ImageVector,
    tint: Color,
    size: Dp = DefaultQaflMetrics.icon,
    description: String? = null,
) {
    val rtl = LocalLayoutDirection.current == LayoutDirection.Rtl
    Icon(
        icon,
        contentDescription = description,
        tint = tint,
        modifier = Modifier.size(size).then(if (rtl) Modifier.mirror() else Modifier),
    )
}

private fun Modifier.mirror(): Modifier = this.graphicsLayer { scaleX = -1f }

/** The octagon cut from the logo's lattice: the shape of every letter tile (MOBILE.md §3.3). */
val TileShape: Shape = CutCornerShape(percent = 24)

/** The letter tile (MOBILE.md §3.3). */
@Composable
fun LetterTile(letter: String, hue: Int, modifier: Modifier = Modifier, size: Dp = DefaultQaflMetrics.tileSize) {
    val m = Qafl.metrics
    val colors = tileColors(hue, Qafl.colors.isDark)
    val fontSize = with(LocalDensity.current) { (size * if (size >= m.tileLargeThreshold) 0.42f else 0.425f).toSp() }
    Box(
        modifier
            .size(size)
            .clip(TileShape)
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

/**
 * Rows that belong together: one quiet block with round outer corners, cut into segments by thin
 * gaps instead of lines (DESIGN.md §5). Every child is one row; a child that draws nothing (a row
 * hidden by a condition) leaves no gap.
 */
@Composable
fun GroupCard(modifier: Modifier = Modifier, content: @Composable () -> Unit) {
    val m = Qafl.metrics
    val fill = Qafl.colors.card
    var heights by remember { mutableStateOf(emptyList<Int>()) }
    val behind = Modifier.drawBehind {
        val gap = m.rowGap.roundToPx()
        var y = 0f
        heights.forEachIndexed { i, height ->
            val row = rowShape(first = i == 0, last = i == heights.lastIndex)
                .createOutline(Size(size.width, height.toFloat()), layoutDirection, this)
            translate(top = y) { drawOutline(row, fill) }
            y += height + gap
        }
    }
    Layout(content, modifier.fillMaxWidth().then(behind)) { measurables, constraints ->
        val rows = measurables.map { it.measure(constraints.copy(minHeight = 0)) }.filter { it.height > 0 }
        heights = rows.map { it.height }
        val gap = m.rowGap.roundToPx()
        val height = rows.sumOf { it.height } + gap * (rows.size - 1).coerceAtLeast(0)
        layout(constraints.maxWidth, height.coerceAtLeast(constraints.minHeight)) {
            var y = 0
            rows.forEachIndexed { i, row ->
                row.placeWithLayer(0, y) {
                    shape = rowShape(first = i == 0, last = i == rows.lastIndex)
                    clip = true
                }
                y += row.height + gap
            }
        }
    }
}

/** The corners of one row in a group: round at the group's ends, a small cut between rows. */
fun rowShape(first: Boolean, last: Boolean): RoundedCornerShape {
    val m = DefaultQaflMetrics
    val top = if (first) m.radiusCard else m.radiusRow
    val bottom = if (last) m.radiusCard else m.radiusRow
    return RoundedCornerShape(topStart = top, topEnd = top, bottomStart = bottom, bottomEnd = bottom)
}

/** A section label above a card ("Recently used"). */
@Composable
fun SectionLabel(text: String, modifier: Modifier = Modifier) {
    Text(
        text,
        style = Qafl.type.label.trackedFor(text),
        color = Qafl.colors.textSecondary,
        modifier = modifier.padding(horizontal = Qafl.metrics.space4).semantics { heading() },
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
    height: Dp = DefaultQaflMetrics.searchHeight,
    focusRequester: FocusRequester? = null,
) {
    val c = Qafl.colors
    val t = Qafl.type
    val m = Qafl.metrics
    // A pill on the filled field colour (polish guide A6); the accent ring shows focus.
    val shape = RoundedCornerShape(percent = 50)
    var focused by remember { mutableStateOf(false) }
    Row(
        modifier
            .fillMaxWidth()
            .heightIn(min = height)
            .clip(shape)
            .background(c.field)
            .then(if (focused) Modifier.border(m.focusRingWidth, c.accent, shape) else Modifier)
            .padding(start = m.space18, end = if (value.isNotEmpty()) m.space4 else m.space18),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(m.space12),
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
                    .onFocusChanged { focused = it.isFocused || it.hasFocus }
                    .semantics { contentDescription = placeholder }
                    .then(if (focusRequester != null) Modifier.focusRequester(focusRequester) else Modifier),
            )
        }
        if (value.isNotEmpty()) {
            Box(
                Modifier
                    .size(m.minTouchTarget)
                    .focusRing(m.minTouchTarget / 2)
                    .clip(RoundedCornerShape(percent = 50))
                    .clickable(role = Role.Button) { onValueChange("") },
                contentAlignment = Alignment.Center,
            ) {
                QIcon(QaflIcons.Close, c.textSecondary, size = m.iconSmall, description = stringResource(R.string.clear_search))
            }
        }
    }
}

/**
 * A choice chip: a 40 dp pill inside a 48 dp touch target. The one that is on has a tick and the
 * tint, so it reads without its colour. Announces its state to TalkBack.
 */
@Composable
fun QaflChip(
    text: String,
    selected: Boolean,
    role: Role = Role.Tab,
    /** On a card, where the usual fill would not show. */
    onField: Boolean = false,
    onClick: () -> Unit,
) {
    val c = Qafl.colors
    val m = Qafl.metrics
    val interaction = if (role == Role.Checkbox || role == Role.Switch) {
        Modifier.toggleable(value = selected, role = role, onValueChange = { onClick() })
    } else {
        Modifier.selectable(selected = selected, role = role, onClick = onClick)
    }
    Box(
        Modifier.heightIn(min = m.minTouchTarget).focusRing(CircleShape).clip(CircleShape).then(interaction),
        contentAlignment = Alignment.Center,
    ) {
        Row(
            Modifier
                .heightIn(min = m.chipMinHeight)
                .clip(CircleShape)
                .background(if (selected) c.tint else if (onField) c.field else c.card)
                .padding(horizontal = m.chipHorizontalPadding, vertical = m.space6),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(m.space6),
        ) {
            if (selected) QIcon(QaflIcons.Check, c.tintText, size = m.space16)
            Text(text, style = Qafl.type.bodySmallStrong, color = if (selected) c.tintText else c.text)
        }
    }
}

/** A 44 dp square button inside a 48 dp touch target with a hairline border (lock and scan). */
@Composable
fun SquareIconButton(icon: ImageVector, description: String, onClick: () -> Unit, modifier: Modifier = Modifier) {
    val c = Qafl.colors
    val m = Qafl.metrics
    val shape = RoundedCornerShape(m.radiusSquareButton)
    var focused by remember { mutableStateOf(false) }
    Box(
        modifier
            .size(m.minTouchTarget)
            .onFocusChanged { focused = it.isFocused }
            .clickable(role = Role.Button, onClickLabel = description, onClick = onClick)
            .semantics { contentDescription = description },
        contentAlignment = Alignment.Center,
    ) {
        Box(
            Modifier
                .size(m.squareButtonInner)
                .clip(shape)
                .background(c.card)
                .border(
                    width = if (focused) m.focusRingWidth else m.borderThin,
                    color = if (focused) c.accent else c.hairline,
                    shape = shape,
                ),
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
    size: Dp = DefaultQaflMetrics.icon,
    directional: Boolean = false,
) {
    val m = Qafl.metrics
    Box(
        modifier
            .size(m.minTouchTarget)
            .focusRing(m.radiusIconButton)
            .clip(RoundedCornerShape(m.radiusIconButton))
            .clickable(role = Role.Button, onClickLabel = description, onClick = onClick)
            .semantics { contentDescription = description },
        contentAlignment = Alignment.Center,
    ) {
        if (directional) DirectionalIcon(icon, tint, size) else QIcon(icon, tint, size = size)
    }
}

/** A round button of a header. */
@Composable
fun HeaderButton(
    icon: ImageVector,
    description: String,
    onClick: () -> Unit,
    modifier: Modifier = Modifier,
    tint: Color = Qafl.colors.text,
    directional: Boolean = false,
) {
    val m = Qafl.metrics
    Box(
        modifier
            .size(m.minTouchTarget)
            .focusRing(CircleShape)
            .clip(CircleShape)
            .clickable(role = Role.Button, onClickLabel = description, onClick = onClick)
            .semantics { contentDescription = description },
        contentAlignment = Alignment.Center,
    ) {
        if (directional) DirectionalIcon(icon, tint, m.iconNav) else QIcon(icon, tint, size = m.iconNav)
    }
}

/** The bolt: nearly square where it starts, round where it ends. The one main button of a screen has it. */
@Composable
fun boltShape(start: Dp = Qafl.metrics.radiusBolt): Shape {
    val lead = CornerSize(start)
    val end = CornerSize(percent = 50)
    return RoundedCornerShape(topStart = lead, topEnd = end, bottomEnd = end, bottomStart = lead)
}

/** A button inside a row or a note: the bolt in small, or a quiet one. */
@Composable
fun SmallButton(text: String, onClick: () -> Unit, modifier: Modifier = Modifier, primary: Boolean = false, onNote: Boolean = false) {
    val c = Qafl.colors
    val m = Qafl.metrics
    val shape = if (primary) boltShape() else RoundedCornerShape(m.radiusSquareButton)
    Box(
        modifier.heightIn(min = m.minTouchTarget).focusRing(shape).clip(shape).clickable(role = Role.Button, onClick = onClick),
        contentAlignment = Alignment.Center,
    ) {
        Text(
            text,
            style = Qafl.type.bodySmallStrong,
            color = if (primary) c.onAccent else c.text,
            modifier = Modifier
                .clip(shape)
                .background(if (primary) c.accent else if (onNote) c.card else c.field)
                .heightIn(min = m.chipMinHeight)
                .padding(horizontal = m.space16, vertical = m.space10),
        )
    }
}

/** The main button (accent, shaped like the bolt) or a quiet one (a filled field colour), 54 dp tall. [onDoor]: on the deep green door. [danger]: what it does cannot be undone. */
@Composable
fun QaflButton(
    text: String,
    onClick: () -> Unit,
    modifier: Modifier = Modifier,
    icon: ImageVector? = null,
    primary: Boolean = true,
    enabled: Boolean = true,
    loading: Boolean = false,
    onDoor: Boolean = false,
    danger: Boolean = false,
) {
    val c = Qafl.colors
    val door = Qafl.door
    val m = Qafl.metrics
    val shape = if (primary) boltShape() else RoundedCornerShape(m.radiusButton)
    val interactive = enabled && !loading
    val disabledVisual = !enabled && !loading
    val containerColor = when {
        disabledVisual -> if (onDoor) door.raised else c.disabledContainer
        onDoor -> if (primary) door.bolt else door.raised
        primary -> if (danger) c.danger else c.accent
        else -> c.field
    }
    val contentColor = when {
        disabledVisual -> if (onDoor) door.soft else c.disabledContent
        onDoor -> if (primary) door.onBolt else door.text
        primary -> if (danger) c.onDanger else c.onAccent
        else -> c.text
    }
    Row(
        modifier
            .heightIn(min = m.buttonHeight)
            .focusRing(shape)
            .clip(shape)
            .background(containerColor)
            .clickable(enabled = interactive, role = Role.Button, onClick = onClick)
            .then(if (loading) Modifier.semantics { contentDescription = text } else Modifier)
            .padding(horizontal = m.space24, vertical = m.space8),
        horizontalArrangement = Arrangement.Center,
        verticalAlignment = Alignment.CenterVertically,
    ) {
        if (loading) {
            CircularProgressIndicator(
                color = contentColor,
                strokeWidth = m.progressStroke,
                modifier = Modifier.size(m.iconNav),
            )
        } else {
            if (icon != null) {
                QIcon(icon, contentColor, size = m.iconButton)
                Spacer(Modifier.width(m.space8))
            }
            Text(
                text,
                style = if (primary) Qafl.type.actionStrong else Qafl.type.bodyStrong,
                color = contentColor,
                textAlign = TextAlign.Center,
            )
        }
    }
}

/** A countdown ring; [label] in the middle (seconds left). Moves because it carries information. */
@Composable
fun CountdownRing(
    fraction: Float,
    color: Color,
    modifier: Modifier = Modifier,
    size: Dp = DefaultQaflMetrics.countdownRing,
    stroke: Dp = DefaultQaflMetrics.ringStroke,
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
                val arcSize = Size(diameter, diameter)
                drawArc(c.hairline, 0f, 360f, false, topLeft, arcSize, style = Stroke(w))
                drawArc(color, -90f, 360f * fraction.coerceIn(0f, 1f), false, topLeft, arcSize, style = Stroke(w, cap = StrokeCap.Round))
            },
        contentAlignment = Alignment.Center,
    ) {
        if (label != null) {
            Text(
                label,
                style = Qafl.type.micro,
                color = c.text,
            )
        }
    }
}

/** A row that can be tapped and long-pressed, at least 48 dp tall, with a keyboard focus ring. */
@OptIn(ExperimentalFoundationApi::class)
fun Modifier.tapRow(onClick: () -> Unit, onLongClick: (() -> Unit)? = null, label: String? = null): Modifier =
    this
        .defaultMinSize(minHeight = DefaultQaflMetrics.minTouchTarget)
        .focusRing(DefaultQaflMetrics.radiusIconButton)
        .combinedClickable(onClickLabel = label, onLongClick = onLongClick, onClick = onClick)

/** A top bar row, 48 dp minimum height. */
@Composable
fun BarRow(modifier: Modifier = Modifier, content: @Composable RowScope.() -> Unit) {
    Row(
        modifier.fillMaxWidth().heightIn(min = Qafl.metrics.minTouchTarget),
        verticalAlignment = Alignment.CenterVertically,
        content = content,
    )
}

/** Small pill counter used on Safety. */
@Composable
fun CountPill(text: String, background: Color, color: Color) {
    val m = Qafl.metrics
    Box(
        Modifier
            .defaultMinSize(minWidth = m.countPillMinWidth, minHeight = m.countPillMinHeight)
            .clip(RoundedCornerShape(m.radiusCountPill))
            .background(background)
            .padding(horizontal = m.space10),
        contentAlignment = Alignment.Center,
    ) {
        Text(text, style = Qafl.type.label, color = color)
    }
}
