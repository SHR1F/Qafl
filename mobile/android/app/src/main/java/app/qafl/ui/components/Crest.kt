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
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import app.qafl.ui.theme.Qafl

/**
 * The crest: ق on a rounded accent square with a thin inner ring (MOBILE.md §3.3).
 * 36 dp in the top bar, 42 dp on the autofill sheet, 78 dp on Unlock. Decorative: no
 * TalkBack label (the screen title says where you are).
 */
@Composable
fun Crest(size: Dp, modifier: Modifier = Modifier) {
    val colors = Qafl.colors
    val corner = when {
        size >= 70.dp -> 24.dp
        size >= 42.dp -> 13.dp
        else -> 11.dp
    }
    val ringCorner = corner - 3.dp
    val ring = if (colors.isDark) Color(0x40042619) else Color(0x47FFFFFF)
    // The letter keeps its size at any font scale: it is a mark, not text.
    val letterSize = with(LocalDensity.current) { (size * 0.54f).toSp() }
    Box(
        modifier = modifier
            .size(size)
            .clip(RoundedCornerShape(corner))
            .background(colors.accent)
            .clearAndSetSemantics { },
        contentAlignment = Alignment.Center,
    ) {
        Box(
            Modifier
                .matchParentSize()
                .padding(3.dp)
                .border(1.dp, ring, RoundedCornerShape(ringCorner)),
        )
        Text(
            text = "ق",
            color = colors.onAccent,
            fontSize = letterSize,
            lineHeight = letterSize,
            fontWeight = FontWeight.SemiBold,
            fontFamily = Qafl.type.hero.fontFamily,
            textAlign = TextAlign.Center,
        )
    }
}
