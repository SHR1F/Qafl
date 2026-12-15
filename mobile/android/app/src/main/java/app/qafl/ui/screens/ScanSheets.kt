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
import androidx.compose.foundation.border
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.selection.selectable
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.Immutable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.unit.dp
import androidx.compose.ui.unit.sp
import app.qafl.R
import app.qafl.ui.components.LetterTile
import app.qafl.ui.components.LtrText
import app.qafl.ui.components.QIcon
import app.qafl.ui.components.QaflButton
import app.qafl.ui.components.QaflIcons
import app.qafl.ui.components.focusRing
import app.qafl.ui.theme.Qafl

/** One code read from a QR code, and where it will go. */
@Immutable
data class ScanCodeUi(
    val issuer: String,
    val account: String,
    val tileLetter: String,
    val tileHue: Int,
    /** An existing item to add it to, when one has the same name and no code. */
    val suggestedTitle: String?,
    val toSuggested: Boolean,
)

/** What a scan found: each code, with "add to the item" or "new item" (MOBILE.md §5.4). */
@Composable
fun ScanResultContent(
    codes: List<ScanCodeUi>,
    saving: Boolean,
    onToggle: (Int) -> Unit,
    onAdd: () -> Unit,
    onCancel: () -> Unit,
) {
    val c = Qafl.colors
    val t = Qafl.type
    Text(
        pluralStringResource(R.plurals.scan_found, codes.size, codes.size),
        style = t.sheetTitle,
        color = c.text,
        modifier = Modifier.padding(horizontal = 4.dp).semantics { heading() },
    )
    Text(
        stringResource(R.string.scan_found_note),
        style = t.caption.copy(fontSize = 14.sp),
        color = c.textSecondary,
        modifier = Modifier.padding(horizontal = 4.dp, vertical = 4.dp),
    )
    Column(Modifier.padding(top = 8.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
        codes.forEachIndexed { index, code ->
            Column(
                Modifier
                    .fillMaxWidth()
                    .clip(RoundedCornerShape(18.dp))
                    .background(c.card)
                    .border(1.dp, c.hairline, RoundedCornerShape(18.dp))
                    .padding(14.dp),
                verticalArrangement = Arrangement.spacedBy(10.dp),
            ) {
                Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(12.dp)) {
                    LetterTile(code.tileLetter, code.tileHue)
                    Column(Modifier.weight(1f)) {
                        Text(code.issuer.ifEmpty { code.account }, style = t.bodyStrong, color = c.text, maxLines = 1)
                        if (code.issuer.isNotEmpty() && code.account.isNotEmpty()) {
                            LtrText(code.account, t.caption, c.textSecondary)
                        }
                    }
                }
                if (code.suggestedTitle != null) {
                    Row(horizontalArrangement = Arrangement.spacedBy(8.dp)) {
                        Choice(stringResource(R.string.scan_add_to, code.suggestedTitle), code.toSuggested, Modifier.weight(1f)) {
                            if (!code.toSuggested) onToggle(index)
                        }
                        Choice(stringResource(R.string.scan_new_item), !code.toSuggested, Modifier.weight(1f)) {
                            if (code.toSuggested) onToggle(index)
                        }
                    }
                } else {
                    Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(6.dp)) {
                        QIcon(QaflIcons.Plus, c.tintText, size = 16.dp)
                        Text(stringResource(R.string.scan_will_be_new), style = t.caption, color = c.tintText)
                    }
                }
            }
        }
    }
    Row(Modifier.padding(top = 12.dp), horizontalArrangement = Arrangement.spacedBy(10.dp)) {
        QaflButton(stringResource(R.string.cancel), onCancel, Modifier.weight(1f), primary = false)
        QaflButton(
            pluralStringResource(R.plurals.scan_add_codes, codes.size, codes.size),
            onAdd,
            Modifier.weight(1f),
            enabled = !saving,
        )
    }
}

@Composable
private fun Choice(text: String, selected: Boolean, modifier: Modifier, onClick: () -> Unit) {
    val c = Qafl.colors
    Row(
        modifier
            .focusRing(Qafl.metrics.radiusSquareButton)
            .clip(RoundedCornerShape(14.dp))
            .background(if (selected) c.tint else c.card)
            .border(if (selected) 2.dp else 1.dp, if (selected) c.accent else c.hairline, RoundedCornerShape(14.dp))
            .selectable(selected = selected, role = Role.RadioButton, onClick = onClick)
            .heightIn(min = 48.dp)
            .padding(horizontal = 10.dp, vertical = 8.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(6.dp),
    ) {
        if (selected) QIcon(QaflIcons.Check, c.tintText, size = 16.dp)
        Text(text, style = Qafl.type.caption.copy(fontSize = 14.sp), color = if (selected) c.tintText else c.text, maxLines = 2)
    }
}
