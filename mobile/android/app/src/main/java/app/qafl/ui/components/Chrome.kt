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
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.defaultMinSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.offset
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.selection.selectable
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.Stable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import androidx.compose.runtime.staticCompositionLocalOf
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawWithCache
import androidx.compose.ui.draw.shadow
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.BlendMode
import androidx.compose.ui.graphics.Brush
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.CompositingStrategy
import androidx.compose.ui.graphics.graphicsLayer
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.LiveRegionMode
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.liveRegion
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.SpanStyle
import androidx.compose.ui.text.buildAnnotatedString
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.text.style.TextDecoration
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.text.withStyle
import androidx.compose.ui.unit.dp
import app.qafl.R
import app.qafl.ui.theme.DefaultQaflMetrics
import app.qafl.ui.theme.Qafl
import app.qafl.ui.theme.motionDurationMs
import kotlinx.coroutines.CoroutineScope
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch

/** The four tabs (MOBILE.md §4). */
enum class Tab { Vault, Codes, Safety, Settings }

const val SETTINGS_TAB_BADGE_TAG = "settings-tab-badge"
const val SAFETY_TAB_BADGE_TAG = "safety-tab-badge"

/** The bottom bar: four tabs, the active one with a tint pill behind its icon. [safetyCount]: how many items Safety asks to look at. */
@Composable
fun QaflNavBar(selected: Tab, settingsBadge: Boolean = false, safetyCount: Int = 0, onSelect: (Tab) -> Unit) {
    val c = Qafl.colors
    val m = Qafl.metrics
    val badgeDesc = stringResource(R.string.update_badge_description)
    val safetyDesc = pluralStringResource(R.plurals.need_attention, safetyCount, safetyCount)
    val items = listOf(
        Triple(Tab.Vault, QaflIcons.Vault, R.string.tab_vault),
        Triple(Tab.Codes, QaflIcons.Timer, R.string.tab_codes),
        Triple(Tab.Safety, QaflIcons.ShieldOk, R.string.tab_safety),
        Triple(Tab.Settings, QaflIcons.Gear, R.string.tab_settings),
    )
    // The bar is the screen's own colour; the page above it is cut off, with no line (DESIGN.md §18).
    Row(
        Modifier
            .fillMaxWidth()
            .background(c.container)
            .navigationBarsPadding()
            .padding(horizontal = m.space8, vertical = m.space6),
    ) {
        for ((tab, icon, label) in items) {
            val on = tab == selected
            val labelText = stringResource(label)
            val more = when {
                tab == Tab.Settings && settingsBadge -> badgeDesc
                tab == Tab.Safety && safetyCount > 0 -> safetyDesc
                else -> null
            }
            Column(
                Modifier
                    .weight(1f)
                    .heightIn(min = m.navItemHeight)
                    .focusRing(m.radiusInput)
                    .clip(RoundedCornerShape(m.radiusInput))
                    .selectable(selected = on, role = Role.Tab) { onSelect(tab) }
                    .then(if (more != null) Modifier.semantics { contentDescription = "$labelText, $more" } else Modifier)
                    .padding(vertical = m.space4),
                horizontalAlignment = Alignment.CenterHorizontally,
                verticalArrangement = Arrangement.spacedBy(m.space4),
            ) {
                Box(
                    Modifier
                        .size(width = m.navPillWidth, height = m.navPillHeight)
                        .clip(CircleShape)
                        .background(if (on) c.tint else Color.Transparent),
                    contentAlignment = Alignment.Center,
                ) {
                    QIcon(icon, if (on) c.tintText else c.textSecondary, size = m.iconNav)
                    if (tab == Tab.Settings && settingsBadge) {
                        Box(
                            Modifier
                                .align(Alignment.Center)
                                .offset(x = 11.dp, y = (-9).dp)
                                .size(9.dp)
                                .clip(CircleShape)
                                .background(c.accent)
                                .border(1.5.dp, if (on) c.tint else c.container, CircleShape)
                                .testTag(SETTINGS_TAB_BADGE_TAG),
                        )
                    }
                    if (tab == Tab.Safety && safetyCount > 0) {
                        CountBadge(safetyCount, Modifier.align(Alignment.Center).offset(x = 15.dp, y = (-8).dp).testTag(SAFETY_TAB_BADGE_TAG))
                    }
                }
                Text(
                    labelText,
                    style = if (on) Qafl.type.tabActive else Qafl.type.tab,
                    color = if (on) c.text else c.textSecondary,
                    maxLines = 1,
                    overflow = TextOverflow.Ellipsis,
                )
            }
        }
    }
}

/** An amber number: something there is yours to look at. Its size doesn't follow the text size; TalkBack reads it with the tab. */
@Composable
private fun CountBadge(count: Int, modifier: Modifier = Modifier) {
    val c = Qafl.colors
    val size = with(LocalDensity.current) { 11.dp.toSp() }
    Box(
        modifier
            .defaultMinSize(minWidth = 18.dp, minHeight = 18.dp)
            .clip(CircleShape)
            .background(c.lamp)
            .padding(horizontal = 5.dp)
            .clearAndSetSemantics { },
        contentAlignment = Alignment.Center,
    ) {
        Text(if (count > 99) "99+" else count.toString(), fontSize = size, lineHeight = size, fontWeight = FontWeight.Bold, color = c.onLamp, maxLines = 1)
    }
}

/** Which part of the logo moves while it tells a message (DESIGN.md §14.2). */
enum class Told { Note, Saved }

/** The one thing a message offers ("Undo"). */
class ToastAction(val label: String, val onClick: () -> Unit)

