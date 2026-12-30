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
import android.app.Activity
import android.content.Context
import android.content.ContextWrapper
import android.content.Intent
import android.content.pm.PackageManager
import android.graphics.ImageDecoder
import android.net.Uri
import android.provider.Settings
import androidx.activity.compose.rememberLauncherForActivityResult
import androidx.activity.result.PickVisualMediaRequest
import androidx.activity.result.contract.ActivityResultContracts
import androidx.camera.core.CameraSelector
import androidx.camera.core.ImageAnalysis
import androidx.camera.core.Preview
import androidx.camera.lifecycle.ProcessCameraProvider
import androidx.camera.view.PreviewView
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.rememberUpdatedState
import androidx.compose.runtime.setValue
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.viewinterop.AndroidView
import androidx.core.app.ActivityCompat
import androidx.core.content.ContextCompat
import androidx.lifecycle.compose.LifecycleResumeEffect
import androidx.lifecycle.compose.LocalLifecycleOwner
import app.qafl.R
import app.qafl.scan.QrDecoder
import java.util.concurrent.Executors
import java.util.concurrent.atomic.AtomicBoolean
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

/**
 * Add a one-time code with the camera (MOBILE.md §5.4). Frames are read on the phone and
 * dropped; nothing is stored. A picture of a QR code can be chosen instead (the system
 * photo picker needs no permission), or the key typed.
 */
@Composable
fun ScanScreen(
    onText: (ByteArray) -> Unit,
    onClose: () -> Unit,
    onTypeKey: () -> Unit,
    message: String? = null,
    /** Goes up each time a QR code was read and was not a one-time code: the camera looks again. */
    attempt: Int = 0,
) {
    val context = LocalContext.current
    val scope = rememberCoroutineScope()
    var access by remember { mutableStateOf(if (hasCamera(context)) CameraAccess.Allowed else CameraAccess.Ask) }
    var pictureError by remember { mutableStateOf<String?>(null) }
    val noCodeInPicture = stringResource(R.string.scan_no_code_in_picture)
    LaunchedEffect(attempt) { pictureError = null }
    val ask = rememberLauncherForActivityResult(ActivityResultContracts.RequestPermission()) { ok ->
        // Refused for good, Android answers at once and shows nothing: only its settings can change that.
        val canAskAgain = context.activity()?.let { ActivityCompat.shouldShowRequestPermissionRationale(it, Manifest.permission.CAMERA) } ?: true
        access = if (ok) CameraAccess.Allowed else if (canAskAgain) CameraAccess.Ask else CameraAccess.Blocked
    }
    // Back from Android's settings with the camera on.
    LifecycleResumeEffect(Unit) {
        if (hasCamera(context)) access = CameraAccess.Allowed
        onPauseOrDispose { }
    }
    val pick = rememberLauncherForActivityResult(ActivityResultContracts.PickVisualMedia()) { uri ->
        if (uri != null) {
            scope.launch {
                val text = withContext(Dispatchers.Default) { decodePicture(context, uri) }
                if (text != null) onText(text) else pictureError = noCodeInPicture
            }
        }
    }
    ScanFrame(
        access,
        pictureError ?: message,
        ScanActions(
            onClose = onClose,
            onAllow = {
                if (access == CameraAccess.Blocked) openAppSettings(context) else ask.launch(Manifest.permission.CAMERA)
            },
            onPicture = {
                pictureError = null
                pick.launch(PickVisualMediaRequest(ActivityResultContracts.PickVisualMedia.ImageOnly))
            },
            onTypeKey = onTypeKey,
        ),
    ) { CameraPreview(attempt, onText) }
}

private fun openAppSettings(context: Context) {
    runCatching {
        context.startActivity(
            Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS, Uri.fromParts("package", context.packageName, null))
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK),
        )
    }
}

private tailrec fun Context.activity(): Activity? = when (this) {
    is Activity -> this
    is ContextWrapper -> baseContext?.activity()
    else -> null
}

private fun hasCamera(context: Context): Boolean =
    ContextCompat.checkSelfPermission(context, Manifest.permission.CAMERA) == PackageManager.PERMISSION_GRANTED

@Composable
private fun CameraPreview(attempt: Int, onText: (ByteArray) -> Unit) {
    val context = LocalContext.current
    val owner = LocalLifecycleOwner.current
    val view = remember { PreviewView(context).apply { scaleType = PreviewView.ScaleType.FILL_CENTER } }
    val done = remember { AtomicBoolean(false) }
    val found by rememberUpdatedState(onText)
    // The picture never stops for a code that was no use: the camera only waits a moment before it
    // reads again, or the same code in front of it would be read over and over.
    val first = remember { attempt }
    LaunchedEffect(attempt) {
        if (attempt != first) {
            delay(LOOK_AGAIN_MS)
            done.set(false)
        }
    }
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
                                if (!disposed.get()) found(text) else text.fill(0)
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

private const val LOOK_AGAIN_MS = 1200L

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
