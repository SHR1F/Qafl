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

import androidx.compose.foundation.background
import androidx.compose.foundation.clickable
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
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.derivedStateOf
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.stateDescription
import androidx.compose.ui.unit.Dp
import app.qafl.R
import app.qafl.ui.components.HeaderButton
import app.qafl.ui.components.LetterTile
import app.qafl.ui.components.LogoIsland
import app.qafl.ui.components.LtrText
import app.qafl.ui.components.QaflButton
import app.qafl.ui.components.QaflHaptic
import app.qafl.ui.components.QaflIcons
import app.qafl.ui.components.STACK_FONT
import app.qafl.ui.components.SearchField
import app.qafl.ui.components.TimeBar
import app.qafl.ui.components.focusRing
import app.qafl.ui.components.groupedRow
import app.qafl.ui.components.rememberQaflHaptics
import app.qafl.ui.theme.Qafl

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
    /** The first codes are being worked out: nothing is said about an empty list yet. */
    val loading: Boolean = false,
    /** The item whose code was copied a moment ago. */
    val copied: String? = null,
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

/** The period most rows have: the one the header counts down. A row with another one counts for itself. */
fun sharedPeriod(rows: List<CodeRowUi>): Int =
    rows.groupingBy { it.code.period.coerceAtLeast(1) }.eachCount().maxWithOrNull(compareBy({ it.value }, { -it.key }))?.key ?: 30

/** Search is there when the list is longer than a screen, or in use. */
private const val SEARCH_FROM = 8

/**
 * The Codes tab (MOBILE.md §5.4): every one-time code, large, in one list with one line of time
 * above it. A row is the button that copies it. The codes change at once, all together.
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
    val m = Qafl.metrics
    val haptic = rememberQaflHaptics()
    val rows = state.rows
    val shared = remember(rows) { sharedPeriod(rows) }
    val keys = remember(rows) { rowKeys(rows.map { it.id }) }
    val empty = rows.isEmpty() && state.query.isEmpty()
    Column(Modifier.fillMaxSize().background(c.screen).statusBarsPadding()) {
        CodesHeader(state, if (rows.isEmpty()) null else shared, onScan)
        LazyColumn(
            Modifier.weight(1f).fillMaxWidth().testTag(CODES_LIST_TAG),
            contentPadding = PaddingValues(start = m.space16, end = m.space16, top = m.space4, bottom = bottomPadding + m.space24),
        ) {
            if (rows.size >= SEARCH_FROM || state.query.isNotEmpty()) {
                item(key = "search", contentType = "search") {
                    SearchField(state.query, onQuery, stringResource(R.string.search_codes), Modifier.padding(bottom = m.space14))
                }
            }
            if (rows.isEmpty() && !state.loading) {
                item(key = "empty", contentType = "empty") {
                    if (empty) {
                        EmptyCard(stringResource(R.string.codes_empty_title), stringResource(R.string.codes_empty_body)) {
                            if (state.canScan) {
                                QaflButton(stringResource(R.string.scan_code), onScan, Modifier.padding(top = m.space16), icon = QaflIcons.Qr)
                            }
                        }
                    } else {
                        EmptyCard(stringResource(R.string.search_no_results, state.query), null)
                    }
                }
            }
            itemsIndexed(rows, key = { i, _ -> keys[i] }, contentType = { _, _ -> "code" }) { i, row ->
                CodeRow(
                    row = row,
                    nowMillis = state.nowMillis,
                    generatedAtSec = state.generatedAtSec,
                    copied = state.copied == row.id,
                    ownTime = row.code.period.coerceAtLeast(1) != shared,
                    onCopy = {
                        haptic(QaflHaptic.Tick)
                        onCopy(row)
                    },
                    modifier = Modifier.groupedRow(i == 0, i == rows.lastIndex, if (state.copied == row.id) c.tint else c.card),
                )
            }
        }
    }
}

/** The name of the page, when the codes change, and the way to add one. A message takes the place of the first two. */
@Composable
private fun CodesHeader(state: CodesTabState, period: Int?, onScan: () -> Unit) {
    val c = Qafl.colors
    val t = Qafl.type
    val m = Qafl.metrics
    Column(Modifier.padding(bottom = m.space8)) {
        Row(
            Modifier.fillMaxWidth().padding(start = m.space8, end = m.space8, top = m.space4),
            verticalAlignment = Alignment.CenterVertically,
        ) {
            LogoIsland(null, {}, Modifier.weight(1f)) {
                Text(
                    stringResource(R.string.tab_codes),
                    style = t.hero,
                    color = c.text,
                    modifier = Modifier.weight(1f).padding(start = m.space12, top = m.space4, bottom = m.space4).semantics { heading() },
                )
                if (period != null) NewIn(state, period, Modifier.padding(horizontal = m.space8))
            }
            if (state.canScan) HeaderButton(QaflIcons.Qr, stringResource(R.string.scan_code), onScan)
        }
        if (period != null) {
            val ending by remember(state.nowMillis, state.rows, period) { derivedStateOf { remaining(state, period) <= CODE_ENDING_S } }
            TimeBar(
                { state.nowMillis?.let { codeProgress(it(), period) } ?: (remaining(state, period).toFloat() / period) },
                if (ending) c.attentionText else c.accent,
                Modifier.padding(horizontal = m.space20, vertical = m.space4),
            )
        } else if (state.loading || state.query.isNotEmpty()) {
            // Its place is kept, so the search field doesn't jump when nothing matches.
            Spacer(Modifier.height(m.timeBarHeight + m.space4 * 2))
        }
    }
}

