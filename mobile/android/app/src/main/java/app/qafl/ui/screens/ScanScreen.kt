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

import android.Manifest
import android.content.Context
import android.content.pm.PackageManager
import android.graphics.ImageDecoder
import android.net.Uri
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.PickVisualMediaRequest
import androidx.activity.result.contract.ActivityResultContracts
import androidx.camera.core.CameraSelector
import androidx.camera.core.ImageAnalysis
import androidx.camera.core.Preview
import androidx.camera.lifecycle.ProcessCameraProvider
import androidx.camera.view.PreviewView
import androidx.compose.foundation.Canvas
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.viewinterop.AndroidView
import androidx.core.content.ContextCompat
import androidx.lifecycle.compose.LocalLifecycleOwner
import app.qafl.R
import app.qafl.scan.QrDecoder
import app.qafl.ui.components.GhostIconButton
import app.qafl.ui.components.QaflButton
import app.qafl.ui.components.QaflIcons
import app.qafl.ui.theme.Qafl
import java.util.concurrent.Executors
import java.util.concurrent.atomic.AtomicBoolean
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

/**
 * Add a one-time code with the camera (MOBILE.md §5.4). Frames are read on the phone and
 * dropped; nothing is stored. A picture of a QR code can be chosen instead (the system
 * photo picker needs no permission).
 *
 * [camera] is false in screenshot tests, which draw the frame without a camera.
 */
@Composable
fun ScanScreen(
    onText: (ByteArray) -> Unit,
    onClose: () -> Unit,
    message: String? = null,
    camera: Boolean = true,
) {
    val c = Qafl.colors
    val t = Qafl.type
    val m = Qafl.metrics
    val context = LocalContext.current
    val scope = rememberCoroutineScope()
    var granted by remember { mutableStateOf(camera && hasCamera(context)) }
    var pictureError by remember { mutableStateOf<String?>(null) }
    val noCodeInPicture = stringResource(R.string.scan_no_code_in_picture)
    val ask = rememberLauncherForActivityResult(ActivityResultContracts.RequestPermission()) { ok -> granted = ok }
    val pick = rememberLauncherForActivityResult(ActivityResultContracts.PickVisualMedia()) { uri ->
        if (uri != null) {
            scope.launch {
                val text = withContext(Dispatchers.Default) { decodePicture(context, uri) }
                if (text != null) onText(text) else pictureError = noCodeInPicture
            }
        }
    }
    Box(Modifier.fillMaxSize().background(c.cameraBackdrop)) {
        if (granted) CameraPreview(onText)
        Viewfinder(c.accent, c.cameraFrame, Modifier.align(Alignment.Center))
        Row(
            Modifier.fillMaxWidth().statusBarsPadding().padding(horizontal = m.space8, vertical = m.space8),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            GhostIconButton(QaflIcons.Close, stringResource(R.string.close), c.onCamera, onClose)
            Text(
                stringResource(R.string.scan_code),
                style = t.screenTitle,
                color = c.onCamera,
                modifier = Modifier.padding(start = m.space4).semantics { heading() },
            )
        }
        Column(
            Modifier
                .align(Alignment.BottomCenter)
                .fillMaxWidth()
                .navigationBarsPadding()
                .padding(start = m.space24, end = m.space24, bottom = m.space24),
            horizontalAlignment = Alignment.CenterHorizontally,
            verticalArrangement = Arrangement.spacedBy(m.space12),
        ) {
            val shown = message ?: pictureError
            if (shown != null) {
                Text(
                    shown,
                    style = t.bodyStrong,
                    color = c.onDanger,
                    textAlign = TextAlign.Center,
                    modifier = Modifier
                        .background(c.danger, RoundedCornerShape(m.radiusBanner))
                        .padding(horizontal = m.space14, vertical = m.space10),
                )
            }
            Text(
                stringResource(if (granted || !camera) R.string.scan_point else R.string.scan_camera_needed),
                style = t.bodyStrong,
                color = c.onCamera,
                textAlign = TextAlign.Center,
            )
            Text(
                stringResource(R.string.scan_private),
                style = t.caption,
                color = c.onCameraSecondary,
                textAlign = TextAlign.Center,
            )
            if (!granted && camera) {
                QaflButton(
                    stringResource(R.string.scan_allow_camera),
                    { ask.launch(Manifest.permission.CAMERA) },
                    Modifier.fillMaxWidth(),
                )
            }
            QaflButton(
                stringResource(R.string.scan_from_picture),
                {
                    pictureError = null
                    pick.launch(PickVisualMediaRequest(ActivityResultContracts.PickVisualMedia.ImageOnly))
                },
                Modifier.fillMaxWidth(),
                primary = false,
            )
        }
    }
}

