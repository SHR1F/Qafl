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
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.res.stringResource
import app.qafl.R
import app.qafl.core.PasswordQuality
import app.qafl.ui.theme.Qafl

/** "Strong", "Good", "Weak", "Very weak". */
@Composable
fun strengthWord(quality: PasswordQuality): String = stringResource(
    when (quality) {
        PasswordQuality.EXCELLENT -> R.string.strength_strong
        PasswordQuality.GOOD -> R.string.strength_good
        PasswordQuality.WEAK -> R.string.strength_weak
        PasswordQuality.POOR, PasswordQuality.BAD -> R.string.strength_very_weak
    },
)

/** Whether a password is good enough to say nothing more about it. */
val PasswordQuality.isFine: Boolean get() = this == PasswordQuality.EXCELLENT || this == PasswordQuality.GOOD

/** How many of the four bars a password fills. */
private val PasswordQuality.bars: Int
    get() = when (this) {
        PasswordQuality.EXCELLENT -> 4
        PasswordQuality.GOOD -> 3
        PasswordQuality.WEAK -> 2
        PasswordQuality.POOR, PasswordQuality.BAD -> 1
    }

/** Four bars and a word for how hard a password is to guess. Amber means "yours to look at". */
@Composable
fun StrengthMeter(quality: PasswordQuality?, modifier: Modifier = Modifier, words: String? = null) {
    if (quality == null) return
    val c = Qafl.colors
    val m = Qafl.metrics
    val fine = quality.isFine
    Row(modifier, verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(m.space10)) {
        Row(Modifier.width(m.strengthWidth), horizontalArrangement = Arrangement.spacedBy(m.space4)) {
            for (i in 1..4) {
                Box(
                    Modifier
                        .weight(1f)
                        .height(m.strengthBarHeight)
                        .clip(RoundedCornerShape(m.radiusXs))
                        .background(if (i > quality.bars) c.hairline else if (fine) c.accent else c.attentionText),
                )
            }
        }
        Text(words ?: strengthWord(quality), style = Qafl.type.caption, color = if (fine) c.tintText else c.attentionText, modifier = Modifier.weight(1f))
    }
}