private fun remaining(state: CodesTabState, period: Int): Int =
    state.nowMillis?.let { remainingSeconds(it(), period) } ?: state.rows.first { it.code.period.coerceAtLeast(1) == period }.code.remaining

/** "New in 12 s", read once a second and not once a frame. Amber in the last five, when a copy gives the next code. */
@Composable
private fun NewIn(state: CodesTabState, period: Int, modifier: Modifier = Modifier) {
    val seconds by remember(state.nowMillis, state.rows, period) { derivedStateOf { remaining(state, period) } }
    val c = Qafl.colors
    Text(
        stringResource(R.string.code_new_in, seconds),
        style = Qafl.type.caption,
        color = if (seconds <= CODE_ENDING_S) c.attentionText else c.textSecondary,
        modifier = modifier,
    )
}

@Composable
private fun CodeRow(
    row: CodeRowUi,
    nowMillis: (() -> Long)?,
    generatedAtSec: Long?,
    copied: Boolean,
    ownTime: Boolean,
    onCopy: () -> Unit,
    modifier: Modifier,
) {
    val c = Qafl.colors
    val t = Qafl.type
    val m = Qafl.metrics
    val period = row.code.period.coerceAtLeast(1)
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
    val done = stringResource(R.string.copied)
    Box(modifier) {
        Row(
            Modifier
                .fillMaxWidth()
                .focusRing(m.radiusRow)
                .clickable(role = Role.Button, onClickLabel = stringResource(R.string.copy_code), onClick = onCopy)
                .then(if (copied) Modifier.semantics { stateDescription = done } else Modifier)
                .heightIn(min = m.codeRowHeight)
                .padding(horizontal = m.space18, vertical = m.space12)
                .testTag(codeCardTag(row.id)),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(m.space14),
        ) {
            if (LocalDensity.current.fontScale < STACK_FONT) LetterTile(row.tileLetter, row.tileHue)
            Column(Modifier.weight(1f)) {
                Row(horizontalArrangement = Arrangement.spacedBy(m.space8)) {
                    Text(row.name, style = t.caption, color = c.textSecondary, modifier = Modifier.weight(1f, fill = false))
                    if (copied) Text(done, style = t.label, color = c.tintText)
                    if (ownTime && !copied) OwnTime(row, nowMillis)
                }
                LtrText(shown, t.codeList, c.text, maxLines = 2)
            }
        }
        if (ownTime) {
            TimeBar(
                { nowMillis?.let { codeProgress(it(), period) } ?: (row.code.remaining.toFloat() / period) },
                c.accent,
                Modifier.align(Alignment.BottomCenter).padding(horizontal = m.space18).padding(bottom = m.space6),
            )
        }
    }
}

@Composable
private fun OwnTime(row: CodeRowUi, nowMillis: (() -> Long)?) {
    val state = remember(row, nowMillis) { CodesTabState(listOf(row), nowMillis = nowMillis) }
    NewIn(state, row.code.period.coerceAtLeast(1))
}

const val CODES_LIST_TAG = "codes-list"
fun codeCardTag(id: String) = "code-card-$id"
