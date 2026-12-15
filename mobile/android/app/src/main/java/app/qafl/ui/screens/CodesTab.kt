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

import androidx.compose.animation.Crossfade
import androidx.compose.animation.core.tween
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.items
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.derivedStateOf
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.draw.drawBehind
import androidx.compose.ui.geometry.Offset
import androidx.compose.ui.geometry.Size
import androidx.compose.ui.graphics.StrokeCap
import androidx.compose.ui.graphics.drawscope.Stroke
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.unit.Dp
import app.qafl.R
import app.qafl.ui.components.LetterTile
import app.qafl.ui.components.LtrText
import app.qafl.ui.components.QIcon
import app.qafl.ui.components.QaflHaptic
import app.qafl.ui.components.QaflIcons
import app.qafl.ui.components.SearchField
import app.qafl.ui.components.focusRing
import app.qafl.ui.components.rememberQaflHaptics
import app.qafl.ui.components.tapRow
import app.qafl.ui.theme.Qafl
import app.qafl.ui.theme.motionDurationMs
import kotlinx.coroutines.delay

/** One row of Codes: the item name small, the code large. */
data class CodeRowUi(
    val id: String,
    /** "GitHub · sara.k": the title and, when it helps, the account. */
    val name: String,
    val tileLetter: String,
    val tileHue: Int,
    val code: CodeUi,
)

data class CodesTabState(
    val rows: List<CodeRowUi>,
    val query: String = "",
    val canScan: Boolean = false,
    /**
     * Live wall-clock time provider (ms) for cheap per-frame progress updates without
     * recomputing FFI codes. Null in static previews/screenshots (uses [CodeUi.remaining]).
     */
    val nowMillis: (() -> Long)? = null,
    /** Unix second when [rows] were computed, for seamless rollover to [CodeUi.next]. */
    val generatedAtSec: Long? = null,
)

/** Remaining whole seconds in the current TOTP period at [nowMillis], in `1..periodSec`. */
fun remainingSeconds(nowMillis: Long, periodSec: Int): Int {
    val period = periodSec.coerceAtLeast(1).toLong()
    val nowSec = Math.floorDiv(nowMillis, 1000L)
    return (period - Math.floorMod(nowSec, period)).toInt()
}

/** Smooth remaining fraction in `(0f, 1f]` of the current TOTP period at [nowMillis]. */
fun codeProgress(nowMillis: Long, periodSec: Int): Float {
    val periodMs = periodSec.coerceAtLeast(1).toLong() * 1000L
    val elapsedMs = Math.floorMod(nowMillis, periodMs)
    return (periodMs - elapsedMs).toFloat() / periodMs.toFloat()
}

/**
 * Earliest Unix second at which any row in [rows] enters its next TOTP period after
 * [generatedAtSec] (normally once every 30 s). Returns 0 when [rows] is empty.
 */
fun nextCodeBoundarySec(rows: List<CodeRowUi>, generatedAtSec: Long): Long {
    if (rows.isEmpty()) return 0L
    var soonest = Long.MAX_VALUE
    for (row in rows) {
        val period = row.code.period.coerceAtLeast(1).toLong()
        val boundary = (Math.floorDiv(generatedAtSec, period) + 1L) * period
        if (boundary < soonest) soonest = boundary
    }
    return soonest
}

/**
 * The Codes tab (MOBILE.md §5.4, polish guide C): every one-time code on its own card, the
 * code large and grouped ("482 913"), with a ring that runs down smoothly. A tap copies the
 * code with a light tick and the ring turns into a check for 1.2 s. In the last five seconds
 * the code and ring turn amber; the next code only fades in when its period starts.
 */
@Composable
fun CodesTab(
    state: CodesTabState,
    onQuery: (String) -> Unit,
    onCopy: (CodeRowUi) -> Unit,
    onScan: () -> Unit,
    bottomPadding: Dp,
) {
    val c = Qafl.colors
    val t = Qafl.type
    val m = Qafl.metrics
    val haptic = rememberQaflHaptics()
    var copied by remember { mutableStateOf<String?>(null) }
    LaunchedEffect(copied) {
        if (copied != null) {
            delay(COPY_CHECK_MS)
            copied = null
        }
    }
    LazyColumn(
        Modifier.fillMaxSize().background(c.screen).statusBarsPadding().testTag(CODES_LIST_TAG),
        contentPadding = PaddingValues(start = m.space16, end = m.space16, top = m.space8, bottom = bottomPadding + m.space40),
        verticalArrangement = Arrangement.spacedBy(m.space10),
    ) {
        item(key = "title", contentType = "title") {
            Column {
                Row(
                    Modifier.fillMaxWidth().padding(start = m.space4, top = m.space8),
                    verticalAlignment = Alignment.CenterVertically,
                ) {
                    Text(
                        stringResource(R.string.tab_codes),
                        style = t.largeTitle,
                        color = c.text,
                        modifier = Modifier.weight(1f).semantics { heading() },
                    )
                    if (state.canScan) RoundButton(QaflIcons.Scan, stringResource(R.string.scan_code), onScan)
                }
                Text(
                    stringResource(R.string.codes_hint),
                    style = t.subtitle,
                    color = c.textSecondary,
                    modifier = Modifier.padding(start = m.space4, top = m.space4, bottom = m.space16),
                )
                SearchField(state.query, onQuery, stringResource(R.string.search_codes))
                Spacer(Modifier.height(m.space6))
            }
        }
        if (state.rows.isEmpty()) {
            item(key = "empty", contentType = "empty") {
                if (state.query.isEmpty()) {
                    EmptyCard(QaflIcons.Timer, stringResource(R.string.codes_empty_title), stringResource(R.string.codes_empty_body))
                } else {
                    EmptyCard(QaflIcons.Search, stringResource(R.string.search_no_results, state.query), null)
                }
            }
        }
        items(state.rows, key = { it.id }, contentType = { "code" }) { row ->
            CodeCard(
                row = row,
                nowMillis = state.nowMillis,
                generatedAtSec = state.generatedAtSec,
                copied = copied == row.id,
                onCopy = {
                    haptic(QaflHaptic.Tick)
                    copied = row.id
                    onCopy(row)
                },
            )
        }
    }
}

