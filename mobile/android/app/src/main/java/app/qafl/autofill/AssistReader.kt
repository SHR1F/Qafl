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

package app.qafl.autofill

import android.app.assist.AssistStructure
import android.view.View
import android.view.autofill.AutofillId

/** Turns the framework's view tree into [FieldNode]s for [FormParser]. */
object AssistReader {
    fun read(structure: AssistStructure): List<FieldNode<AutofillId>> {
        val out = mutableListOf<FieldNode<AutofillId>>()
        for (i in 0 until structure.windowNodeCount) {
            visit(structure.getWindowNodeAt(i).rootViewNode, true, null, out)
        }
        return out
    }

    private fun visit(
        node: AssistStructure.ViewNode,
        parentVisible: Boolean,
        parentDomain: String?,
        out: MutableList<FieldNode<AutofillId>>,
    ) {
        val visible = parentVisible && node.visibility == View.VISIBLE
        val domain = node.webDomain?.takeIf { it.isNotBlank() } ?: parentDomain
        val id = node.autofillId
        if (id != null && node.autofillType == View.AUTOFILL_TYPE_TEXT) {
            val html = node.htmlInfo?.attributes
                ?.mapNotNull { pair -> pair.first?.let { k -> k.lowercase() to (pair.second ?: "") } }
                ?.toMap()
                .orEmpty()
            val htmlTag = node.htmlInfo?.tag?.lowercase()
            if (htmlTag == null || htmlTag == "input") {
                out += FieldNode(
                    id = id,
                    autofillHints = node.autofillHints?.toList().orEmpty(),
                    inputType = node.inputType,
                    html = html,
                    idEntry = node.idEntry,
                    hintText = node.hint,
                    visible = visible,
                    widthPx = node.width,
                    heightPx = node.height,
                    focused = node.isFocused,
                    webDomain = domain,
                    isEditable = node.isEnabled,
                )
            }
        }
        for (i in 0 until node.childCount) visit(node.getChildAt(i), visible, domain, out)
    }
}
