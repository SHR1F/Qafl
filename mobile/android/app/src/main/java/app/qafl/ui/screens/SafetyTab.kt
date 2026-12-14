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
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.layout.width
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import app.qafl.R
import app.qafl.ui.components.CalmNote
import app.qafl.ui.components.CountPill
import app.qafl.ui.components.CountdownRing
import app.qafl.ui.components.DirectionalIcon
import app.qafl.ui.components.GroupCard
import app.qafl.ui.components.QIcon
import app.qafl.ui.components.QaflIcons
import app.qafl.ui.components.RowDivider
import app.qafl.ui.components.SectionLabel
import app.qafl.ui.components.SoftIcon
import app.qafl.ui.components.tapRow
import app.qafl.ui.theme.Qafl

/** The four checks of the Safety tab (the same as the desktop's Watchtower). */
enum class SafetyCheck { Reused, Weak, NoCode, Expiring }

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

/** The Safety tab (MOBILE.md §5.5): score and what to fix, checked offline. */
@Composable
fun SafetyTab(state: SafetyTabState, onOpen: (SafetyCheck) -> Unit, bottomPadding: Dp) {
    val c = Qafl.colors
    val t = Qafl.type
    Column(
        Modifier
            .fillMaxSize()
            .background(c.screen)
            .statusBarsPadding()
            .verticalScroll(rememberScrollState())
            .padding(start = 20.dp, end = 20.dp, top = 20.dp, bottom = bottomPadding + 24.dp),
        verticalArrangement = Arrangement.spacedBy(16.dp),
    ) {
        Text(stringResource(R.string.tab_safety), style = t.largeTitle, color = c.text, modifier = Modifier.semantics { heading() })
        GroupCard {
            Row(
                Modifier.fillMaxWidth().padding(18.dp),
                verticalAlignment = Alignment.CenterVertically,
                horizontalArrangement = Arrangement.spacedBy(18.dp),
            ) {
                CountdownRing((state.score ?: 0) / 100f, c.accent, size = 88.dp, stroke = 7.dp)
                Column {
                    Text(
                        state.score?.toString() ?: "–",
                        style = t.largeTitle.copy(fontSize = 40.sp, lineHeight = 44.sp, letterSpacing = (-1).sp),
                        color = c.text,
                    )
                    val label = when {
                        state.checking -> stringResource(R.string.safety_checking)
                        state.score == null -> stringResource(R.string.safety_nothing_to_check)
                        state.toFix == 0 -> stringResource(R.string.safety_all_good, scoreWord(state.score))
                        else -> scoreWord(state.score) + " · " + pluralStringResource(R.plurals.things_to_fix, state.toFix, state.toFix)
                    }
                    Text(label, style = t.subtitle, color = c.textSecondary, modifier = Modifier.padding(top = 4.dp))
                }
            }
        }
        SectionLabel(stringResource(R.string.to_fix), Modifier.padding(top = 6.dp))
        GroupCard {
            val rows = listOf(
                Triple(SafetyCheck.Reused, QaflIcons.Repeat, R.string.check_reused),
                Triple(SafetyCheck.Weak, QaflIcons.Weak, R.string.check_weak),
                Triple(SafetyCheck.NoCode, QaflIcons.Timer, R.string.check_no_code),
                Triple(SafetyCheck.Expiring, QaflIcons.Clock, R.string.check_expiring),
            )
            rows.forEachIndexed { i, (check, icon, title) ->
                if (i > 0) RowDivider()
                CheckRow(check, icon, stringResource(title), state.counts[check] ?: 0, state.checking, onOpen)
            }
        }
        CalmNote(stringResource(R.string.safety_offline_note))
    }
}

@Composable
private fun CheckRow(check: SafetyCheck, icon: ImageVector, title: String, count: Int, checking: Boolean, onOpen: (SafetyCheck) -> Unit) {
    val c = Qafl.colors
    val t = Qafl.type
    val ok = count == 0
    val subtitle = if (checking) stringResource(R.string.safety_checking_row) else when (check) {
        SafetyCheck.Reused -> if (ok) stringResource(R.string.check_reused_ok) else pluralStringResource(R.plurals.check_reused_sub, count, count)
        SafetyCheck.Weak -> if (ok) stringResource(R.string.check_weak_ok) else stringResource(R.string.check_weak_sub)
        SafetyCheck.NoCode -> if (ok) stringResource(R.string.check_no_code_ok) else stringResource(R.string.check_no_code_sub)
        SafetyCheck.Expiring -> if (ok) stringResource(R.string.check_expiring_ok) else stringResource(R.string.check_expiring_sub)
    }
    Row(
        Modifier
            .fillMaxWidth()
            .then(if (ok || checking) Modifier else Modifier.tapRow(onClick = { onOpen(check) }))
            .testTag(safetyCheckTag(check))
            .heightIn(min = 68.dp)
            .padding(start = 14.dp, end = 6.dp, top = 8.dp, bottom = 8.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        SoftIcon(icon, if (ok) c.tint else c.attention, if (ok) c.tintText else c.attentionText)
        Column(Modifier.weight(1f)) {
            Text(title, style = t.bodyStrong, color = c.text)
            Text(subtitle, style = t.caption, color = c.textSecondary)
        }
        if (checking) {
            Spacer(Modifier.width(58.dp))
        } else if (ok) {
            Box(Modifier.size(width = 34.dp, height = 26.dp), contentAlignment = Alignment.Center) {
                CountPillIcon()
            }
            Spacer(Modifier.width(24.dp))
        } else {
            CountPill(count.toString(), c.attention, c.attentionText)
            Box(Modifier.size(width = 30.dp, height = 48.dp), contentAlignment = Alignment.Center) {
                DirectionalIcon(QaflIcons.Chevron, c.textSecondary, size = 18.dp)
            }
        }
    }
}

@Composable
private fun CountPillIcon() {
    val c = Qafl.colors
    Box(
        Modifier
            .size(width = 34.dp, height = 26.dp)
            .background(c.tint, androidx.compose.foundation.shape.RoundedCornerShape(13.dp)),
        contentAlignment = Alignment.Center,
    ) { QIcon(QaflIcons.Check, c.tintText, size = 14.dp) }
}

/** Test tag of a check's row on the Safety tab. */
fun safetyCheckTag(check: SafetyCheck) = "safety-check-${check.name}"