@Composable
private fun CodeCard(
    row: CodeRowUi,
    nowMillis: (() -> Long)?,
    generatedAtSec: Long?,
    copied: Boolean,
    onCopy: () -> Unit,
) {
    val c = Qafl.colors
    val t = Qafl.type
    val m = Qafl.metrics
    val period = row.code.period.coerceAtLeast(1)
    // Read once a second, not once a frame: only the ring below redraws every frame.
    val remaining by remember(row, nowMillis) {
        derivedStateOf { if (nowMillis != null) remainingSeconds(nowMillis(), period) else row.code.remaining }
    }
    val shown by remember(row, nowMillis, generatedAtSec) {
        derivedStateOf {
            if (nowMillis != null && generatedAtSec != null) {
                val p = period.toLong()
                val stepNow = Math.floorDiv(Math.floorDiv(nowMillis(), 1000L), p)
                val stepGen = Math.floorDiv(generatedAtSec, p)
                if (stepNow == stepGen + 1L) row.code.next else row.code.code
            } else {
                row.code.code
            }
        }
    }
    val ending = remaining <= ENDING_SECONDS
    val shape = RoundedCornerShape(m.radiusCard)
    Row(
        Modifier
            .fillMaxWidth()
            .focusRing(m.radiusCard)
            .clip(shape)
            .background(c.card)
            .border(m.borderThin, c.hairline, shape)
            .tapRow(onClick = onCopy, label = stringResource(R.string.copy_code))
            .heightIn(min = m.choiceHeight)
            .padding(start = m.space16, end = m.space12, top = m.space12, bottom = m.space12)
            .testTag(codeCardTag(row.id)),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(m.space14),
    ) {
        LetterTile(row.tileLetter, row.tileHue)
        Column(Modifier.weight(1f)) {
            Text(row.name, style = t.caption, color = c.textSecondary, maxLines = 1)
            Crossfade(
                targetState = shown,
                animationSpec = tween(motionDurationMs(m.motionCardMs, Qafl.reducedMotion)),
                label = "code",
            ) { code ->
                LtrText(code, t.codeLarge, if (ending) c.attentionText else c.text)
            }
        }
        Box(Modifier.size(m.minTouchTarget), contentAlignment = Alignment.Center) {
            if (copied) {
                Box(
                    Modifier
                        .size(m.countdownRing)
                        .clip(CircleShape)
                        .background(c.tint),
                    contentAlignment = Alignment.Center,
                ) { QIcon(QaflIcons.Check, c.tintText, size = m.iconSmall) }
            } else {
                SmoothRing(row.code, nowMillis, remaining, ending)
            }
        }
    }
}

/**
 * The countdown ring: the arc follows the clock every frame in the draw phase only (no
 * recomposition), and the seconds label changes once a second.
 */
@Composable
private fun SmoothRing(code: CodeUi, nowMillis: (() -> Long)?, remaining: Int, ending: Boolean) {
    val c = Qafl.colors
    val m = Qafl.metrics
    val period = code.period.coerceAtLeast(1)
    val color = if (ending) c.attentionText else c.accent
    val track = c.hairline
    Box(
        Modifier
            .size(m.countdownRing)
            .drawBehind {
                val w = m.ringStroke.toPx()
                val inset = w / 2
                val diameter = size.minDimension - 2 * inset
                val fraction = if (nowMillis != null) codeProgress(nowMillis(), period) else code.remaining.toFloat() / period
                drawArc(track, 0f, 360f, false, Offset(inset, inset), Size(diameter, diameter), style = Stroke(w))
                drawArc(color, -90f, 360f * fraction.coerceIn(0f, 1f), false, Offset(inset, inset), Size(diameter, diameter), style = Stroke(w, cap = StrokeCap.Round))
            },
        contentAlignment = Alignment.Center,
    ) {
        Text(remaining.toString(), style = Qafl.type.micro, color = c.text)
    }
}

private const val ENDING_SECONDS = 5
private const val COPY_CHECK_MS = 1200L

const val CODES_LIST_TAG = "codes-list"
fun codeCardTag(id: String) = "code-card-$id"
