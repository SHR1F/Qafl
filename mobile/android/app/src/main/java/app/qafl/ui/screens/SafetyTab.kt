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
import androidx.compose.animation.core.animateFloat
import androidx.compose.animation.core.infiniteRepeatable
import androidx.compose.animation.core.rememberInfiniteTransition
import androidx.compose.animation.core.tween
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.Dp
import app.qafl.R
import app.qafl.ui.components.DirectionalIcon
import app.qafl.ui.components.QIcon
import app.qafl.ui.components.QaflIcons
import app.qafl.ui.components.focusRing
import app.qafl.ui.theme.Qafl

/** The checks of the Safety tab (the same as the desktop's Watchtower, plus Old). */
enum class SafetyCheck { Reused, Weak, Old, NoCode, Expiring }

data class SafetyTabState(
    /** 0–100, or null when no item has a password to check. */
    val score: Int?,
    val toFix: Int,
    /** Items affected by each check. For Reused, every item that shares a password. */
    val counts: Map<SafetyCheck, Int>,
    /** True while the check still runs after unlock (it starts once the list is on screen). */
    val checking: Boolean = false,
)

@Composable
fun scoreWord(score: Int): String = stringResource(
    when {
        score >= 90 -> R.string.score_excellent
        score >= 75 -> R.string.score_good
        score >= 50 -> R.string.score_fair
        else -> R.string.score_needs_work
    },
)

/**
 * The Safety tab (spec §1.4, polish guide): shown at once, checked in the background. A score
 * ring with the number inside (an indeterminate sweep while checking), one line on what it is
 * based on, then a card per check with a big count, a sentence and "Show items".
 */
@Composable
fun SafetyTab(state: SafetyTabState, onOpen: (SafetyCheck) -> Unit, bottomPadding: Dp) {
    val c = Qafl.colors
    val t = Qafl.type
    val m = Qafl.metrics
    Column(
        Modifier
            .fillMaxSize()
            .background(c.screen)
            .statusBarsPadding()
            .verticalScroll(rememberScrollState())
            .padding(start = m.space16, end = m.space16, top = m.space16, bottom = bottomPadding + m.space24),
        verticalArrangement = Arrangement.spacedBy(m.space12),
    ) {
        Text(
            stringResource(R.string.tab_safety),
            style = t.largeTitle,
            color = c.text,
            modifier = Modifier.padding(start = m.space4, bottom = m.space8).semantics { heading() },
        )
        ScoreCard(state)
        val checks = listOf(
            Triple(SafetyCheck.Reused, QaflIcons.Repeat, R.string.check_reused),
            Triple(SafetyCheck.Weak, QaflIcons.Weak, R.string.check_weak),
            Triple(SafetyCheck.Old, QaflIcons.Clock, R.string.check_old),
            Triple(SafetyCheck.NoCode, QaflIcons.Timer, R.string.check_no_code),
            Triple(SafetyCheck.Expiring, QaflIcons.Clock, R.string.check_expiring),
        )
        for ((check, icon, title) in checks) {
            CheckCard(check, icon, stringResource(title), state.counts[check] ?: 0, state.checking, onOpen)
        }
    }
}

@Composable
private fun ScoreCard(state: SafetyTabState) {
    val c = Qafl.colors
    val t = Qafl.type
    val m = Qafl.metrics
    val shape = RoundedCornerShape(m.radiusCard)
    Column(
        Modifier
            .fillMaxWidth()
            .clip(shape)
            .background(c.card)
            .border(m.borderThin, c.hairline, shape)
            .padding(horizontal = m.space20, vertical = m.space24)
            .testTag(SAFETY_SCORE_TAG),
        horizontalAlignment = Alignment.CenterHorizontally,
    ) {
        ScoreRing(state.score, state.checking)
        val label = when {
            state.checking -> stringResource(R.string.safety_checking)
            state.score == null -> stringResource(R.string.safety_nothing_to_check)
            state.toFix == 0 -> stringResource(R.string.safety_all_good, scoreWord(state.score))
            else -> scoreWord(state.score) + " · " + pluralStringResource(R.plurals.things_to_fix, state.toFix, state.toFix)
        }
        Text(label, style = t.bodyStrong, color = c.text, textAlign = TextAlign.Center, modifier = Modifier.padding(top = m.space14))
        Text(
            stringResource(R.string.safety_explain),
            style = t.caption,
            color = c.textSecondary,
            textAlign = TextAlign.Center,
            modifier = Modifier.padding(top = m.space6),
        )
    }
}

