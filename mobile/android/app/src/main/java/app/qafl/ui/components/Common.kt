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
import androidx.compose.foundation.selection.selectable
import androidx.compose.foundation.selection.toggleable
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
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.ContentDrawScope
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.graphics.vector.ImageVector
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
    this then FocusRingElement(radius)

private data class FocusRingElement(val radius: Dp) : ModifierNodeElement<FocusRingNode>() {
    override fun create(): FocusRingNode = FocusRingNode(radius)

    override fun update(node: FocusRingNode) {
        if (node.radius != radius) {
            node.radius = radius
            if (node.isAttached) node.invalidateDraw()
        }
    }

    override fun InspectorInfo.inspectableProperties() {
        name = "focusRing"
        properties["radius"] = radius
    }
}

private class FocusRingNode(var radius: Dp) :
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
            val inset = stroke / 2f
            val corner = (radius.toPx() - inset).coerceAtLeast(0f)
            drawRoundRect(
                color = accent,
                topLeft = Offset(inset, inset),
                size = Size((size.width - stroke).coerceAtLeast(0f), (size.height - stroke).coerceAtLeast(0f)),
                cornerRadius = CornerRadius(corner, corner),
                style = Stroke(stroke),
            )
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

/** The solid letter tile (MOBILE.md §3.3): 40 dp with 12 dp corners, or 76 dp with 23. */
@Composable
fun LetterTile(letter: String, hue: Int, modifier: Modifier = Modifier, size: Dp = DefaultQaflMetrics.tileSize) {
    val m = Qafl.metrics
    val colors = tileColors(hue, Qafl.colors.isDark)
    val corner = if (size >= m.tileLargeThreshold) m.radiusTileLarge else m.radiusTile
    val fontSize = with(LocalDensity.current) { (size * if (size >= m.tileLargeThreshold) 0.42f else 0.425f).toSp() }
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
    val m = Qafl.metrics
    val shape = RoundedCornerShape(m.radiusCard)
    Column(
        modifier
            .fillMaxWidth()
            .clip(shape)
            .background(c.card)
            .border(m.borderThin, c.hairline, shape),
        content = content,
    )
}

/** The divider between rows, starting after the tile ([start] from the card edge). */
@Composable
fun RowDivider(start: Dp = DefaultQaflMetrics.rowDividerStart) {
    val c = Qafl.colors
    val m = Qafl.metrics
    Box(
        Modifier
            .fillMaxWidth()
            .padding(start = start)
            .height(m.borderThin)
            .background(c.hairline),
    )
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
    val shape = RoundedCornerShape(m.radiusInput)
    var focused by remember { mutableStateOf(false) }
    Row(
        modifier
            .fillMaxWidth()
            .heightIn(min = height)
            .clip(shape)
            .background(c.card)
            .border(
                width = if (focused) m.focusRingWidth else m.borderThin,
                color = if (focused) c.accent else c.hairline,
                shape = shape,
            )
            .padding(start = m.space16, end = if (value.isNotEmpty()) m.space4 else m.space16),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(m.space10),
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
                    .focusRing(m.radiusIconButton)
                    .clip(RoundedCornerShape(m.radiusIconButton))
                    .clickable(role = Role.Button) { onValueChange("") },
                contentAlignment = Alignment.Center,
            ) {
                QIcon(QaflIcons.Close, c.textSecondary, size = m.iconSmall, description = stringResource(R.string.clear_search))
            }
        }
    }
}

/**
 * A filter or choice chip: 36 dp pill inside a 48 dp touch target; the active one is filled
 * with the text colour. Announces selected/toggleable state to TalkBack.
 */
@Composable
fun QaflChip(
    text: String,
    selected: Boolean,
    role: Role = Role.Tab,
    onClick: () -> Unit,
) {
    val c = Qafl.colors
    val m = Qafl.metrics
    val shape = RoundedCornerShape(m.radiusChip)
    var focused by remember { mutableStateOf(false) }
    val interaction = if (role == Role.Checkbox || role == Role.Switch) {
        Modifier.toggleable(value = selected, role = role, onValueChange = { onClick() })
    } else {
        Modifier.selectable(selected = selected, role = role, onClick = onClick)
    }
    Box(
        Modifier
            .heightIn(min = m.minTouchTarget)
            .onFocusChanged { focused = it.isFocused }
            .then(interaction),
        contentAlignment = Alignment.Center,
    ) {
        Box(
            Modifier
                .heightIn(min = m.chipMinHeight)
                .clip(shape)
                .background(if (selected) c.text else c.card)
                .border(
                    width = if (focused) m.focusRingWidth else m.borderThin,
                    color = when {
                        focused -> c.accent
                        selected -> c.text
                        else -> c.hairline
                    },
                    shape = shape,
                )
                .padding(horizontal = m.chipHorizontalPadding, vertical = m.space6),
            contentAlignment = Alignment.Center,
        ) {
            Text(
                text,
                style = Qafl.type.bodySmallStrong,
                color = if (selected) c.screen else c.text,
                maxLines = 1,
            )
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

/** Primary (accent) or secondary (card) button, 52 dp tall, 16 dp corners. */
@Composable
fun QaflButton(
    text: String,
    onClick: () -> Unit,
    modifier: Modifier = Modifier,
    icon: ImageVector? = null,
    primary: Boolean = true,
    enabled: Boolean = true,
    loading: Boolean = false,
) {
    val c = Qafl.colors
    val m = Qafl.metrics
    val shape = RoundedCornerShape(m.radiusButton)
    val interactive = enabled && !loading
    val disabledVisual = !enabled && !loading
    val containerColor = when {
        disabledVisual -> c.disabledContainer
        primary -> c.accent
        else -> c.card
    }
    val contentColor = when {
        disabledVisual -> c.disabledContent
        primary -> c.onAccent
        else -> c.text
    }
    Row(
        modifier
            .heightIn(min = m.buttonHeight)
            .focusRing(m.radiusButton)
            .clip(shape)
            .background(containerColor)
            .then(if (primary) Modifier else Modifier.border(m.borderThin, c.hairline, shape))
            .clickable(enabled = interactive, role = Role.Button, onClick = onClick)
            .then(if (loading) Modifier.semantics { contentDescription = text } else Modifier)
            .padding(horizontal = m.space14, vertical = m.space8),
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

/** The calm tint note ("Strong and unique…", "Checked on this phone…"). */
@Composable
fun CalmNote(text: String, modifier: Modifier = Modifier, icon: ImageVector = QaflIcons.ShieldOk) {
    val c = Qafl.colors
    val m = Qafl.metrics
    Row(
        modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(m.radiusInput))
            .background(c.tint)
            .padding(horizontal = m.space16, vertical = m.space12),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(m.space10),
    ) {
        QIcon(icon, c.tintText)
        Text(text, style = Qafl.type.bodySmall, color = c.text)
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
