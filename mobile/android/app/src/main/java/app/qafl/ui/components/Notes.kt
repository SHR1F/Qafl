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
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.semantics.Role
import app.qafl.ui.theme.Qafl

/** Amber is "yours to look at", red is "you will lose something"; the rest is quiet (DESIGN.md §23). */
enum class NoteTone { Calm, Plain, Attention, Danger }

/**
 * A block that says one thing in the page: a title, a sentence under it and, when it can be opened,
 * an arrow. With [content], what can be done about it stands under the words.
 */
@Composable
fun QaflNote(
    icon: ImageVector,
    title: String,
    body: String?,
    modifier: Modifier = Modifier,
    tone: NoteTone = NoteTone.Calm,
    onClick: (() -> Unit)? = null,
    content: (@Composable () -> Unit)? = null,
) {
    val c = Qafl.colors
    val m = Qafl.metrics
    val fill = when (tone) {
        NoteTone.Calm -> c.tint
        NoteTone.Plain -> c.card
        NoteTone.Attention -> c.attention
        NoteTone.Danger -> c.card
    }
    val ink = when (tone) {
        NoteTone.Calm -> c.tintText
        NoteTone.Plain -> c.textSecondary
        NoteTone.Attention -> c.attentionText
        NoteTone.Danger -> c.danger
    }
    Row(
        modifier
            .fillMaxWidth()
            .then(if (onClick != null) Modifier.focusRing(m.radiusCard) else Modifier)
            .clip(RoundedCornerShape(m.radiusCard))
            .background(fill)
            .then(if (onClick != null) Modifier.clickable(role = Role.Button, onClick = onClick) else Modifier)
            .padding(horizontal = m.space18, vertical = m.space14),
        horizontalArrangement = Arrangement.spacedBy(m.space12),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        Box(Modifier.align(Alignment.Top).padding(top = m.space2)) { QIcon(icon, ink) }
        Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(m.space2)) {
            Text(title, style = Qafl.type.bodyStrong, color = if (tone == NoteTone.Danger || tone == NoteTone.Attention) ink else c.text)
            if (body != null) Text(body, style = Qafl.type.bodySmall, color = if (tone == NoteTone.Attention) c.text else c.textSecondary)
            if (content != null) Box(Modifier.padding(top = m.space10)) { content() }
        }
        if (onClick != null) DirectionalIcon(QaflIcons.Chevron, ink, size = m.iconSmall)
    }
}