/** The score ring: sweeps once to the score on first show (600 ms), spins while checking. */
@Composable
private fun ScoreRing(score: Int?, checking: Boolean) {
    val c = Qafl.colors
    val m = Qafl.metrics
    val reduced = Qafl.reducedMotion
    val target = (score ?: 0) / 100f
    // Saved, so the sweep plays on the first show only, not on every tab switch.
    val swept = rememberSaveable { booleanArrayOf(false) }
    val sweep = remember { Animatable(if (swept[0] || reduced) target else 0f) }
    LaunchedEffect(target, checking) {
        if (checking) return@LaunchedEffect
        if (swept[0] || reduced) sweep.snapTo(target) else sweep.animateTo(target, tween(SWEEP_MS))
        swept[0] = true
    }
    // The spinner only exists while checking, so a finished ring costs no frames.
    val angle = if (checking && !reduced) spinAngle() else 0f
    val size = m.tileSizeLarge + m.space24
    Box(
        Modifier
            .size(size)
            .drawBehind {
                val w = m.space8.toPx()
                val inset = w / 2
                val d = this.size.minDimension - 2 * inset
                drawArc(c.hairline, 0f, 360f, false, Offset(inset, inset), Size(d, d), style = Stroke(w))
                if (checking) {
                    val start = angle - 90f
                    drawArc(c.accent, start, 90f, false, Offset(inset, inset), Size(d, d), style = Stroke(w, cap = StrokeCap.Round))
                } else {
                    drawArc(c.accent, -90f, 360f * sweep.value, false, Offset(inset, inset), Size(d, d), style = Stroke(w, cap = StrokeCap.Round))
                }
            },
        contentAlignment = Alignment.Center,
    ) {
        Text(if (checking || score == null) "–" else score.toString(), style = Qafl.type.stat, color = c.text)
    }
}

@Composable
private fun spinAngle(): Float {
    val spin = rememberInfiniteTransition(label = "checking")
    val angle by spin.animateFloat(0f, 360f, infiniteRepeatable(tween(SPIN_MS, easing = LinearEasing), RepeatMode.Restart), label = "angle")
    return angle
}

@Composable
private fun CheckCard(
    check: SafetyCheck,
    icon: ImageVector,
    title: String,
    count: Int,
    checking: Boolean,
    onOpen: (SafetyCheck) -> Unit,
) {
    val c = Qafl.colors
    val t = Qafl.type
    val m = Qafl.metrics
    val ok = count == 0
    val sentence = if (checking) stringResource(R.string.safety_checking_row) else when (check) {
        SafetyCheck.Reused -> if (ok) stringResource(R.string.check_reused_ok) else pluralStringResource(R.plurals.check_reused_sub, count, count)
        SafetyCheck.Weak -> if (ok) stringResource(R.string.check_weak_ok) else stringResource(R.string.check_weak_sub)
        SafetyCheck.Old -> if (ok) stringResource(R.string.check_old_ok) else stringResource(R.string.check_old_sub)
        SafetyCheck.NoCode -> if (ok) stringResource(R.string.check_no_code_ok) else stringResource(R.string.check_no_code_sub)
        SafetyCheck.Expiring -> if (ok) stringResource(R.string.check_expiring_ok) else stringResource(R.string.check_expiring_sub)
    }
    val shape = RoundedCornerShape(m.radiusCard)
    val canOpen = !ok && !checking
    Column(
        Modifier
            .fillMaxWidth()
            .focusRing(m.radiusCard)
            .clip(shape)
            .background(c.card)
            .border(m.borderThin, c.hairline, shape)
            .then(if (canOpen) Modifier.clickable(role = Role.Button, onClickLabel = stringResource(R.string.show_items)) { onOpen(check) } else Modifier)
            .testTag(safetyCheckTag(check)),
    ) {
        Row(
            Modifier.fillMaxWidth().padding(start = m.space16, end = m.space16, top = m.space16, bottom = m.space14),
            verticalAlignment = Alignment.Top,
            horizontalArrangement = Arrangement.spacedBy(m.space14),
        ) {
            Column(Modifier.weight(1f)) {
                Text(
                    if (checking) "–" else count.toString(),
                    style = t.stat,
                    color = c.text,
                )
                Text(title, style = t.bodyStrong, color = c.text, modifier = Modifier.padding(top = m.space2))
                Text(sentence, style = t.caption, color = c.textSecondary, modifier = Modifier.padding(top = m.space2))
            }
            Box(
                Modifier.size(m.softIconCircle).clip(CircleShape).background(if (ok || checking) c.tint else c.attention),
                contentAlignment = Alignment.Center,
            ) { QIcon(icon, if (ok || checking) c.tintText else c.attentionText, size = m.iconSmall) }
        }
        if (!checking) {
            Box(Modifier.fillMaxWidth().padding(horizontal = m.space16).height(m.borderThin).background(c.hairline))
            Row(
                Modifier.fillMaxWidth().heightIn(min = m.minTouchTarget).padding(horizontal = m.space16),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(m.space8),
            ) {
                if (ok) {
                    QIcon(QaflIcons.Check, c.tintText, size = m.iconSmall)
                    Text(stringResource(R.string.all_good), style = t.bodySmallStrong, color = c.tintText, modifier = Modifier.weight(1f))
                } else {
                    Text(stringResource(R.string.show_items), style = t.bodySmallStrong, color = c.tintText, modifier = Modifier.weight(1f))
                    DirectionalIcon(QaflIcons.Chevron, c.tintText, size = m.iconSmall)
                }
            }
        }
    }
}

private const val SWEEP_MS = 600
private const val SPIN_MS = 1100

const val SAFETY_SCORE_TAG = "safety-score"

/** Test tag of a check's card on the Safety tab. */
fun safetyCheckTag(check: SafetyCheck) = "safety-check-${check.name}"
