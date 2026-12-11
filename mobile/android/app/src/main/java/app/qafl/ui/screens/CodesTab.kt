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

data class CodesTabState(val rows: List<CodeRowUi>, val query: String = "", val canScan: Boolean = false)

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
            val ending = row.code.remaining <= 5
            val shown = row.code.code
            Column(Modifier.groupedRow(index == 0, index == state.rows.lastIndex, c.card, c.hairline)) {
                if (index > 0) RowDivider()
                Row(
                    Modifier
                        .fillMaxWidth()
                        .tapRow(onClick = { onCopy(row) }, label = stringResource(R.string.copy_code))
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
                    CountdownRing(
                        row.code.remaining.toFloat() / row.code.period.coerceAtLeast(1),
                        if (ending) c.attentionText else c.accent,
                        label = row.code.remaining.toString(),
                    )
                }
            }
        }
        item(key = "end") { Box(Modifier.width(1.dp)) }
    }
}
