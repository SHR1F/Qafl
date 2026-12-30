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

import androidx.compose.animation.core.Animatable
import androidx.compose.animation.core.LinearEasing
import androidx.compose.animation.core.RepeatMode
import androidx.compose.animation.core.animateDpAsState
import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.rememberInfiniteTransition
import androidx.compose.animation.core.tween
import androidx.compose.foundation.ExperimentalFoundationApi
import androidx.compose.foundation.background
import androidx.compose.foundation.combinedClickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.RowScope
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxHeight
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.LazyListScope
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.foundation.selection.selectable
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.ExperimentalComposeUiApi
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.geometry.CornerRadius
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.Color
import androidx.compose.ui.graphics.lerp
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.LocalWindowInfo
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.text.style.TextOverflow
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.LayoutDirection
import androidx.compose.ui.unit.dp
import androidx.compose.ui.util.lerp
import app.qafl.R
import app.qafl.core.ItemSummary
import app.qafl.ui.components.LetterTile
import app.qafl.ui.components.LockMotion
import app.qafl.ui.components.LtrText
import app.qafl.ui.components.NoteTone
import app.qafl.ui.components.QIcon
import app.qafl.ui.components.QaflIcons
import app.qafl.ui.components.QaflNote
import app.qafl.ui.components.STACK_FONT
import app.qafl.ui.components.SmallButton
import app.qafl.ui.components.focusRing
import app.qafl.ui.components.groupedRow
import app.qafl.ui.components.lattice
import app.qafl.ui.theme.Qafl

/** The checks of the Safety tab (the same as the desktop's, without the one that needs the internet). */
enum class SafetyCheck(
    /** Something is open because of it. The other two are worth a look, and their pins are not amber. */
    val urgent: Boolean,
) { Reused(true), Weak(true), Old(false), NoCode(false), Expiring(true) }

data class SafetyTabState(
    /** Items affected by each check. For Reused, every item that shares a password. */
    val counts: Map<SafetyCheck, Int> = emptyMap(),
    /** Items that need a new password, each counted once. */
    val toFix: Int = 0,
    /** True while the check still runs after unlock (it starts once the list is on screen). */
    val checking: Boolean = false,
    /** No item has a password yet. */
    val nothingToCheck: Boolean = false,
    /** The check that is open under the pins, and its items; Reused has a group for every shared password. */
    val check: SafetyCheck = SafetyCheck.Reused,
    val groups: List<List<ItemSummary>> = emptyList(),
    /** Items whose new password was used on the site and not confirmed yet. */
    val changing: List<ItemSummary> = emptyList(),
) {
    /** Every pin is home. */
    val clean: Boolean get() = !checking && counts.values.all { it == 0 }
}

/** The check that opens by itself: the most pressing one that found something. */
fun firstCheck(counts: Map<SafetyCheck, Int>): SafetyCheck =
    listOf(SafetyCheck.Reused, SafetyCheck.Weak, SafetyCheck.Expiring, SafetyCheck.NoCode, SafetyCheck.Old)
        .firstOrNull { (counts[it] ?: 0) > 0 } ?: SafetyCheck.Reused

class SafetyActions(
    val onCheck: (SafetyCheck) -> Unit,
    val onOpen: (ItemSummary) -> Unit,
    val onLongPress: (ItemSummary) -> Unit,
    /** Starts, or goes on with, the guided change. */
    val onChange: (ItemSummary) -> Unit,
    val onAddCode: (ItemSummary) -> Unit,
)

/**
 * The Safety tab (MOBILE.md §5.5): the vault as a lock. Every check is a pin; a raised one is still
 * open, and a tap on it shows its items under the lock, each with the button that closes it.
 */
@Composable
fun SafetyTab(state: SafetyTabState, actions: SafetyActions, bottomPadding: Dp) {
    val c = Qafl.colors
    val m = Qafl.metrics
    DoorSystemBars(navigation = false)
    Box(Modifier.fillMaxSize().background(c.screen)) {
        // Lazy: only the rows on screen exist, so a check with hundreds of items opens at once.
        LazyColumn(Modifier.fillMaxSize().testTag(SAFETY_LIST_TAG)) {
            item(key = "lock", contentType = "lock") { LockHead(state, actions.onCheck) }
            if (state.changing.isNotEmpty()) {
                itemsIndexed(state.changing, key = { i, item -> "changing:$i:${item.id}" }, contentType = { _, _ -> "changing" }) { _, item ->
                    ChangingNote(item, Modifier.padding(start = m.space16, end = m.space16, top = m.space16)) { actions.onChange(item) }
                }
            }
            when {
                state.checking -> Unit
                state.clean -> item(key = "clean", contentType = "clean") { CleanWords(state) }
                else -> checkItems(state, actions)
            }
            item(key = "foot", contentType = "foot") { WhereItRuns(Modifier.padding(bottom = bottomPadding + m.space24)) }
        }
        // The clock stays on the deep green while the list scrolls under it.
        Box(Modifier.fillMaxWidth().background(Qafl.door.surface).statusBarsPadding())
    }
}