private fun hasCamera(context: Context): Boolean =
    ContextCompat.checkSelfPermission(context, Manifest.permission.CAMERA) == PackageManager.PERMISSION_GRANTED

@Composable
private fun Viewfinder(accent: Color, frameColor: Color, modifier: Modifier) {
    val m = Qafl.metrics
    Canvas(modifier.size(m.viewfinderSize)) {
        val w = m.viewfinderStroke.toPx()
        val len = m.viewfinderCorner.toPx()
        val s = size.width
        fun corner(x: Float, y: Float, dx: Float, dy: Float) {
            drawLine(accent, Offset(x, y), Offset(x + dx * len, y), w, StrokeCap.Round)
            drawLine(accent, Offset(x, y), Offset(x, y + dy * len), w, StrokeCap.Round)
        }
        val i = w / 2
        corner(i, i, 1f, 1f)
        corner(s - i, i, -1f, 1f)
        corner(i, s - i, 1f, -1f)
        corner(s - i, s - i, -1f, -1f)
        drawRoundRect(
            frameColor,
            topLeft = Offset(i, i),
            size = Size(s - w, s - w),
            cornerRadius = CornerRadius(m.radiusViewfinder.toPx()),
            style = Stroke(m.borderThin.toPx()),
        )
    }
}

@Composable
private fun CameraPreview(onText: (ByteArray) -> Unit) {
    val context = LocalContext.current
    val owner = LocalLifecycleOwner.current
    val view = remember { PreviewView(context).apply { scaleType = PreviewView.ScaleType.FILL_CENTER } }
    val done = remember { AtomicBoolean(false) }
    DisposableEffect(owner) {
        val disposed = AtomicBoolean(false)
        val executor = Executors.newSingleThreadExecutor()
        val future = ProcessCameraProvider.getInstance(context)
        var provider: ProcessCameraProvider? = null
        future.addListener({
            if (disposed.get()) return@addListener
            val p = runCatching { future.get() }.getOrNull() ?: return@addListener
            if (disposed.get()) return@addListener
            provider = p
            val preview = Preview.Builder().build()
            preview.setSurfaceProvider(view.surfaceProvider)
            val analysis = ImageAnalysis.Builder()
                .setBackpressureStrategy(ImageAnalysis.STRATEGY_KEEP_ONLY_LATEST)
                .build()
            analysis.setAnalyzer(executor) { image ->
                try {
                    if (!done.get() && !disposed.get()) {
                        val plane = image.planes[0]
                        val buffer = plane.buffer
                        val bytes = ByteArray(buffer.remaining())
                        buffer.get(bytes)
                        val text = QrDecoder.decodeLuminance(bytes, image.width, image.height, plane.rowStride)
                        bytes.fill(0)
                        if (text != null && !disposed.get() && done.compareAndSet(false, true)) {
                            ContextCompat.getMainExecutor(context).execute {
                                if (!disposed.get()) onText(text) else text.fill(0)
                            }
                        }
                    }
                } finally {
                    image.close()
                }
            }
            runCatching {
                p.unbindAll()
                p.bindToLifecycle(owner, CameraSelector.DEFAULT_BACK_CAMERA, preview, analysis)
            }
        }, ContextCompat.getMainExecutor(context))
        onDispose {
            disposed.set(true)
            provider?.unbindAll()
            executor.shutdown()
        }
    }
    AndroidView(factory = { view }, modifier = Modifier.fillMaxSize())
}

/** Decode a chosen picture, scaled down so a large photo stays quick. */
private fun decodePicture(context: Context, uri: Uri): ByteArray? = runCatching {
    val source = ImageDecoder.createSource(context.contentResolver, uri)
    val bitmap = ImageDecoder.decodeBitmap(source) { decoder, info, _ ->
        decoder.allocator = ImageDecoder.ALLOCATOR_SOFTWARE
        val longest = maxOf(info.size.width, info.size.height)
        if (longest > 1600) {
            val scale = 1600f / longest
            decoder.setTargetSize((info.size.width * scale).toInt(), (info.size.height * scale).toInt())
        }
    }
    val pixels = IntArray(bitmap.width * bitmap.height)
    bitmap.getPixels(pixels, 0, bitmap.width, 0, 0, bitmap.width, bitmap.height)
    val text = QrDecoder.decodePixels(pixels, bitmap.width, bitmap.height)
    pixels.fill(0)
    bitmap.recycle()
    text
}.getOrNull()
