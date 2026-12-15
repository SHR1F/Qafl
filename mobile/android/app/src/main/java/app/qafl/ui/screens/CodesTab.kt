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
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.itemsIndexed
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.derivedStateOf
import androidx.compose.runtime.getValue
import androidx.compose.runtime.remember
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.font.FontWeight
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import app.qafl.R
import app.qafl.ui.components.CountdownRing
import app.qafl.ui.components.EmptyState
import app.qafl.ui.components.LetterTile
import app.qafl.ui.components.LtrText
import app.qafl.ui.components.QaflIcons
import app.qafl.ui.components.RowDivider
import app.qafl.ui.components.SearchField
import app.qafl.ui.components.SquareIconButton
import app.qafl.ui.components.groupedRow
import app.qafl.ui.components.tapRow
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

/** The Codes tab (MOBILE.md §5.4): every one-time code, a replacement for an authenticator app. */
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
    LazyColumn(
        Modifier.fillMaxSize().background(c.screen).statusBarsPadding(),
        contentPadding = PaddingValues(start = 20.dp, end = 20.dp, top = 20.dp, bottom = bottomPadding + 96.dp),
    ) {
        item(key = "title") {
            Row(Modifier.fillMaxWidth(), verticalAlignment = Alignment.Bottom) {
                Text(
                    stringResource(R.string.tab_codes),
                    style = t.largeTitle,
                    color = c.text,
                    modifier = Modifier.weight(1f).semantics { heading() },
                )
                if (state.canScan) SquareIconButton(QaflIcons.Scan, stringResource(R.string.scan_code), onScan)
            }
            Spacer(Modifier.height(6.dp))
            Text(stringResource(R.string.codes_hint), style = t.subtitle, color = c.textSecondary)
            Spacer(Modifier.height(16.dp))
        }
        item(key = "search") {
            SearchField(state.query, onQuery, stringResource(R.string.search_codes), height = 48.dp)
            Spacer(Modifier.height(16.dp))
        }
        if (state.rows.isEmpty()) {
            item(key = "empty") {
                if (state.query.isEmpty()) {
                    EmptyState(stringResource(R.string.codes_empty_title), stringResource(R.string.codes_empty_body))
                } else {
                    EmptyState(stringResource(R.string.search_no_results, state.query), null)
                }
            }
        }
        itemsIndexed(state.rows, key = { _, row -> row.id }) { index, row ->
            CodeRowItem(
                row = row,
                nowMillis = state.nowMillis,
                generatedAtSec = state.generatedAtSec,
                first = index == 0,
                last = index == state.rows.lastIndex,
                showDivider = index > 0,
                onCopy = { onCopy(row) },
            )
        }
        item(key = "end") { Box(Modifier.width(1.dp)) }
    }
}

@Composable
private fun CodeRowItem(
    row: CodeRowUi,
    nowMillis: (() -> Long)?,
    generatedAtSec: Long?,
    first: Boolean,
    last: Boolean,
    showDivider: Boolean,
    onCopy: () -> Unit,
) {
    val c = Qafl.colors
    val t = Qafl.type
    val period = row.code.period.coerceAtLeast(1)
    val ending by remember(row, nowMillis) {
        derivedStateOf {
            val rem = if (nowMillis != null) remainingSeconds(nowMillis(), period) else row.code.remaining
            rem <= 5
        }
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
    Column(Modifier.groupedRow(first, last, c.card, c.hairline)) {
        if (showDivider) RowDivider()
        Row(
            Modifier
                .fillMaxWidth()
                .tapRow(onClick = onCopy, label = stringResource(R.string.copy_code))
                .heightIn(min = 76.dp)
                .padding(start = 14.dp, end = 14.dp, top = 8.dp, bottom = 8.dp),
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(12.dp),
        ) {
            LetterTile(row.tileLetter, row.tileHue)
            Column(Modifier.weight(1f)) {
                Text(row.name, style = t.caption.copy(fontSize = 14.sp), color = c.textSecondary, maxLines = 1)
                LtrText(shown, t.codeList.copy(fontWeight = FontWeight.Medium), if (ending) c.attentionText else c.text)
            }
            LiveCountdownRing(row.code, nowMillis)
        }
    }
}

@Composable
private fun LiveCountdownRing(code: CodeUi, nowMillis: (() -> Long)?) {
    val c = Qafl.colors
    val period = code.period.coerceAtLeast(1)
    val now = nowMillis?.invoke()
    val progress = if (now != null) codeProgress(now, period) else code.remaining.toFloat() / period
    val remaining = if (now != null) remainingSeconds(now, period) else code.remaining
    CountdownRing(
        progress,
        if (remaining <= 5) c.attentionText else c.accent,
        label = remaining.toString(),
    )
}