/** Said until the person confirms or gives up: a new password may be in use on the site already. */
@Composable
internal fun ChangingNote(item: ItemSummary, modifier: Modifier = Modifier, onFinish: () -> Unit) = QaflNote(
    QaflIcons.Sync,
    stringResource(R.string.changing_title, item.title.ifBlank { stringResource(R.string.untitled) }),
    stringResource(R.string.changing_body),
    modifier,
    tone = NoteTone.Attention,
    onClick = onFinish,
)

@Composable
private fun LockHead(state: SafetyTabState, onCheck: (SafetyCheck) -> Unit) {
    val door = Qafl.door
    val t = Qafl.type
    val m = Qafl.metrics
    val open = state.toFix > 0
    // Five names would not fit beside each other in large text: the pins become lines.
    val large = LocalDensity.current.fontScale >= STACK_FONT
    Column(Modifier.fillMaxWidth().background(door.surface).statusBarsPadding().padding(top = m.space12)) {
        Text(
            when {
                state.checking -> stringResource(R.string.safety_checking)
                state.nothingToCheck -> stringResource(R.string.safety_nothing_to_check)
                open -> pluralStringResource(R.plurals.safety_open, state.toFix, state.toFix)
                state.clean -> stringResource(R.string.safety_closed)
                else -> stringResource(R.string.safety_nothing_urgent)
            },
            style = t.hero,
            color = door.text,
            modifier = Modifier.padding(horizontal = m.space20).semantics { heading() }.testTag(SAFETY_HEAD_TAG),
        )
        Text(
            stringResource(
                when {
                    state.checking -> R.string.safety_checking_sub
                    state.nothingToCheck -> R.string.safety_nothing_sub
                    state.clean -> R.string.safety_closed_sub
                    large -> R.string.safety_lines_sub
                    else -> R.string.safety_pins_sub
                },
            ),
            style = t.bodySmall,
            color = door.soft,
            modifier = Modifier.padding(start = m.space20, end = m.space20, top = m.space2),
        )
        if (large) CheckLines(state, onCheck) else Pins(state, onCheck)
    }
}

@Composable
private fun checkName(check: SafetyCheck): String = stringResource(
    when (check) {
        SafetyCheck.Reused -> R.string.pin_reused
        SafetyCheck.Weak -> R.string.pin_weak
        SafetyCheck.Old -> R.string.pin_old
        SafetyCheck.NoCode -> R.string.pin_no_code
        SafetyCheck.Expiring -> R.string.pin_expiring
    },
)

/** What a pin is for TalkBack: "Reused, 2 items". */
@Composable
private fun checkWords(check: SafetyCheck, count: Int): String =
    checkName(check) + ", " + if (count == 0) stringResource(R.string.pin_home) else pluralStringResource(R.plurals.items_count, count, count)

