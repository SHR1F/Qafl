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

import androidx.compose.animation.core.CubicBezierEasing
import androidx.compose.animation.core.Easing
import androidx.compose.animation.core.InfiniteRepeatableSpec
import androidx.compose.animation.core.LinearEasing
import androidx.compose.animation.core.animate
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.tween
import androidx.compose.foundation.gestures.awaitEachGesture
import androidx.compose.foundation.gestures.awaitFirstDown
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.BoxScope
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.size
import androidx.compose.runtime.Composable
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.Stable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.runtime.staticCompositionLocalOf
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clipToBounds
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.draw.drawWithContent
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Rect
import androidx.compose.ui.geometry.RoundRect
import androidx.compose.ui.geometry.lerp
import androidx.compose.ui.graphics.ClipOp
import androidx.compose.ui.graphics.Path
import androidx.compose.ui.graphics.drawscope.clipPath
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.graphics.lerp
import androidx.compose.ui.input.pointer.PointerEventPass
import androidx.compose.ui.input.pointer.pointerInput
import androidx.compose.ui.layout.LayoutCoordinates
import androidx.compose.ui.layout.boundsInRoot
import androidx.compose.ui.layout.onGloballyPositioned
import androidx.compose.ui.layout.positionInRoot
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.toSize
import app.qafl.ui.theme.Qafl

/**
 * How the lock moves (DESIGN.md §14): a pin only rises and falls, the bolt only slides, the door
 * folds into the logo. Every function gives the pose at a moment, in milliseconds. The times and
 * curves are the same in the three apps.
 */
object LockMotion {
    const val OPENING = 520
    const val REFUSED = 360
    const val CLOSING = 400
    const val WAITING = 1000
    const val WRITING = 960
    const val SAVED = 360
    const val PIN_RISE = 120
    const val PIN_FALL = 200

    /** When the closing bolt has arrived. */
    const val BOLT_HOME = 220

    /** The bolt that comes out of the logo with a message, and goes back in. */
    const val MESSAGE_IN = 420
    const val MESSAGE_OUT = 180

    /** How high a pin stands when nothing holds it, in the logo's 256-unit box. */
    const val RAISED = 48f

    /** The words on the door are gone after this long, before the door starts to fold. */
    const val WORDS_FADE = 100

    private const val DROP = 120f
    private const val REBOUND = 0.14f
    val settle: Easing = CubicBezierEasing(0.2f, 0.9f, 0.25f, 1f)
    private val drop = CubicBezierEasing(0.5f, 0f, 0.9f, 0.5f)
    private val slide = CubicBezierEasing(0.4f, 0f, 0.1f, 1f)
    private val hand = CubicBezierEasing(0.65f, 0f, 0.35f, 1f)

    private fun part(ms: Float, at: Float, length: Float) = ((ms - at) / length).coerceIn(0f, 1f)

    fun rise(ms: Float, at: Float, height: Float, from: Float = 0f): Float =
        from + (height - from) * settle.transform(part(ms, at, PIN_RISE.toFloat()))

    /** Falls, rebounds a little and rests. */
    fun fall(ms: Float, at: Float, height: Float): Float {
        val x = ms - at
        if (x < DROP) return height * (1f - drop.transform(part(x, 0f, DROP)))
        val bounce = part(x, DROP, PIN_FALL - DROP)
        return height * REBOUND * 4f * bounce * (1f - bounce)
    }

    private fun pin(ms: Float, up: Float, down: Float, height: Float, from: Float = 0f): Float =
        if (ms < down) rise(ms, up, height, from) else fall(ms, down, height)

    /** The key is being worked out: the pins take turns trying. The same for every password. */
    fun waiting(ms: Float) = LockPose(right = pin(ms, 0f, 240f, 26f), left = pin(ms, 500f, 740f, 26f))

    fun opening(ms: Float, from: LockPose = LockPose()) = LockPose(
        right = pin(ms, 0f, 280f, RAISED, from.right),
        left = pin(ms, 40f, 320f, RAISED, from.left),
        bolt = slide.transform(part(ms, 60f, 220f)),
        fold = slide.transform(part(ms, 200f, 320f)),
    )

    /** Both pins rise, find the lock shut and fall back. */
    fun refused(ms: Float, from: LockPose = LockPose()) =
        LockPose(right = pin(ms, 0f, 160f, 22f, from.right), left = pin(ms, 0f, 160f, 22f, from.left))

    /** The open logo when something was saved: its two pins hop, the right one first. */
    fun saved(ms: Float) = LockPose(right = pin(ms, 0f, 120f, 14f), left = pin(ms, 40f, 160f, 14f), bolt = 1f)

    fun closing(ms: Float) = LockPose(
        right = fall(ms, 160f, RAISED),
        left = fall(ms, 200f, RAISED),
        bolt = 1f - slide.transform(part(ms, 0f, BOLT_HOME.toFloat())),
    )

