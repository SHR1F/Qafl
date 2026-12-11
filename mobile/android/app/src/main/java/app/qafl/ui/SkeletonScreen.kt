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

package app.qafl.ui

import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.safeDrawingPadding
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.text.style.TextDirection
import androidx.compose.ui.unit.dp
import app.qafl.R
import app.qafl.ui.components.Crest
import app.qafl.ui.theme.Qafl

/** The M1 skeleton: the theme, the crest and the bundled type. Replaced by First run in M2. */
@Composable
fun SkeletonScreen(modifier: Modifier = Modifier) {
    val colors = Qafl.colors
    val type = Qafl.type
    Column(
        modifier = modifier
            .fillMaxSize()
            .background(colors.screen)
            .safeDrawingPadding()
            .padding(horizontal = 20.dp, vertical = 48.dp),
        horizontalAlignment = Alignment.CenterHorizontally,
        verticalArrangement = Arrangement.spacedBy(16.dp),
    ) {
        Crest(size = 78.dp)
        Text(stringResource(R.string.app_name), style = type.hero, color = colors.text)
        Text(stringResource(R.string.skeleton_line), style = type.subtitle, color = colors.textSecondary)
        // A code reads left to right in Arabic too.
        Text("482 913", style = type.code.copy(textDirection = TextDirection.Ltr), color = colors.tintText)
    }
}