/** The five pins over the bolt. Level with it, a pin is home; above it, its check found something. */
@OptIn(ExperimentalComposeUiApi::class)
@Composable
private fun Pins(state: SafetyTabState, onCheck: (SafetyCheck) -> Unit) {
    val door = Qafl.door
    val m = Qafl.metrics
    val still = Qafl.reducedMotion
    // The bolt slides over the pins when the last one is home, and only then: not on every visit.
    val bolt = remember { Animatable(if (state.clean && !state.nothingToCheck) 1f else 0f) }
    val shut = state.clean && !state.nothingToCheck
    // A phone on its side is low: shorter pins leave room for what they found.
    val low = with(LocalDensity.current) { LocalWindowInfo.current.containerSize.height.toDp() } < LOW_WINDOW
    LaunchedEffect(shut) {
        val to = if (shut) 1f else 0f
        if (still || !shut) bolt.snapTo(to) else bolt.animateTo(to, tween(BOLT_MS, delayMillis = LockMotion.PIN_FALL, easing = LockMotion.settle))
    }
    val lift = if (state.checking && !still) pinsAtWork() else null
    Box(Modifier.fillMaxWidth().height(if (low) m.pinsHeightLow else m.pinsHeight).lattice(door.text.copy(alpha = 0.05f))) {
        Box(
            Modifier
                .align(Alignment.BottomCenter)
                .fillMaxWidth()
                .padding(bottom = m.pinsBoltBottom)
                .height(m.pinsBolt)
                .drawBehind {
                    drawRect(door.raised)
                    val w = size.width * bolt.value
                    drawRect(door.pin, Offset(if (layoutDirection == LayoutDirection.Rtl) size.width - w else 0f, 0f), Size(w, size.height))
                },
        )
        Row(Modifier.fillMaxSize().padding(horizontal = m.space6)) {
            for ((i, check) in SafetyCheck.entries.withIndex()) {
                PinColumn(check, state, low, homeOnBolt = { bolt.value }, lift = lift?.let { { it(i) } }, onCheck)
            }
        }
    }
}

@Composable
private fun RowScope.PinColumn(
    check: SafetyCheck,
    state: SafetyTabState,
    low: Boolean,
    homeOnBolt: () -> Float,
    lift: (() -> Float)?,
    onCheck: (SafetyCheck) -> Unit,
) {
    val door = Qafl.door
    val c = Qafl.colors
    val t = Qafl.type
    val m = Qafl.metrics
    val count = state.counts[check] ?: 0
    val selected = !state.checking && !state.clean && state.check == check
    val words = checkWords(check, count)
    val color = if (count > 0 && check.urgent) c.lamp else door.pin
    // Up to three problems lift a pin higher; it sinks when they are gone.
    val up by animateDpAsState(
        if (count == 0) 0.dp else if (low) m.space8 + m.space6 * minOf(3, count) else m.space18 + m.space14 * minOf(3, count),
        tween(if (Qafl.reducedMotion) 0 else LockMotion.PIN_FALL, easing = LockMotion.settle),
        label = "pin",
    )
    Box(
        Modifier
            .weight(1f)
            .fillMaxHeight()
            .focusRing(m.radiusInput)
            .selectable(selected = selected, enabled = !state.checking && !state.nothingToCheck, role = Role.Tab) { onCheck(check) }
            .testTag(safetyCheckTag(check))
            .clearAndSetSemantics { contentDescription = words },
        contentAlignment = Alignment.BottomCenter,
    ) {
        Column(
            Modifier.padding(bottom = m.pinsBoltBottom + m.space10),
            horizontalAlignment = Alignment.CenterHorizontally,
            verticalArrangement = Arrangement.spacedBy(m.space4),
        ) {
            if (count > 0 && !state.checking) Text(count.toString(), style = t.screenTitle, color = color)
            Spacer(
                Modifier.size(m.pinWidth, m.pinHome + up).drawBehind {
                    // Under the closed bolt a pin is a small round end, in the colour of the door.
                    val shut = homeOnBolt()
                    val raise = (lift?.invoke() ?: 0f) * (if (low) m.space10 else m.space18).toPx()
                    val end = m.space20.toPx()
                    val w = lerp(size.width, end, shut)
                    val h = lerp(size.height + raise, end, shut)
                    val foot = lerp(size.height, size.height - (m.pinHome.toPx() - end) / 2f, shut)
                    drawRoundRect(lerp(color, door.surface, shut), Offset((size.width - w) / 2f, foot - h), Size(w, h), CornerRadius(w / 2f))
                },
            )
        }
        Text(
            checkName(check),
            style = if (selected) t.tabActive else t.tab,
            color = if (selected) door.text else door.soft,
            textAlign = TextAlign.Center,
            maxLines = 1,
            overflow = TextOverflow.Ellipsis,
            modifier = Modifier.padding(bottom = m.space20),
        )
        if (selected) {
            Box(
                Modifier
                    .width(m.space40)
                    .height(m.space6)
                    .clip(RoundedCornerShape(topStart = m.space6, topEnd = m.space6))
                    .background(c.screen),
            )
        }
    }
}

