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

import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxWithConstraints
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Rect
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.LiveRegionMode
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.liveRegion
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.style.TextAlign
import app.qafl.R
import app.qafl.ui.components.HeaderButton
import app.qafl.ui.components.QIcon
import app.qafl.ui.components.QaflButton
import app.qafl.ui.components.QaflIcons
import app.qafl.ui.components.STACK_FONT
import app.qafl.ui.theme.Qafl

/** Whether the camera may be used: it was allowed, it can be asked for, or only Android's settings can turn it on. */
enum class CameraAccess { Allowed, Ask, Blocked }

class ScanActions(
    val onClose: () -> Unit,
    val onAllow: () -> Unit,
    val onPicture: () -> Unit,
    val onTypeKey: () -> Unit,
)

/**
 * Everything of the scan page but the camera itself, which is [preview] (MOBILE.md §5.4). Without
 * the camera the page says why it is asked for, and the two other ways still work.
 */
@Composable
fun ScanFrame(access: CameraAccess, message: String?, actions: ScanActions, preview: @Composable () -> Unit = {}) {
    val c = Qafl.colors
    val t = Qafl.type
    val m = Qafl.metrics
    val allowed = access == CameraAccess.Allowed
    Column(Modifier.fillMaxSize().background(c.cameraBackdrop)) {
        Row(
            Modifier.fillMaxWidth().background(c.screen).statusBarsPadding().padding(start = m.space8, end = m.space8, top = m.space4, bottom = m.space8),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            HeaderButton(QaflIcons.Back, stringResource(R.string.back), actions.onClose, directional = true)
            Text(
                stringResource(R.string.scan_code),
                style = t.screenTitle,
                color = c.text,
                modifier = Modifier.padding(start = m.space4).semantics { heading() },
            )
        }
        Box(Modifier.weight(1f).fillMaxWidth()) {
            if (allowed) preview()
            Column(
                Modifier.fillMaxSize().navigationBarsPadding().padding(horizontal = m.space20, vertical = m.space20),
                horizontalAlignment = Alignment.CenterHorizontally,
                verticalArrangement = Arrangement.spacedBy(m.space14),
            ) {
                BoxWithConstraints(Modifier.weight(1f).fillMaxWidth(), contentAlignment = Alignment.Center) {
                    if (allowed) {
                        Viewfinder(Modifier.size(minOf(m.viewfinderSize, maxWidth, maxHeight)))
                    } else {
                        WhyTheCamera(access, actions.onAllow)
                    }
                }
                if (message != null) {
                    Text(
                        message,
                        style = t.bodyStrong,
                        color = c.onDanger,
                        textAlign = TextAlign.Center,
                        modifier = Modifier
                            .background(c.danger, RoundedCornerShape(m.radiusInput))
                            .padding(horizontal = m.space16, vertical = m.space12)
                            .semantics { liveRegion = LiveRegionMode.Assertive },
                    )
                } else if (allowed) {
                    Text(stringResource(R.string.scan_point), style = t.body, color = c.onCamera, textAlign = TextAlign.Center)
                }
                val picture: @Composable (Modifier) -> Unit = {
                    QaflButton(stringResource(R.string.scan_from_picture), actions.onPicture, it, primary = false, onDoor = true)
                }
                val key: @Composable (Modifier) -> Unit = {
                    QaflButton(stringResource(R.string.scan_type_key), actions.onTypeKey, it, primary = false, onDoor = true)
                }
                if (LocalDensity.current.fontScale >= STACK_FONT) {
                    picture(Modifier.fillMaxWidth())
                    key(Modifier.fillMaxWidth())
                } else {
                    Row(horizontalArrangement = Arrangement.spacedBy(m.space10)) {
                        picture(Modifier.weight(1f))
                        key(Modifier.weight(1f))
                    }
                }
            }
        }
    }
}

/** Said before Android asks: what the camera is for, and that the picture goes nowhere. */
@Composable
private fun WhyTheCamera(access: CameraAccess, onAllow: () -> Unit) {
    val c = Qafl.colors
    val t = Qafl.type
    val m = Qafl.metrics
    Column(
        Modifier.verticalScroll(rememberScrollState()),
        horizontalAlignment = Alignment.CenterHorizontally,
        verticalArrangement = Arrangement.spacedBy(m.space10),
    ) {
        QIcon(QaflIcons.Scan, c.onCamera, size = m.space40)
        Text(
            stringResource(R.string.scan_camera_needed),
            style = t.screenTitle,
            color = c.onCamera,
            textAlign = TextAlign.Center,
            modifier = Modifier.semantics { heading() },
        )
        Text(
            stringResource(if (access == CameraAccess.Blocked) R.string.scan_blocked else R.string.scan_private),
            style = t.subtitle,
            color = c.onCameraSecondary,
            textAlign = TextAlign.Center,
        )
        QaflButton(
            stringResource(if (access == CameraAccess.Blocked) R.string.scan_open_settings else R.string.scan_allow_camera),
            onAllow,
            Modifier.padding(top = m.space8),
            onDoor = true,
        )
    }
}

/** Four mint corners around the place for the code. */
@Composable
private fun Viewfinder(modifier: Modifier) {
    val m = Qafl.metrics
    val mint: Color = Qafl.door.pin
    Canvas(modifier) {
        val w = m.viewfinderStroke.toPx()
        val r = m.space40.toPx()
        val len = size.width * 0.28f
        val box = Rect(Offset(w / 2, w / 2), Size(size.width - w, size.height - w))
        fun corner(x: Float, y: Float, dx: Float, dy: Float, from: Float) {
            drawArc(
                mint,
                from,
                90f,
                false,
                Offset(if (dx > 0) x else x - 2 * r, if (dy > 0) y else y - 2 * r),
                Size(2 * r, 2 * r),
                style = Stroke(w, cap = StrokeCap.Round),
            )
            drawLine(mint, Offset(x + dx * r, y), Offset(x + dx * len, y), w, StrokeCap.Round)
            drawLine(mint, Offset(x, y + dy * r), Offset(x, y + dy * len), w, StrokeCap.Round)
        }
        corner(box.left, box.top, 1f, 1f, 180f)
        corner(box.right, box.top, -1f, 1f, 270f)
        corner(box.right, box.bottom, -1f, -1f, 0f)
        corner(box.left, box.bottom, 1f, -1f, 90f)
    }
}
