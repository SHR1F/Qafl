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

import androidx.compose.foundation.Image
import androidx.compose.foundation.layout.size
import androidx.compose.runtime.Composable
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.layout.ContentScale
import androidx.compose.ui.res.vectorResource
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import app.qafl.R

/**
 * The Qafl logo: the ق on the brand green tile, drawn from the master artwork
 * (docs/design/qafl-logo/qafl-app.svg) and never typed in a font (MOBILE.md §3.3); with
 * [locked] the bolt is closed over its two dots. 40 dp in the top bar, 42 dp on the sheets;
 * the small version at 24 dp and below. Decorative: no TalkBack label (the screen
 * title says where you are).
 */
@Composable
fun Crest(size: Dp, modifier: Modifier = Modifier, locked: Boolean = false) {
    Image(
        imageVector = ImageVector.vectorResource(
            when {
                locked -> R.drawable.qafl_logo_locked
                size <= SMALL_LOGO_MAX -> R.drawable.qafl_logo_small
                else -> R.drawable.qafl_logo
            },
        ),
        contentDescription = null,
        contentScale = ContentScale.Fit,
        modifier = modifier
            .size(size)
            .clearAndSetSemantics { },
    )
}

/** At this size and below the small version of the logo is used. */
val SMALL_LOGO_MAX = 24.dp