/** The pins take turns rising and falling while the passwords are checked. */
@Composable
private fun pinsAtWork(): (Int) -> Float {
    val clock = rememberInfiniteTransition(label = "pins")
    val ms by clock.animateFloat(0f, WORK_MS.toFloat(), infiniteRepeatable(tween(WORK_MS, easing = LinearEasing), RepeatMode.Restart), label = "ms")
    return { i ->
        val at = (ms - i * WORK_MS / 5f + WORK_MS) % WORK_MS
        if (at < WORK_UP_MS) LockMotion.rise(at, 0f, 1f) else LockMotion.fall(at, WORK_UP_MS, 1f).coerceAtLeast(0f)
    }
}

/** The checks as lines of the door, for large text: five names would not fit beside each other. */
@Composable
private fun CheckLines(state: SafetyTabState, onCheck: (SafetyCheck) -> Unit) {
    val door = Qafl.door
    val c = Qafl.colors
    val t = Qafl.type
    val m = Qafl.metrics
    Column(Modifier.padding(horizontal = m.space16, vertical = m.space16), verticalArrangement = Arrangement.spacedBy(m.rowGap)) {
        for (check in SafetyCheck.entries) {
            val count = state.counts[check] ?: 0
            val selected = !state.checking && !state.clean && state.check == check
            val words = checkWords(check, count)
            Row(
                Modifier
                    .fillMaxWidth()
                    .focusRing(m.radiusIconButton)
                    .clip(RoundedCornerShape(m.radiusIconButton))
                    .background(if (selected) door.raised else Color.Transparent)
                    .selectable(selected = selected, enabled = !state.checking && !state.nothingToCheck, role = Role.Tab) { onCheck(check) }
                    .testTag(safetyCheckTag(check))
                    .clearAndSetSemantics { contentDescription = words }
                    .heightIn(min = m.minTouchTarget)
                    .padding(horizontal = m.space14, vertical = m.space8),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(m.space12),
            ) {
                Text(checkName(check), style = t.bodyStrong, color = door.text, modifier = Modifier.weight(1f))
                if (count > 0) {
                    Text(count.toString(), style = t.bodyStrong, color = if (check.urgent) c.lamp else door.pin)
                } else if (!state.checking) {
                    QIcon(QaflIcons.Check, door.pin)
                }
            }
        }
    }
}

/** The items of the open check. */
private fun LazyListScope.checkItems(state: SafetyTabState, actions: SafetyActions) {
    val check = state.check
    val count = state.counts[check] ?: 0
    item(key = "title:$check", contentType = "title") {
        val m = Qafl.metrics
        val (title, body) = when (check) {
            SafetyCheck.Reused -> R.string.check_reused to R.string.check_reused_explain
            SafetyCheck.Weak -> R.string.check_weak to R.string.check_weak_explain
            SafetyCheck.Old -> R.string.check_old to R.string.check_old_explain
            SafetyCheck.NoCode -> R.string.check_no_code to R.string.check_no_code_explain
            SafetyCheck.Expiring -> R.string.check_expiring to R.string.check_expiring_explain
        }
        val fine = when (check) {
            SafetyCheck.Reused -> R.string.check_reused_ok
            SafetyCheck.Weak -> R.string.check_weak_ok
            SafetyCheck.Old -> R.string.check_old_ok
            SafetyCheck.NoCode -> R.string.check_no_code_ok
            SafetyCheck.Expiring -> R.string.check_expiring_ok
        }
        Column(Modifier.padding(start = m.space20, end = m.space20, top = m.space20, bottom = m.space12), verticalArrangement = Arrangement.spacedBy(m.space4)) {
            Text(stringResource(if (count == 0) fine else title), style = Qafl.type.screenTitle, color = Qafl.colors.text, modifier = Modifier.semantics { heading() })
            if (count > 0) Text(stringResource(body), style = Qafl.type.subtitle, color = Qafl.colors.textSecondary)
        }
    }
    state.groups.forEachIndexed { g, group ->
        if (g > 0) item(key = "gap$g", contentType = "gap") { Spacer(Modifier.height(Qafl.metrics.space14)) }
        itemsIndexed(group, key = { i, item -> safetyRowKey(g, i, item.id) }, contentType = { _, _ -> "row" }) { i, item ->
            val act = if (check == SafetyCheck.NoCode) actions.onAddCode else actions.onChange
            SafetyRow(
                item,
                stringResource(if (check == SafetyCheck.NoCode) R.string.add_code else R.string.fix),
                // One filled green on the page: the first thing to do.
                main = g == 0 && i == 0,
                onOpen = { actions.onOpen(item) },
                onLongPress = { actions.onLongPress(item) },
                onAct = { act(item) },
                Modifier
                    .padding(horizontal = Qafl.metrics.space16)
                    .groupedRow(i == 0, i == group.lastIndex, Qafl.colors.card)
                    .testTag(safetyRowTag(g, i)),
            )
        }
    }
}

