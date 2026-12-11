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

import androidx.compose.animation.AnimatedVisibility
import androidx.compose.animation.core.tween
import androidx.compose.animation.fadeIn
import androidx.compose.animation.fadeOut
import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.Stable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawWithContent
import androidx.compose.ui.draw.shadow
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.BlendMode
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.CompositingStrategy
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.LiveRegionMode
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.liveRegion
import androidx.compose.ui.semantics.selected
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import app.qafl.R
import app.qafl.ui.theme.Qafl
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch

/** The four tabs (MOBILE.md §4). */
enum class Tab { Vault, Codes, Safety, Settings }

/** The bottom bar: four tabs, the active one with a tint pill behind its icon. */
@Composable
fun QaflNavBar(selected: Tab, onSelect: (Tab) -> Unit) {
    val c = Qafl.colors
    val items = listOf(
        Triple(Tab.Vault, QaflIcons.Vault, R.string.tab_vault),
        Triple(Tab.Codes, QaflIcons.Timer, R.string.tab_codes),
        Triple(Tab.Safety, QaflIcons.ShieldOk, R.string.tab_safety),
        Triple(Tab.Settings, QaflIcons.Gear, R.string.tab_settings),
    )
    Column(Modifier.fillMaxWidth().background(c.card)) {
        Box(Modifier.fillMaxWidth().height(1.dp).background(c.hairline))
        Row(
            Modifier
                .fillMaxWidth()
                .navigationBarsPadding()
                .padding(horizontal = 12.dp, vertical = 6.dp),
        ) {
            for ((tab, icon, label) in items) {
                val on = tab == selected
                Column(
                    Modifier
                        .weight(1f)
                        .heightIn(min = 56.dp)
                        .clip(RoundedCornerShape(16.dp))
                        .clickable(role = Role.Tab) { onSelect(tab) }
                        .semantics { this.selected = on }
                        .padding(vertical = 4.dp),
                    horizontalAlignment = Alignment.CenterHorizontally,
                    verticalArrangement = Arrangement.spacedBy(4.dp),
                ) {
                    Box(
                        Modifier
                            .size(width = 60.dp, height = 32.dp)
                            .clip(RoundedCornerShape(16.dp))
                            .background(if (on) c.tint else Color.Transparent),
                        contentAlignment = Alignment.Center,
                    ) {
                        QIcon(icon, if (on) c.tintText else c.textSecondary, size = 22.dp)
                    }
                    Text(
                        stringResource(label),
                        style = Qafl.type.tab.copy(fontWeight = if (on) FontWeight.SemiBold else FontWeight.Medium),
                        color = if (on) c.tintText else c.textSecondary,
                        maxLines = 1,
                    )
                }
            }
        }
    }
}

/** What the toast shows: "✓ Code copied · clears in 30 s". */
data class ToastMessage(val text: String, val detail: String? = null, val id: Long = System.nanoTime())

@Stable
class ToastState(private val scope: CoroutineScope) {
    var current by mutableStateOf<ToastMessage?>(null)
        private set
    private var hide: Job? = null

    fun show(text: String, detail: String? = null) {
        current = ToastMessage(text, detail)
        hide?.cancel()
        hide = scope.launch {
            delay(2600)
            current = null
        }
    }
}

/** The toast: a pill above the bottom bar, fading in and out in 120 ms. */
@Composable
fun QaflToast(message: ToastMessage?, modifier: Modifier = Modifier) {
    val c = Qafl.colors
    AnimatedVisibility(
        visible = message != null,
        enter = fadeIn(tween(120)),
        exit = fadeOut(tween(120)),
        modifier = modifier,
    ) {
        val m = message ?: return@AnimatedVisibility
        Row(
            Modifier
                .shadow(12.dp, RoundedCornerShape(23.dp), ambientColor = c.shadow, spotColor = c.shadow)
                .clip(RoundedCornerShape(23.dp))
                .background(c.toast)
                .heightIn(min = 46.dp)
                .padding(start = 16.dp, end = 20.dp)
                .semantics { liveRegion = LiveRegionMode.Polite },
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(8.dp),
        ) {
            QIcon(QaflIcons.Check, c.toastText, size = 18.dp)
            Text(m.text, style = Qafl.type.caption.copy(fontSize = 14.sp, fontWeight = FontWeight.Medium), color = c.toastText)
            if (m.detail != null) {
                Text("· " + m.detail, style = Qafl.type.caption.copy(fontSize = 14.sp), color = c.toastText.copy(alpha = 0.72f))
            }
        }
    }
}

/**
 * The mashrabiya lattice L1 (DESIGN.md §18): a turned-wood grid of 32 dp cells with beads
 * at the crossings, faded out towards the bottom. Only behind the top of Unlock and empty
 * states, never behind lists or secrets.
 */
fun Modifier.lattice(color: Color, fadeHeightFraction: Float = 1f): Modifier =
    this
        .graphicsLayer { compositingStrategy = CompositingStrategy.Offscreen }
        .drawWithContent {
            val cell = 32.dp.toPx()
            val bar = 1.33.dp.toPx()
            val height = size.height * fadeHeightFraction
            var y = 0f
            while (y <= height) {
                drawLine(color, Offset(0f, y), Offset(size.width, y), bar)
                y += cell
            }
            var x = 0f
            while (x <= size.width) {
                drawLine(color, Offset(x, 0f), Offset(x, height), bar)
                x += cell
            }
            val bead = 2.7.dp.toPx()
            val spindleLong = 3.4.dp.toPx()
            val spindleShort = 1.7.dp.toPx()
            y = 0f
            while (y <= height) {
                x = 0f
                while (x <= size.width) {
                    drawCircle(color, bead, Offset(x, y))
                    drawOval(color, Offset(x + cell / 2 - spindleLong, y - spindleShort), Size(spindleLong * 2, spindleShort * 2))
                    drawOval(color, Offset(x - spindleShort, y + cell / 2 - spindleLong), Size(spindleShort * 2, spindleLong * 2))
                    x += cell
                }
                y += cell
            }
            // Fade: opaque for the top quarter, then out to nothing.
            drawRect(
                Brush.verticalGradient(
                    0f to Color.Black,
                    0.25f to Color.Black,
                    1f to Color.Transparent,
                    startY = 0f,
                    endY = height,
                ),
                blendMode = BlendMode.DstIn,
            )
            drawContent()
        }

/** A labelled icon square (Safety rows, settings rows). */
@Composable
fun SoftIcon(icon: ImageVector, background: Color, tint: Color) {
    Box(
        Modifier.size(40.dp).clip(RoundedCornerShape(12.dp)).background(background),
        contentAlignment = Alignment.Center,
    ) { QIcon(icon, tint) }
}

/** Width spacer shortcut. */
@Composable
fun HSpace(width: Int) = Box(Modifier.width(width.dp))
