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
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.IntrinsicSize
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.RowScope
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.selection.selectable
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import app.qafl.ui.theme.Qafl

/**
 * One line of a [GroupCard]: an icon (or [lead]), a title with a quiet detail under it, and what
 * stands at the end. With [onClick] the whole line is the button; [opens] adds the arrow of a page.
 */
@Composable
fun LineRow(
    title: String,
    modifier: Modifier = Modifier,
    detail: String? = null,
    icon: ImageVector? = null,
    danger: Boolean = false,
    opens: Boolean = false,
    enabled: Boolean = true,
    role: Role = Role.Button,
    onClick: (() -> Unit)? = null,
    lead: (@Composable () -> Unit)? = null,
    end: (@Composable RowScope.() -> Unit)? = null,
) {
    val c = Qafl.colors
    val m = Qafl.metrics
    val ink = if (danger) c.danger else c.text
    Row(
        modifier
            .fillMaxWidth()
            .then(
                if (onClick != null) {
                    Modifier.focusRing(m.radiusRow).clickable(enabled = enabled, role = role, onClick = onClick)
                } else {
                    Modifier
                },
            )
            .heightIn(min = m.lineHeight)
            .padding(horizontal = m.space18, vertical = m.space10),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(m.space16),
    ) {
        if (lead != null) lead()
        if (icon != null) QIcon(icon, if (danger) c.danger else c.tintText, size = m.iconNav)
        Column(Modifier.weight(1f)) {
            Text(title, style = Qafl.type.bodyStrong, color = ink)
            if (!detail.isNullOrEmpty()) Text(detail, style = Qafl.type.caption, color = c.textSecondary)
        }
        if (end != null) end()
        if (opens) DirectionalIcon(QaflIcons.Chevron, c.textSecondary, size = m.iconSmall)
    }
}

/** A whole row as one choice of a list. */
fun Modifier.selectableRow(selected: Boolean, onClick: () -> Unit): Modifier =
    this.selectable(selected = selected, role = Role.RadioButton, onClick = onClick)

/** A choice of a list where one is on. */
@Composable
fun ChoiceRow(title: String, selected: Boolean, modifier: Modifier = Modifier, detail: String? = null, icon: ImageVector? = null, onClick: () -> Unit) {
    LineRow(
        title,
        modifier.focusRing(Qafl.metrics.radiusRow).selectableRow(selected, onClick),
        detail = detail,
        icon = icon,
        end = { ChoiceMark(selected) },
    )
}

/** The round mark of a choice: a tick on the accent when it is on. */
@Composable
fun ChoiceMark(selected: Boolean) {
    val c = Qafl.colors
    val m = Qafl.metrics
    Box(
        Modifier
            .size(m.iconBar)
            .clip(CircleShape)
            .background(if (selected) c.accent else Color.Transparent)
            .border(m.borderStrong, if (selected) c.accent else c.inputBorder, CircleShape),
        contentAlignment = Alignment.Center,
    ) {
        if (selected) QIcon(QaflIcons.Check, c.onAccent, size = m.space16)
    }
}

/** On or off. Only the drawing: the row it stands in is the control. */
@Composable
fun SwitchMark(checked: Boolean, enabled: Boolean = true) {
    val c = Qafl.colors
    val m = Qafl.metrics
    val track = when {
        !enabled -> c.disabledContainer
        checked -> c.accent
        else -> c.inputBorder
    }
    Box(
        Modifier.width(m.switchWidth).clip(CircleShape).background(track).padding(m.space4),
        contentAlignment = if (checked) Alignment.CenterEnd else Alignment.CenterStart,
    ) {
        Box(Modifier.size(m.iconBar).clip(CircleShape).background(if (!enabled) c.disabledContent else if (checked) c.onAccent else c.screen))
    }
}

/** Two or three choices beside each other in one track, or one under the other when the text is large. */
@Composable
fun Segments(options: List<String>, selected: Int, onSelect: (Int) -> Unit, modifier: Modifier = Modifier) {
    val c = Qafl.colors
    val m = Qafl.metrics
    val shape = RoundedCornerShape(m.radiusIconButton)
    val choice: @Composable (Int, Modifier) -> Unit = { i, place ->
        val on = i == selected
        Box(
            place
                .focusRing(shape)
                .clip(shape)
                .background(if (on) c.card else Color.Transparent)
                .selectable(selected = on, role = Role.RadioButton, onClick = { onSelect(i) })
                .heightIn(min = m.minTouchTarget)
                .padding(horizontal = m.space8, vertical = m.space6),
            contentAlignment = Alignment.Center,
        ) { Text(options[i], style = Qafl.type.bodySmallStrong, color = if (on) c.text else c.textSecondary, textAlign = TextAlign.Center) }
    }
    val track = modifier.fillMaxWidth().clip(RoundedCornerShape(m.radiusButton)).background(c.field).padding(m.space4)
    if (LocalDensity.current.fontScale >= STACK_FONT) {
        Column(track) { for (i in options.indices) choice(i, Modifier.fillMaxWidth()) }
    } else {
        Row(track, horizontalArrangement = Arrangement.spacedBy(m.space2)) { for (i in options.indices) choice(i, Modifier.weight(1f)) }
    }
}