@OptIn(ExperimentalFoundationApi::class)
@Composable
private fun SafetyRow(item: ItemSummary, action: String, main: Boolean, onOpen: () -> Unit, onLongPress: () -> Unit, onAct: () -> Unit, modifier: Modifier) {
    val c = Qafl.colors
    val t = Qafl.type
    val m = Qafl.metrics
    val large = LocalDensity.current.fontScale >= STACK_FONT
    val title = item.title.ifBlank { stringResource(R.string.untitled) }
    val button: @Composable () -> Unit = {
        SmallButton(action, onAct, Modifier.semantics { contentDescription = "$action, $title" }, primary = main)
    }
    Column(
        modifier
            .fillMaxWidth()
            .focusRing(m.radiusRow)
            .combinedClickable(role = Role.Button, onLongClickLabel = stringResource(R.string.more_actions), onLongClick = onLongPress, onClick = onOpen)
            .padding(start = m.space16, end = m.space14, top = m.space10, bottom = m.space10),
        verticalArrangement = Arrangement.spacedBy(m.space8),
    ) {
        Row(
            Modifier.fillMaxWidth().heightIn(min = m.minTouchTarget),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(m.space14),
        ) {
            LetterTile(item.tileLetter, item.tileHue.toInt())
            Column(Modifier.weight(1f)) {
                Text(title, style = t.bodyStrong, color = c.text, maxLines = 2, overflow = TextOverflow.Ellipsis)
                if (item.subtitle.isNotEmpty()) {
                    if (item.subtitleIsLtr) LtrText(item.subtitle, t.caption, c.textSecondary) else Text(item.subtitle, style = t.caption, color = c.textSecondary, maxLines = 1, overflow = TextOverflow.Ellipsis)
                }
            }
            if (!large) button()
        }
        if (large) button()
    }
}

@Composable
private fun CleanWords(state: SafetyTabState) {
    val c = Qafl.colors
    val m = Qafl.metrics
    if (state.nothingToCheck) return
    Column(
        Modifier.fillMaxWidth().padding(horizontal = m.space32, vertical = m.space40),
        horizontalAlignment = Alignment.CenterHorizontally,
        verticalArrangement = Arrangement.spacedBy(m.space8),
    ) {
        Box(Modifier.size(m.space68).clip(CircleShape).background(c.tint), contentAlignment = Alignment.Center) {
            QIcon(QaflIcons.ShieldOk, c.tintText, size = m.space32)
        }
        Text(stringResource(R.string.safety_all_locked), style = Qafl.type.screenTitle, color = c.text, textAlign = TextAlign.Center)
        Text(stringResource(R.string.safety_all_locked_sub), style = Qafl.type.subtitle, color = c.textSecondary, textAlign = TextAlign.Center)
    }
}

@Composable
private fun WhereItRuns(modifier: Modifier) {
    val c = Qafl.colors
    val m = Qafl.metrics
    Row(
        modifier.fillMaxWidth().padding(start = m.space20, end = m.space20, top = m.space20),
        horizontalArrangement = Arrangement.spacedBy(m.space8),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        QIcon(QaflIcons.Shield, c.textSecondary, size = m.iconSmall)
        Text(stringResource(R.string.safety_offline_note), style = Qafl.type.caption, color = c.textSecondary)
    }
}

private const val BOLT_MS = 420

/** Lower than any phone held upright. */
private val LOW_WINDOW = 480.dp
private const val WORK_MS = 1000
private const val WORK_UP_MS = 240f

const val SAFETY_HEAD_TAG = "safety-head"
const val SAFETY_LIST_TAG = "safety-list"

/** Test tag of a check's pin on the Safety tab. */
fun safetyCheckTag(check: SafetyCheck) = "safety-check-${check.name}"

/** The test tag of row [index] in group [group] of the open check. */
fun safetyRowTag(group: Int, index: Int) = "safety-row-$group-$index"

/**
 * The lazy key of a Safety row: unique even when the same item is listed in two groups,
 * or twice in one (a vault with a repeated item id).
 */
fun safetyRowKey(group: Int, index: Int, id: String) = "g$group:$index:$id"
