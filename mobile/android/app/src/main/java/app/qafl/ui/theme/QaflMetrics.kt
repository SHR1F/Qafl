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

package app.qafl.ui.theme

import android.animation.ValueAnimator
import android.content.Context
import android.provider.Settings
import androidx.compose.runtime.Composable
import androidx.compose.runtime.Immutable
import androidx.compose.runtime.remember
import androidx.compose.runtime.staticCompositionLocalOf
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp

/**
 * Centralised spacing, radii, icon sizes, touch targets and motion timings for the phone
 * (DESIGN.md §4, redesign-spec-2026-12.md §0, §1.9). Screens read from `Qafl.metrics`
 * rather than scattering literal sizes.
 */
@Immutable
data class QaflMetrics(
    // Spacing scale (4 dp base grid, with half-steps where the phone layout needs them).
    val space2: Dp = 2.dp,
    val space4: Dp = 4.dp,
    val space6: Dp = 6.dp,
    val space8: Dp = 8.dp,
    val space10: Dp = 10.dp,
    val space12: Dp = 12.dp,
    val space14: Dp = 14.dp,
    val space16: Dp = 16.dp,
    val space18: Dp = 18.dp,
    val space20: Dp = 20.dp,
    val space24: Dp = 24.dp,
    val space26: Dp = 26.dp,
    val space28: Dp = 28.dp,
    val space32: Dp = 32.dp,
    val space40: Dp = 40.dp,
    val space68: Dp = 68.dp,

    // Layout margins & insets.
    val screenHorizontal: Dp = 20.dp,
    val screenVertical: Dp = 12.dp,
    val sheetHorizontal: Dp = 16.dp,
    val sheetBottom: Dp = 24.dp,

    // Corner radii.
    val radiusXs: Dp = 3.dp,
    val radiusSm: Dp = 10.dp,
    val radiusIconButton: Dp = 12.dp,
    val radiusTile: Dp = 12.dp,
    val radiusCountPill: Dp = 13.dp,
    val radiusSquareButton: Dp = 14.dp,
    val radiusBanner: Dp = 14.dp,
    val radiusInput: Dp = 16.dp,
    val radiusButton: Dp = 16.dp,
    /** The cut between two grouped rows, and their inner corners. */
    val rowGap: Dp = 3.dp,
    val radiusRow: Dp = 7.dp,
    /** The bolt: nearly square where it starts, round where it ends (the one main button, the door's field). */
    val radiusBolt: Dp = 12.dp,
    val radiusBoltField: Dp = 18.dp,
    val radiusChip: Dp = 18.dp,
    val radiusField: Dp = 18.dp,
    val radiusTileHero: Dp = 18.dp,
    val radiusDock: Dp = 20.dp,
    val radiusCard: Dp = 22.dp,
    val radiusViewfinder: Dp = 22.dp,
    val radiusTileLarge: Dp = 23.dp,
    val radiusToast: Dp = 23.dp,
    val radiusSheet: Dp = 32.dp,

    // Borders & strokes.
    val borderThin: Dp = 1.dp,
    val borderStrong: Dp = 2.dp,
    val focusRingWidth: Dp = 2.dp,
    val progressStroke: Dp = 2.dp,
    val ringStroke: Dp = 2.5.dp,
    val viewfinderStroke: Dp = 5.dp,
    val viewfinderCorner: Dp = 46.dp,
    val viewfinderSize: Dp = 250.dp,

    // Icon & artwork sizes.
    val iconSmall: Dp = 18.dp,
    val iconButton: Dp = 19.dp,
    val icon: Dp = 20.dp,
    val iconNav: Dp = 23.dp,
    val iconBar: Dp = 24.dp,
    val stepBadge: Dp = 32.dp,
    val softIconCircle: Dp = 32.dp,
    val countdownRing: Dp = 34.dp,
    val softIcon: Dp = 40.dp,
    /** The logo in a header: the button that locks. */
    val logoHeader: Dp = 36.dp,

    /** The logo at the top of a prompt over another app. */
    val logoPrompt: Dp = 48.dp,

    /** The tallest and the widest such a prompt gets. */
    val promptMaxHeight: Dp = 640.dp,
    val tileSize: Dp = 42.dp,
    val crestSheet: Dp = 42.dp,
    val tileSizeHero: Dp = 68.dp,
    val tileLargeThreshold: Dp = 70.dp,
    val doorMarkMin: Dp = 64.dp,
    val doorMarkMax: Dp = 200.dp,
    val tileSizeLarge: Dp = 76.dp,
    val doorMarkFirstRun: Dp = 150.dp,
    val doorMarkCreate: Dp = 96.dp,
    val qrSize: Dp = 232.dp,

    // Touch targets & component heights.
    val minTouchTarget: Dp = 48.dp,
    val countPillMinWidth: Dp = 28.dp,
    val countPillMinHeight: Dp = 26.dp,
    val chipMinHeight: Dp = 40.dp,
    val chipHorizontalPadding: Dp = 15.dp,
    val squareButtonInner: Dp = 44.dp,
    val toastHeight: Dp = 46.dp,
    val toastElevation: Dp = 12.dp,
    val buttonHeight: Dp = 54.dp,
    val searchHeight: Dp = 52.dp,
    val inputHeight: Dp = 56.dp,
    val sheetActionHeight: Dp = 56.dp,
    val navItemHeight: Dp = 58.dp,
    /** Search and the + button at the bottom of the vault. */
    val dockHeight: Dp = 58.dp,
    val dockButtonWidth: Dp = 66.dp,
    val dockElevation: Dp = 8.dp,
    val editBoxHeight: Dp = 60.dp,
    val rowHeight: Dp = 68.dp,
    val lineHeight: Dp = 64.dp,
    val switchWidth: Dp = 52.dp,
    val switcherRowHeight: Dp = 70.dp,
    val choiceHeight: Dp = 76.dp,
    val navPillWidth: Dp = 62.dp,
    val navPillHeight: Dp = 33.dp,
    val handleWidth: Dp = 36.dp,
    val handleHeight: Dp = 4.dp,
    val strengthBarHeight: Dp = 6.dp,
    val strengthWidth: Dp = 120.dp,
    val timeBarHeight: Dp = 3.dp,
    val fieldHeight: Dp = 70.dp,
    val codeRowHeight: Dp = 82.dp,

    // The pins of Safety: the height of their part of the door, the bolt across it, a pin at home
    val pinsHeight: Dp = 216.dp,
    val pinsBoltBottom: Dp = 60.dp,
    val pinsBolt: Dp = 46.dp,
    val pinWidth: Dp = 26.dp,
    val pinHome: Dp = 28.dp,
    val largeTypeCharWidth: Dp = 26.dp,

    // Lattice geometry (DESIGN.md §18, L1).
    val latticeCell: Dp = 32.dp,
    val latticeBar: Dp = 1.33.dp,
    val latticeBead: Dp = 2.7.dp,
    val latticeSpindleLong: Dp = 3.4.dp,
    val latticeSpindleShort: Dp = 1.7.dp,

    // Motion durations in ms (redesign-spec-2026-12.md §1.9). The lock's own are in LockMotion.
    val motionToastMs: Int = 120,
    val motionCardMs: Int = 200,
    val motionScreenMs: Int = 250,
)

val DefaultQaflMetrics = QaflMetrics()

val LocalQaflMetrics = staticCompositionLocalOf { DefaultQaflMetrics }

/** True when Android's "Remove animations" setting is active; overrideable in tests. */
val LocalReducedMotion = staticCompositionLocalOf { false }

/** True when Android's "Remove animations" (animator duration scale 0) is active. */
fun isReducedMotion(context: Context): Boolean {
    val scale = runCatching {
        Settings.Global.getFloat(context.contentResolver, Settings.Global.ANIMATOR_DURATION_SCALE, 1f)
    }.getOrDefault(1f)
    return scale <= 0f || !ValueAnimator.areAnimatorsEnabled()
}

/** Composable check for Android's "Remove animations" preference. */
@Composable
fun rememberReducedMotion(): Boolean {
    val context = LocalContext.current
    return remember(context) { isReducedMotion(context) }
}

/** Returns 0 ms when reduced motion is enabled so transitions become instant. */
fun motionDurationMs(durationMs: Int, reducedMotion: Boolean): Int =
    if (reducedMotion) 0 else durationMs
