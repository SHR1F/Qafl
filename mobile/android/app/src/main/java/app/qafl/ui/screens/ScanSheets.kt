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

import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.padding
import androidx.compose.runtime.Composable
import androidx.compose.runtime.Immutable
import androidx.compose.ui.Modifier
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import app.qafl.R
import app.qafl.ui.components.GroupCard
import app.qafl.ui.components.LetterTile
import app.qafl.ui.components.LineRow
import app.qafl.ui.components.QaflChip
import app.qafl.ui.components.SheetButtons
import app.qafl.ui.components.SheetTitle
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

/** What a scan found: each code and where it goes, an item that is there already or a new one (MOBILE.md §5.4). */
@OptIn(ExperimentalLayoutApi::class)
@Composable
fun ScanResultContent(
    codes: List<ScanCodeUi>,
    saving: Boolean,
    onToggle: (Int) -> Unit,
    onAdd: () -> Unit,
    onCancel: () -> Unit,
) {
    val m = Qafl.metrics
    SheetTitle(pluralStringResource(R.plurals.scan_found, codes.size, codes.size), stringResource(R.string.scan_found_note))
    GroupCard {
        codes.forEachIndexed { index, code ->
            val suggested = code.suggestedTitle
            Column(Modifier.fillMaxWidth()) {
                LineRow(
                    code.issuer.ifEmpty { code.account },
                    detail = when {
                        suggested == null -> stringResource(R.string.scan_will_be_new)
                        code.issuer.isNotEmpty() -> code.account
                        else -> null
                    },
                    lead = { LetterTile(code.tileLetter, code.tileHue) },
                )
                if (suggested != null) {
                    FlowRow(
                        Modifier.padding(start = m.space18, end = m.space18, bottom = m.space10),
                        horizontalArrangement = Arrangement.spacedBy(m.space8),
                    ) {
                        QaflChip(stringResource(R.string.scan_add_to, suggested), code.toSuggested, role = Role.RadioButton, onField = true) {
                            if (!code.toSuggested) onToggle(index)
                        }
                        QaflChip(stringResource(R.string.scan_new_item), !code.toSuggested, role = Role.RadioButton, onField = true) {
                            if (code.toSuggested) onToggle(index)
                        }
                    }
                }
            }
        }
    }
    SheetButtons(
        pluralStringResource(R.plurals.scan_add_codes, codes.size, codes.size),
        onAdd,
        other = stringResource(R.string.cancel),
        onOther = onCancel,
        enabled = !saving,
        loading = saving,
    )
}