/** What the app says for a moment: "✓ Code copied · clears in 30 s". */
data class ToastMessage(
    val text: String,
    val detail: String? = null,
    val id: Long = System.nanoTime(),
    val isError: Boolean = false,
    val told: Told = Told.Note,
    val action: ToastAction? = null,
) {
    /** Short enough to come out of the logo; an error or a long sentence keeps the pill at the bottom. */
    val fitsLogo: Boolean get() = !isError && text.length + (detail?.length ?: 0) + (action?.label?.length ?: 0) <= LOGO_MESSAGE_MAX
}

private const val LOGO_MESSAGE_MAX = 40
private const val MESSAGE_MS = 2600L
private const val MESSAGE_WITH_ACTION_MS = 6000L

/** One message at a time, told beside the logo ([LogoIsland]) or, where there is none, at the bottom ([QaflToast]). */
@Stable
class ToastState(private val scope: CoroutineScope) {
    var current by mutableStateOf<ToastMessage?>(null)
        private set
    private var hide: Job? = null

    /** How long a message stays: some people asked Android for more time to read, or to press what it offers. */
    internal var stay: (ms: Long, hasAction: Boolean) -> Long = { ms, _ -> ms }

    /** How many logos on the screen can tell a message. */
    internal var logos by mutableIntStateOf(0)

    /** The message for the bottom of the screen: the one no logo tells. */
    val atBottom: ToastMessage? get() = current?.takeUnless { logos > 0 && it.fitsLogo }

    fun show(text: String, detail: String? = null, isError: Boolean = false, told: Told = Told.Note, action: ToastAction? = null) {
        current = ToastMessage(text, detail, isError = isError, told = told, action = action)
        hide?.cancel()
        hide = scope.launch {
            delay(stay(if (action != null) MESSAGE_WITH_ACTION_MS else MESSAGE_MS, action != null))
            current = null
        }
    }

    fun dismiss() {
        hide?.cancel()
        current = null
    }
}

/** The messages of this window, for the logo in a screen's header. */
val LocalToasts = staticCompositionLocalOf<ToastState?> { null }

/** The toast: a pill above the bottom bar, fading in and out in 120 ms (instant under reduced motion). */
@Composable
fun QaflToast(message: ToastMessage?, modifier: Modifier = Modifier) {
    val c = Qafl.colors
    val m = Qafl.metrics
    val duration = motionDurationMs(m.motionToastMs, Qafl.reducedMotion)
    AnimatedVisibility(
        visible = message != null,
        enter = fadeIn(tween(duration)),
        exit = fadeOut(tween(duration)),
        modifier = modifier.padding(horizontal = m.space16),
    ) {
        val msg = message ?: return@AnimatedVisibility
        val shape = RoundedCornerShape(m.radiusToast)
        Row(
            Modifier
                .shadow(m.toastElevation, shape, ambientColor = c.shadow, spotColor = c.shadow)
                .clip(shape)
                .background(c.toast)
                .heightIn(min = m.toastHeight)
                .padding(start = m.space16, end = m.space20, top = m.space8, bottom = m.space8)
                .semantics { liveRegion = LiveRegionMode.Polite },
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(m.space8),
        ) {
            QIcon(if (msg.isError) QaflIcons.ShieldWarn else QaflIcons.Check, c.toastText, size = m.iconSmall)
            val combined = buildAnnotatedString {
                withStyle(SpanStyle(color = c.toastText, fontWeight = Qafl.type.bodySmallStrong.fontWeight)) {
                    append(msg.text)
                }
                if (msg.detail != null) {
                    withStyle(SpanStyle(color = c.toastDetail, fontWeight = Qafl.type.bodySmall.fontWeight)) {
                        append(" · ")
                        append(msg.detail)
                    }
                }
            }
            Text(combined, style = Qafl.type.bodySmall, modifier = Modifier.weight(1f, fill = false))
            val action = msg.action
            if (action != null) {
                Text(
                    action.label,
                    style = Qafl.type.bodySmallStrong,
                    color = c.toastText,
                    textDecoration = TextDecoration.Underline,
                    modifier = Modifier
                        .focusRing(m.radiusIconButton)
                        .clip(RoundedCornerShape(m.radiusIconButton))
                        .clickable(role = Role.Button, onClick = action.onClick)
                        .padding(horizontal = m.space8, vertical = m.space6),
                )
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
        .drawWithCache {
            val metrics = DefaultQaflMetrics
            val cell = metrics.latticeCell.toPx()
            val bar = metrics.latticeBar.toPx()
            val bead = metrics.latticeBead.toPx()
            val spindleLong = metrics.latticeSpindleLong.toPx()
            val spindleShort = metrics.latticeSpindleShort.toPx()
            val height = size.height * fadeHeightFraction
            if (size.width <= 0f || height <= 0f) {
                return@drawWithCache onDrawWithContent { drawContent() }
            }
            // DstIn alpha mask: opaque for the top quarter, then fading out to transparent.
            val fadeMask = Brush.verticalGradient(
                0f to Color.Black,
                0.25f to Color.Black,
                1f to Color.Transparent,
                startY = 0f,
                endY = height.coerceAtLeast(1f),
            )
            onDrawWithContent {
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
                drawRect(fadeMask, blendMode = BlendMode.DstIn)
                drawContent()
            }
        }

/** A labelled icon square (Safety rows, settings rows). */
@Composable
fun SoftIcon(icon: ImageVector, background: Color, tint: Color) {
    val m = Qafl.metrics
    Box(
        Modifier.size(m.softIcon).clip(RoundedCornerShape(m.radiusIconButton)).background(background),
        contentAlignment = Alignment.Center,
    ) { QIcon(icon, tint) }
}

