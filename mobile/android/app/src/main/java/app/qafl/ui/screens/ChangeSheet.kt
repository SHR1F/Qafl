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
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.RowScope
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.Immutable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalLayoutDirection
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.LiveRegionMode
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.liveRegion
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.stateDescription
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextDirection
import androidx.compose.ui.unit.LayoutDirection
import app.qafl.R
import app.qafl.ui.components.GhostIconButton
import app.qafl.ui.components.QIcon
import app.qafl.ui.components.QaflIcons
import app.qafl.ui.components.SheetButtons
import app.qafl.ui.components.SheetTitle
import app.qafl.ui.components.secretText
import app.qafl.ui.theme.Qafl

/** The guided change of one password. The new one is text only while the sheet is open. */
@Immutable
data class ChangeUi(
    val itemId: String,
    val title: String,
    val hasSite: Boolean,
    val newPassword: String,
    /** The person went to the site: the new password is kept with the item from here on. */
    val left: Boolean = false,
    val copied: Boolean = false,
    /** The item's end date after the change, already formatted, when it moves on. */
    val renews: String? = null,
    val working: Boolean = false,
    val error: String? = null,
)

class ChangeActions(
    val onLeave: () -> Unit,
    val onCopyNew: () -> Unit,
    val onOther: () -> Unit,
    val onConfirm: () -> Unit,
    val onDrop: () -> Unit,
    val onClose: () -> Unit,
)

/**
 * Three steps for one new password (MOBILE.md §5.5). Coming back from the browser, or after a lock
 * behind it, finds them where they were.
 */
@Composable
fun ChangeContent(state: ChangeUi, actions: ChangeActions) {
    val c = Qafl.colors
    val t = Qafl.type
    val m = Qafl.metrics
    val rtl = LocalLayoutDirection.current == LayoutDirection.Rtl
    SheetTitle(stringResource(R.string.change_title, state.title))
    Column(verticalArrangement = Arrangement.spacedBy(m.space6)) {
        Step(
            1,
            stringResource(if (state.hasSite) R.string.change_step_site else R.string.change_step_app),
            if (state.left) StepMark.Done else StepMark.Now,
            detail = stringResource(if (state.left) R.string.change_step_site_done else R.string.change_step_site_sub),
            onClick = if (state.left) actions.onLeave else null,
            end = if (state.left) ({ QIcon(if (state.hasSite) QaflIcons.Open else QaflIcons.Copy, c.tintText, modifier = Modifier.padding(end = m.space14)) }) else null,
        )
        Step(
            2,
            stringResource(R.string.change_step_new),
            when {
                !state.left -> StepMark.Next
                state.copied -> StepMark.Done
                else -> StepMark.Now
            },
            end = {
                GhostIconButton(QaflIcons.Dice, stringResource(R.string.change_other), c.textSecondary, actions.onOther, size = m.iconNav)
                if (state.left) {
                    GhostIconButton(if (state.copied) QaflIcons.Check else QaflIcons.Copy, stringResource(R.string.change_copy_new), c.tintText, actions.onCopyNew, size = m.iconNav)
                }
            },
        ) {
            Text(
                secretText(state.newPassword),
                style = t.secret.copy(textDirection = TextDirection.Ltr, textAlign = if (rtl) TextAlign.Right else TextAlign.Left, fontSize = t.bodySmall.fontSize, lineHeight = t.bodySmall.lineHeight),
                color = c.text,
            )
        }
        Step(
            3,
            stringResource(R.string.change_step_back),
            if (state.left && state.copied) StepMark.Now else StepMark.Next,
            detail = stringResource(R.string.change_step_back_sub) + if (state.renews != null) " " + stringResource(R.string.change_renews, state.renews) else "",
        )
    }
    if (state.error != null) {
        Text(
            state.error,
            style = t.bodySmall,
            color = c.danger,
            modifier = Modifier.padding(horizontal = m.space6, vertical = m.space8).semantics { liveRegion = LiveRegionMode.Assertive },
        )
    }
    if (state.left) {
        SheetButtons(
            stringResource(R.string.change_confirm),
            actions.onConfirm,
            other = stringResource(R.string.change_drop),
            onOther = actions.onDrop,
            loading = state.working,
        )
    } else {
        SheetButtons(
            stringResource(if (state.hasSite) R.string.open_site else R.string.change_copy_old),
            actions.onLeave,
            other = stringResource(R.string.not_now),
            onOther = actions.onClose,
            loading = state.working,
            icon = if (state.hasSite) QaflIcons.Open else QaflIcons.Copy,
        )
    }
}

private enum class StepMark { Done, Now, Next }

@Composable
private fun Step(
    number: Int,
    title: String,
    mark: StepMark,
    detail: String? = null,
    onClick: (() -> Unit)? = null,
    end: (@Composable RowScope.() -> Unit)? = null,
    content: (@Composable () -> Unit)? = null,
) {
    val c = Qafl.colors
    val t = Qafl.type
    val m = Qafl.metrics
    val done = stringResource(R.string.change_done)
    Row(
        Modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(m.radiusDock))
            .background(if (mark == StepMark.Now) c.tint else Color.Transparent)
            .then(if (onClick != null) Modifier.clickable(role = Role.Button, onClick = onClick) else Modifier)
            .semantics(mergeDescendants = onClick == null && end == null) { if (mark == StepMark.Done) stateDescription = done }
            .heightIn(min = m.lineHeight)
            .padding(start = m.space14, top = m.space10, bottom = m.space10),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Box(
            Modifier.size(m.stepBadge).clip(CircleShape).background(if (mark == StepMark.Now) c.accent else if (mark == StepMark.Done) c.tint else c.field),
            contentAlignment = Alignment.Center,
        ) {
            if (mark == StepMark.Done) {
                QIcon(QaflIcons.Check, c.tintText, size = m.iconSmall)
            } else {
                // The badge keeps its size, so its number does too; the step's words grow with the text.
                val size = with(LocalDensity.current) { m.space14.toSp() }
                Text(number.toString(), style = t.bodySmallStrong.copy(fontSize = size, lineHeight = size), color = if (mark == StepMark.Now) c.onAccent else c.text)
            }
        }
        Column(Modifier.weight(1f).padding(horizontal = m.space12), verticalArrangement = Arrangement.spacedBy(m.space2)) {
            Text(title, style = t.bodyStrong, color = c.text)
            if (detail != null) Text(detail, style = t.bodySmall, color = c.textSecondary)
            content?.invoke()
        }
        end?.invoke(this)
    }
}