    /** The letter written the way a hand writes it: the ring, the bowl, then its two dots. */
    fun writing(ms: Float) = LockPose(
        right = fall(ms, 620f, 90f),
        left = fall(ms, 760f, 90f),
        ring = hand.transform(part(ms, 0f, 300f)),
        bowl = hand.transform(part(ms, 260f, 360f)),
        rightDot = ms >= 620f,
        leftDot = ms >= 760f,
    )
}

/**
 * The door of this window: how its lock stands, where it lies and the logo it folds into. The
 * screens that show the door ([Door]) share one, so an opening starts from what was on the screen.
 */
@Stable
class DoorState {
    var pose by mutableStateOf(LockPose())
        private set

    /** The vault is open under the door, which is folding away. The vault takes every touch already. */
    var opening by mutableStateOf(false)
        private set

    /** Since the opening began, in milliseconds. */
    private var openingMs by mutableStateOf(0f)

    /** The words on the door while it opens. */
    val words: Float get() = if (opening) (1f - openingMs / LockMotion.WORDS_FADE).coerceIn(0f, 1f) else 1f

    // Where things are, in the root's pixels. They stand still while the door opens.
    internal var area by mutableStateOf(Rect.Zero)
        private set
    internal var mark by mutableStateOf(Rect.Zero)
        private set
    private var logo by mutableStateOf<Rect?>(null)

    /** How many screens with the door on them are showing, and how many of those are the unlock screen. */
    internal var showing = 0
    internal var unlocking = 0

    /** The door that opens is the unlock screen's, whose words are still to fade. */
    var leaving = false
        private set

    /** Whether the person just locked the vault, so that the next door closes in front of them. */
    private var closing = false

    internal fun lieAt(bounds: Rect) {
        if (!opening) area = bounds
    }

    internal fun placeMark(bounds: Rect) {
        if (!opening) mark = bounds
    }

    internal fun placeLogo(bounds: Rect) {
        logo = bounds.takeIf { it.width > 0f }
    }

    /** The door as it lies now, on its way into the logo. */
    internal fun shape(): Rect = logo.let { if (it == null) area else lerp(area, it, pose.fold) }

    internal fun markNow(): Rect = logo.let { if (it == null) mark else lerp(mark, it, pose.fold) }

    /** Without a logo to fold into, the door fades instead. */
    internal val alpha: Float get() = if (logo == null) 1f - pose.fold else 1f

    internal fun outline(origin: Offset = Offset.Zero): Path {
        val lies = shape().translate(-origin)
        val corner = lies.minDimension * QaflMarkShape.CORNER * (pose.fold * 4f).coerceAtMost(1f)
        return Path().apply { addRoundRect(RoundRect(lies, CornerRadius(corner))) }
    }

    /** At rest: the bolt over both pins. */
    fun rest() {
        closing = false
        pose = LockPose()
    }

    /** Before the letter is written. */
    fun blank() {
        pose = LockMotion.writing(0f)
    }

    /** A lock that is still being made: the pins hang over the empty sockets. */
    fun hang() {
        pose = LockPose(right = LockMotion.RAISED, left = LockMotion.RAISED)
    }

    /** The person locks the vault. The door covers it in its first frame; the lock closes after that. */
    fun shut(still: Boolean) {
        closing = !still
        pose = if (still) LockPose() else LockMotion.closing(0f)
    }

    internal val closes: Boolean get() = closing

    /** True once after [shut]. */
    internal fun takeClosing(): Boolean = closing.also { closing = false }

    /** The vault is open. Returns whether there was a door in front of it, unlike when the app starts with it open. */
    internal fun beginOpening(still: Boolean): Boolean {
        val shut = showing > 0
        leaving = unlocking > 0
        openingMs = 0f
        opening = !still && shut && area.width > 0f
        if (opening) logo = null
        return shut
    }

    /** Ends the opening on the spot. */
    fun finish() {
        opening = false
    }

    private suspend fun run(total: Int, at: (Float) -> LockPose) {
        animate(0f, total.toFloat(), animationSpec = tween(total, easing = LinearEasing)) { ms, _ -> pose = at(ms) }
    }

    internal suspend fun open() {
        val from = pose
        run(LockMotion.OPENING) {
            openingMs = it
            LockMotion.opening(it, from)
        }
        finish()
    }

    internal suspend fun refuse() {
        val from = pose
        run(LockMotion.REFUSED) { LockMotion.refused(it, from) }
    }

    internal suspend fun close(onBolt: () -> Unit) {
        var home = false
        run(LockMotion.CLOSING) { ms ->
            if (ms >= LockMotion.BOLT_HOME && !home) {
                home = true
                onBolt()
            }
            LockMotion.closing(ms)
        }
    }

    internal suspend fun write() = run(LockMotion.WRITING, LockMotion::writing)

    /** Goes on until it is cancelled. */
    internal suspend fun waitForKey() {
        val turn: InfiniteRepeatableSpec<Float> = infiniteRepeatable(tween(LockMotion.WAITING, easing = LinearEasing))
        animate(0f, LockMotion.WAITING.toFloat(), animationSpec = turn) { ms, _ -> pose = LockMotion.waiting(ms) }
    }

