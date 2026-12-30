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
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.PaddingValues
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.imePadding
import androidx.compose.foundation.layout.navigationBarsPadding
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.lazy.LazyColumn
import androidx.compose.foundation.lazy.rememberLazyListState
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.text.BasicTextField
import androidx.compose.foundation.text.KeyboardActions
import androidx.compose.foundation.text.KeyboardOptions
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.focus.FocusRequester
import androidx.compose.ui.focus.focusRequester
import androidx.compose.ui.focus.onFocusChanged
import androidx.compose.ui.graphics.SolidColor
import androidx.compose.ui.platform.LocalSoftwareKeyboardController
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.input.ImeAction
import app.qafl.R
import app.qafl.core.ItemSummary
import app.qafl.ui.components.GhostIconButton
import app.qafl.ui.components.QaflButton
import app.qafl.ui.components.QaflIcons
import app.qafl.ui.components.QaflNote
import app.qafl.ui.theme.Qafl

data class SearchState(
    val query: String,
    /** Best first; null while nothing is typed. */
    val results: List<ItemSummary>?,
    /** Shown before the first letter. */
    val recent: List<ItemSummary>,
    /** [results] are for these words: the same keys in the other language ([app.qafl.ui.vault.otherLayout]). */
    val otherKeys: String? = null,
)

class SearchActions(
    val onQuery: (String) -> Unit,
    val onBack: () -> Unit,
    val onOpen: (ItemSummary) -> Unit,
    val onLongPress: (ItemSummary) -> Unit,
    val onCopy: (ItemSummary) -> Unit,
    /** Nothing matched: a new login with the words that were typed as its title. */
    val onAdd: (String) -> Unit,
)

/** Search, a page of its own: the field at the top with the keyboard open, the results under it (MOBILE.md §5.2). */
@Composable
fun SearchScreen(state: SearchState, actions: SearchActions) {
    val c = Qafl.colors
    val m = Qafl.metrics
    val focus = remember { FocusRequester() }
    val list = rememberLazyListState()
    // The keyboard opens once; coming back from an item leaves it closed, so the results stay readable.
    var asked by rememberSaveable { mutableStateOf(false) }
    LaunchedEffect(Unit) {
        if (!asked) runCatching { focus.requestFocus() }
        asked = true
    }
    LaunchedEffect(state.query) { list.scrollToItem(0) }
    Column(Modifier.fillMaxSize().background(c.screen).statusBarsPadding().testTag(SEARCH_SCREEN_TAG)) {
        SearchBar(state.query, actions, focus)
        LazyColumn(
            Modifier.weight(1f).fillMaxWidth().imePadding().navigationBarsPadding(),
            state = list,
            contentPadding = PaddingValues(start = m.space14, end = m.space14, bottom = m.space24),
        ) {
            val results = state.results
            when {
                results == null -> if (state.recent.isNotEmpty()) {
                    item(key = "label", contentType = "label") { SectionTitle(stringResource(R.string.recently_used)) }
                    itemRows("recent", state.recent, actions.onOpen, actions.onLongPress, actions.onCopy)
                }
                results.isEmpty() -> item(key = "nothing", contentType = "empty") {
                    EmptyCard(stringResource(R.string.search_no_results, state.query.trim()), stringResource(R.string.search_no_results_body)) {
                        QaflButton(
                            stringResource(R.string.search_add),
                            { actions.onAdd(state.query.trim()) },
                            Modifier.padding(top = m.space12),
                            icon = QaflIcons.Plus,
                            primary = false,
                        )
                    }
                }
                else -> {
                    if (state.otherKeys != null) {
                        item(key = "keys", contentType = "note") {
                            QaflNote(
                                QaflIcons.Keyboard,
                                stringResource(R.string.search_other_keys, state.otherKeys),
                                stringResource(R.string.search_other_keys_body, state.query.trim()),
                            )
                        }
                    }
                    item(key = "label", contentType = "label") { SectionTitle(pluralStringResource(R.plurals.search_results, results.size, results.size)) }
                    itemRows("found", results, actions.onOpen, actions.onLongPress, actions.onCopy)
                }
            }
        }
    }
}

@Composable
private fun SearchBar(query: String, actions: SearchActions, focus: FocusRequester) {
    val c = Qafl.colors
    val t = Qafl.type
    val m = Qafl.metrics
    val shape = RoundedCornerShape(m.radiusInput)
    val hint = stringResource(R.string.shortcut_search)
    val keyboard = LocalSoftwareKeyboardController.current
    var focused by remember { mutableStateOf(false) }
    Row(
        Modifier
            .fillMaxWidth()
            .padding(start = m.space14, end = m.space14, top = m.space4, bottom = m.space8)
            .clip(shape)
            .background(c.card)
            .border(if (focused) m.focusRingWidth else m.borderThin, if (focused) c.accent else c.inputBorder, shape)
            .heightIn(min = m.inputHeight)
            .padding(horizontal = m.space4),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        GhostIconButton(QaflIcons.Back, stringResource(R.string.back), c.text, actions.onBack, directional = true)
        Box(Modifier.weight(1f).padding(horizontal = m.space4), contentAlignment = Alignment.CenterStart) {
            if (query.isEmpty()) Text(hint, style = t.body, color = c.textSecondary, maxLines = 1)
            BasicTextField(
                value = query,
                onValueChange = actions.onQuery,
                singleLine = true,
                textStyle = t.body.copy(color = c.text),
                cursorBrush = SolidColor(c.accent),
                keyboardOptions = KeyboardOptions(autoCorrectEnabled = false, imeAction = ImeAction.Search),
                keyboardActions = KeyboardActions(onSearch = { keyboard?.hide() }),
                modifier = Modifier
                    .fillMaxWidth()
                    .focusRequester(focus)
                    .onFocusChanged { focused = it.isFocused }
                    .semantics { contentDescription = hint }
                    .testTag(SEARCH_FIELD_TAG),
            )
        }
        if (query.isNotEmpty()) {
            GhostIconButton(QaflIcons.Close, stringResource(R.string.clear_search), c.textSecondary, { actions.onQuery("") }, size = m.iconSmall)
        }
    }
}

const val SEARCH_SCREEN_TAG = "search-screen"
const val SEARCH_FIELD_TAG = "search-field"
