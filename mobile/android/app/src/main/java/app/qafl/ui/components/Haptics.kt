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

import android.os.Build
import android.view.HapticFeedbackConstants
import android.view.View
import androidx.compose.runtime.Composable
import androidx.compose.runtime.remember
import androidx.compose.ui.platform.LocalView

/** The few haptics Qafl uses (polish guide, section B): a light tick and a reject pattern. */
enum class QaflHaptic { Tick, Reject, Bolt }

/** Plays [kind] on [view]; silent where the device has no matching effect. */
fun View.qaflHaptic(kind: QaflHaptic) {
    val constant = when (kind) {
        QaflHaptic.Tick ->
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) HapticFeedbackConstants.CONFIRM else HapticFeedbackConstants.CLOCK_TICK
        QaflHaptic.Bolt -> HapticFeedbackConstants.CLOCK_TICK
        QaflHaptic.Reject ->
            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) HapticFeedbackConstants.REJECT else HapticFeedbackConstants.LONG_PRESS
    }
    performHapticFeedback(constant)
}

/** A function that plays a [QaflHaptic] on the current view. */
@Composable
fun rememberQaflHaptics(): (QaflHaptic) -> Unit {
    val view = LocalView.current
    return remember(view) { { kind: QaflHaptic -> view.qaflHaptic(kind) } }
}