/** The words at the top of a sheet: what it is, and one plain sentence when the name alone doesn't say it. */
@Composable
fun SheetTitle(title: String, body: String? = null, modifier: Modifier = Modifier) {
    val c = Qafl.colors
    val m = Qafl.metrics
    Column(modifier.fillMaxWidth().padding(start = m.space6, end = m.space6, bottom = m.space12), verticalArrangement = Arrangement.spacedBy(m.space4)) {
        Text(title, style = Qafl.type.screenTitle, color = c.text, modifier = Modifier.semantics { heading() })
        if (body != null) Text(body, style = Qafl.type.subtitle, color = c.textSecondary)
    }
}

/** What a sheet can do: the bolt first, words for the other way out. They stand under each other when the text is large. */
@Composable
fun SheetButtons(
    main: String,
    onMain: () -> Unit,
    modifier: Modifier = Modifier,
    other: String? = null,
    onOther: () -> Unit = {},
    danger: Boolean = false,
    enabled: Boolean = true,
    loading: Boolean = false,
    icon: ImageVector? = null,
) {
    val m = Qafl.metrics
    if (LocalDensity.current.fontScale >= STACK_FONT) {
        Column(modifier.fillMaxWidth().padding(top = m.space16), verticalArrangement = Arrangement.spacedBy(m.space8)) {
            QaflButton(main, onMain, Modifier.fillMaxWidth(), icon = icon, enabled = enabled, loading = loading, danger = danger)
            if (other != null) TextAction(other, onOther, Modifier.fillMaxWidth())
        }
    } else {
        Row(
            modifier.fillMaxWidth().padding(top = m.space16),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(m.space8),
        ) {
            QaflButton(main, onMain, Modifier.weight(1f), icon = icon, enabled = enabled, loading = loading, danger = danger)
            if (other != null) TextAction(other, onOther)
        }
    }
}

/** Words that can be pressed, for the way out that is not the main one. */
@Composable
fun TextAction(text: String, onClick: () -> Unit, modifier: Modifier = Modifier, danger: Boolean = false) {
    val c = Qafl.colors
    val m = Qafl.metrics
    Box(
        modifier
            .focusRing(m.radiusInput)
            .clip(RoundedCornerShape(m.radiusInput))
            .clickable(role = Role.Button, onClick = onClick)
            .heightIn(min = m.minTouchTarget)
            .padding(horizontal = m.space16, vertical = m.space8),
        contentAlignment = Alignment.Center,
    ) {
        Text(text, style = Qafl.type.bodyStrong, color = if (danger) c.danger else c.tintText, textAlign = TextAlign.Center)
    }
}

/** One of the big choices of a sheet: an icon over a word, two beside each other. */
@Composable
fun ChoiceTile(
    icon: ImageVector,
    label: String,
    modifier: Modifier = Modifier,
    detail: String? = null,
    selected: Boolean? = null,
    /** The icon stands before the word instead of over it, as it always does when the text is large. */
    compact: Boolean = false,
    onClick: () -> Unit,
) {
    val c = Qafl.colors
    val m = Qafl.metrics
    val on = selected == true
    val beside = compact || LocalDensity.current.fontScale >= STACK_FONT
    val press = if (selected != null) {
        Modifier.selectable(selected = selected, role = Role.RadioButton, onClick = onClick)
    } else {
        Modifier.clickable(role = Role.Button, onClick = onClick)
    }
    Column(
        modifier
            .focusRing(m.radiusDock)
            .clip(RoundedCornerShape(m.radiusDock))
            .background(if (on) c.tint else c.card)
            .then(press)
            .padding(m.space16),
        verticalArrangement = Arrangement.spacedBy(m.space10, Alignment.CenterVertically),
    ) {
        if (!beside) QIcon(icon, c.tintText, size = m.iconNav)
        Row(horizontalArrangement = Arrangement.spacedBy(m.space8), verticalAlignment = Alignment.CenterVertically) {
            if (beside) QIcon(icon, c.tintText, modifier = Modifier.padding(end = m.space4), size = m.iconNav)
            Text(
                label,
                style = Qafl.type.bodyStrong,
                color = if (on) c.tintText else c.text,
                overflow = TextOverflow.Ellipsis,
                modifier = Modifier.weight(1f),
            )
            if (detail != null) Text(detail, style = Qafl.type.caption, color = if (on) c.tintText else c.textSecondary)
        }
    }
}

/** [ChoiceTile]s two beside each other, or one under the other when the text is large. */
@Composable
fun <T> TileGrid(items: List<T>, modifier: Modifier = Modifier, tile: @Composable (T, Modifier) -> Unit) {
    val m = Qafl.metrics
    val columns = if (LocalDensity.current.fontScale >= STACK_FONT) 1 else 2
    Column(modifier.fillMaxWidth(), verticalArrangement = Arrangement.spacedBy(m.space8)) {
        for (row in items.chunked(columns)) {
            Row(Modifier.height(IntrinsicSize.Max), horizontalArrangement = Arrangement.spacedBy(m.space8)) {
                for (item in row) tile(item, Modifier.weight(1f).fillMaxHeight())
                if (row.size < columns) Box(Modifier.weight(1f))
            }
        }
    }
}

/** From this text size on, things that stood beside each other stand under each other. */
const val STACK_FONT = 1.5f