    /** One pin of a lock that is being made drops into its socket, or is lifted out again. */
    internal suspend fun movePin(right: Boolean, home: Boolean, still: Boolean) {
        val from = if (right) pose.right else pose.left
        val target = if (home) 0f else LockMotion.RAISED
        if (from == target) return
        fun put(height: Float) {
            pose = if (right) pose.copy(right = height) else pose.copy(left = height)
        }
        if (still) return put(target)
        val total = if (home) LockMotion.PIN_FALL else LockMotion.PIN_RISE
        animate(0f, total.toFloat(), animationSpec = tween(total, easing = LinearEasing)) { ms, _ ->
            put(if (home) LockMotion.fall(ms, 0f, from) else LockMotion.rise(ms, 0f, target, from))
        }
        put(target)
    }
}

/**
 * For a screen that shows the door. [stand] says how its lock stands in the very first frame. The
 * screens are counted, so that an opening knows there is a door to open.
 */
@Composable
internal fun DoorShows(door: DoorState, unlock: Boolean = false, stand: DoorState.() -> Unit) {
    remember(door) { door.apply(stand) }
    DisposableEffect(door) {
        door.showing++
        if (unlock) door.unlocking++
        onDispose {
            door.showing--
            if (unlock) door.unlocking--
        }
    }
}

/** The door this window shares; a screen shown on its own (a test, a preview) has none. */
val LocalDoor = staticCompositionLocalOf<DoorState?> { null }

@Composable
fun rememberDoor(): DoorState = LocalDoor.current ?: remember { DoorState() }

/**
 * The deep green door with the lock on it, under [content]. The content leaves a place for the
 * lock with [DoorMarkPlace].
 */
@Composable
fun Door(door: DoorState, modifier: Modifier = Modifier, content: @Composable BoxScope.() -> Unit) {
    val colors = Qafl.door
    var origin by remember { mutableStateOf(Offset.Zero) }
    Box(
        modifier
            .onGloballyPositioned {
                val bounds = it.boundsInRoot()
                origin = bounds.topLeft
                door.lieAt(bounds)
            }
            .clipToBounds(),
    ) {
        // Its own layer, so a moving pin never redraws the wood.
        Box(
            Modifier
                .matchParentSize()
                .graphicsLayer { alpha = door.alpha }
                .drawBehind {
                    val green = lerp(colors.surface, colors.tile, door.pose.fold)
                    if (door.pose.fold > 0f) drawPath(door.outline(origin), green) else drawRect(green)
                },
        )
        Box(Modifier.matchParentSize().graphicsLayer { alpha = door.words }.lattice(colors.text.copy(alpha = 0.05f)))
        Box(
            Modifier
                .matchParentSize()
                .graphicsLayer { alpha = door.alpha }
                .drawBehind {
                    val pose = door.pose
                    val green = lerp(colors.surface, colors.tile, pose.fold)
                    val lock = door.markNow().translate(-origin)
                    val lies = door.shape().translate(-origin)
                    if (lock.width <= 0f) return@drawBehind
                    if (pose.fold > 0f) {
                        clipPath(door.outline(origin)) { drawLock(lock, lies, pose, colors, green) }
                    } else {
                        drawLock(lock, lies, pose, colors, green)
                    }
                }
                .clearAndSetSemantics { },
        )
        content()
    }
}

/** All of it, also the part that is scrolled away. */
private fun LayoutCoordinates.wholeInRoot() = Rect(positionInRoot(), size.toSize())

/** The place of the lock on a [Door]. Decorative: the words beside it say the state. */
@Composable
fun DoorMarkPlace(door: DoorState, height: Dp, modifier: Modifier = Modifier) {
    Spacer(modifier.size(height).onGloballyPositioned { door.placeMark(it.wholeInRoot()) }.clearAndSetSemantics { })
}

/** Marks the logo that the door folds into. While the door is on its way it is the logo, so this one waits. */
@Composable
fun Modifier.doorLogo(): Modifier {
    val door = LocalDoor.current ?: return this
    return onGloballyPositioned { door.placeLogo(it.wholeInRoot()) }.graphicsLayer { alpha = if (door.opening) 0f else 1f }
}

/**
 * The open vault over a door that is folding away: it is drawn only where the door has left, and it
 * has every touch from the first frame. The first one ends the motion and still does its own job.
 */
fun Modifier.outsideDoor(door: DoorState): Modifier = this
    .pointerInput(door) {
        awaitEachGesture {
            awaitFirstDown(requireUnconsumed = false, pass = PointerEventPass.Initial)
            door.finish()
        }
    }
    .drawWithContent {
        // Drawn from the start, also while nothing of it shows, so that no frame waits for the list later.
        if (door.opening) clipPath(door.outline(), ClipOp.Difference) { this@drawWithContent.drawContent() } else drawContent()
    }
