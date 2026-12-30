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

import androidx.activity.compose.BackHandler
import androidx.compose.foundation.background
import androidx.compose.foundation.border
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.Spacer
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.selection.selectable
import androidx.compose.foundation.selection.toggleable
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.key
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.clearAndSetSemantics
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.text.style.TextAlign
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import app.qafl.R
import app.qafl.data.AppSettings
import app.qafl.data.VaultRef
import app.qafl.ui.components.ChoiceRow
import app.qafl.ui.components.GroupCard
import app.qafl.ui.components.HeaderButton
import app.qafl.ui.components.LineRow
import app.qafl.ui.components.LiveLogo
import app.qafl.ui.components.LockPose
import app.qafl.ui.components.LogoIsland
import app.qafl.ui.components.NoteTone
import app.qafl.ui.components.QIcon
import app.qafl.ui.components.QaflIcons
import app.qafl.ui.components.QaflNote
import app.qafl.ui.components.STACK_FONT
import app.qafl.ui.components.SheetTitle
import app.qafl.ui.components.SmallButton
import app.qafl.ui.components.SwitchMark
import app.qafl.ui.components.focusRing
import app.qafl.ui.theme.Qafl
import app.qafl.ui.theme.QaflAccent
import app.qafl.ui.theme.ThemeMode
import app.qafl.ui.theme.qaflColors
import app.qafl.update.ManualCheckStatus
import app.qafl.update.UpdateState

data class SettingsTabState(
    val settings: AppSettings,
    val biometricAvailable: Boolean,
    val vaults: List<VaultRef>,
    /** Place names, already translated, by vault URI. */
    val places: Map<String, String>,
    val currentVaultUri: String?,
    val version: String,
    val showAutofill: Boolean = false,
    val autofillEnabled: Boolean = false,
    /** Android 14+: Qafl can be the passkey provider. */
    val showPasskeys: Boolean = false,
    val passkeysEnabled: Boolean = false,
    /** Android 13+: the per-app language page exists. */
    val showLanguage: Boolean = false,
    /** The app's language as the user sees it ("English", "العربية"), or null for the system's. */
    val language: String? = null,
    val updateState: UpdateState = UpdateState.Idle,
    val manualCheckStatus: ManualCheckStatus? = null,
)

class SettingsActions(
    val onChange: ((AppSettings) -> AppSettings) -> Unit,
    val onAutofillSetup: () -> Unit,
    val onLockAll: () -> Unit,
    val onOpenVault: (VaultRef) -> Unit,
    val onOpenAnother: () -> Unit,
    val onCreateVault: () -> Unit,
    val onLicences: () -> Unit,
    val onPasskeySetup: () -> Unit = {},
    val onChromeSetup: () -> Unit = {},
    val onExport: () -> Unit = {},
    val onHowTo: () -> Unit = {},
    val onLanguage: () -> Unit = {},
    val onCheckUpdates: () -> Unit = {},
    val onStartUpdate: () -> Unit = {},
    val onCancelUpdate: () -> Unit = {},
    val onWhatsNew: (String) -> Unit = {},
    val onAllowInstalls: () -> Unit = {},
)

/** The pages behind the Settings tab (MOBILE.md §5.7). */
enum class SettingsPage { Security, Autofill, Appearance, Vaults, About }

/** A value picked from a short list, shown in a sheet. */
private class Choice(val title: String, val labels: List<String>, val selected: Int, val onPick: (Int) -> Unit)

private fun <T> choiceOf(title: String, options: List<Pair<T, String>>, selected: T, onPick: (T) -> Unit) =
    Choice(title, options.map { it.second }, options.indexOfFirst { it.first == selected }) { i -> onPick(options[i].first) }

/**
 * Settings (MOBILE.md §5.7): one sentence that says how Qafl behaves now, whose marked words
 * change it, then five short pages. The pages open inside the tab, and Back returns to the first.
 */
@Composable
fun SettingsTab(state: SettingsTabState, actions: SettingsActions, bottomPadding: Dp) {
    var page by rememberSaveable { mutableStateOf<SettingsPage?>(null) }
    var choice by remember { mutableStateOf<Choice?>(null) }
    BackHandler(enabled = page != null) { page = null }
    val current = page
    // Every page starts at its top, and the first one keeps its place.
    val rootScroll = rememberScrollState()
    Column(Modifier.fillMaxSize().background(Qafl.colors.screen).statusBarsPadding()) {
        Header(current) { page = null }
        key(current) {
            val m = Qafl.metrics
            Column(
                Modifier
                    .fillMaxSize()
                    .verticalScroll(if (current == null) rootScroll else rememberScrollState())
                    .padding(start = m.space16, end = m.space16, top = m.space8, bottom = bottomPadding + m.space24),
                verticalArrangement = Arrangement.spacedBy(m.space14),
            ) {
                when (current) {
                    null -> First(state, actions, onChoose = { choice = it }) { page = it }
                    SettingsPage.Security -> Security(state, actions) { choice = it }
                    SettingsPage.Autofill -> Filling(state, actions)
                    SettingsPage.Appearance -> Look(state, actions)
                    SettingsPage.Vaults -> Vaults(state, actions)
                    SettingsPage.About -> About(state, actions)
                }
            }
        }
    }
    val open = choice
    if (open != null) {
        QaflSheet(onDismiss = { choice = null }) {
            SheetTitle(open.title)
            GroupCard {
                open.labels.forEachIndexed { index, label ->
                    ChoiceRow(label, index == open.selected) {
                        open.onPick(index)
                        choice = null
                    }
                }
            }
        }
    }
}

@Composable
private fun pageName(page: SettingsPage?): String = stringResource(
    when (page) {
        null -> R.string.tab_settings
        SettingsPage.Security -> R.string.settings_security
        SettingsPage.Autofill -> R.string.settings_filling
        SettingsPage.Appearance -> R.string.settings_look
        SettingsPage.Vaults -> R.string.settings_vaults_backup
        SettingsPage.About -> R.string.settings_about_updates
    },
)

/** The page's name and the way back. A message of Qafl's takes its place for a moment. */
@Composable
private fun Header(page: SettingsPage?, onBack: () -> Unit) {
    val m = Qafl.metrics
    Row(
        Modifier.fillMaxWidth().padding(start = m.space8, end = m.space8, top = m.space4),
        verticalAlignment = Alignment.CenterVertically,
    ) {
        if (page != null) HeaderButton(QaflIcons.Back, stringResource(R.string.back), onBack, directional = true)
        LogoIsland(null, {}, Modifier.weight(1f)) {
            Text(
                pageName(page),
                style = if (page == null) Qafl.type.hero else Qafl.type.screenTitle,
                color = Qafl.colors.text,
                modifier = Modifier
                    .weight(1f)
                    .padding(start = if (page == null) m.space12 else m.space4, top = m.space4, bottom = m.space4)
                    .semantics { heading() },
            )
        }
    }
}

// ---------------------------------------------------------------- the first page

@Composable
private fun First(state: SettingsTabState, actions: SettingsActions, onChoose: (Choice) -> Unit, onOpen: (SettingsPage) -> Unit) {
    val s = state.settings
    Sentence(state, actions, onChoose, onOpen)
    if (state.updateState !is UpdateState.Idle) UpdateCard(state.updateState, actions)
    @Composable
    fun page(page: SettingsPage, icon: ImageVector, detail: String?) =
        LineRow(pageName(page), Modifier.testTag(settingsPageTag(page)), detail = detail, icon = icon, opens = true, onClick = { onOpen(page) })
    GroupCard {
        page(SettingsPage.Security, QaflIcons.Lock, stringResource(R.string.settings_security_sub))
        if (state.showAutofill) {
            page(SettingsPage.Autofill, QaflIcons.Keyboard, stringResource(if (state.autofillEnabled) R.string.settings_autofill_on else R.string.settings_autofill_off))
        }
        page(SettingsPage.Appearance, QaflIcons.Palette, listOfNotNull(themeName(s.theme), stringResource(AccentNames.getValue(s.accent)), state.language).joinToString(" · "))
    }
    GroupCard {
        page(SettingsPage.Vaults, QaflIcons.Vault, state.vaults.firstOrNull { it.uri == state.currentVaultUri }?.let { v -> listOf(v.name, state.places[v.uri].orEmpty()).filter { it.isNotEmpty() }.joinToString(" · ") })
        page(SettingsPage.About, QaflIcons.Info, state.version)
    }
}

/**
 * "Opens with fingerprint and locks 2 min after I leave. Fills in apps and browsers." The marked
 * words are buttons. TalkBack reads each of them with what it is for, so the sentence is left to the eyes.
 */
@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun Sentence(state: SettingsTabState, actions: SettingsActions, onChoose: (Choice) -> Unit, onOpen: (SettingsPage) -> Unit) {
    val s = state.settings
    val m = Qafl.metrics
    val bio = s.biometric && state.biometricAvailable
    val opens = stringResource(if (bio) R.string.sentence_fingerprint else R.string.sentence_password)
    val locks = pluralStringResource(R.plurals.sentence_lock_after, s.autoLockMinutes, s.autoLockMinutes)
    val fills = stringResource(
        when {
            !state.autofillEnabled -> R.string.sentence_fill_off
            s.autofillInBrowsers -> R.string.sentence_fill_all
            else -> R.string.sentence_fill_apps
        },
    )
    val lock = lockChoice(s, actions)
    val sentence = stringResource(if (state.autofillEnabled || !state.showAutofill) R.string.settings_sentence else R.string.settings_sentence_off)
    FlowRow(Modifier.fillMaxWidth().padding(horizontal = m.space6), verticalArrangement = Arrangement.Center) {
        for (word in sentence.split(' ')) {
            val mark = MARKS.firstOrNull { it in word }
            if (mark == null) {
                Plain("$word ")
            } else {
                Row(verticalAlignment = Alignment.CenterVertically) {
                    Plain(word.substringBefore(mark))
                    when (mark) {
                        MARKS[0] -> Marked(opens, stringResource(R.string.settings_unlock_with)) { onOpen(SettingsPage.Security) }
                        MARKS[1] -> Marked(locks, stringResource(R.string.settings_lock_after)) { onChoose(lock) }
                        else -> Marked(fills, stringResource(R.string.settings_filling)) { onOpen(SettingsPage.Autofill) }
                    }
                    Plain(word.substringAfter(mark) + " ")
                }
            }
        }
    }
}

private val MARKS = listOf("%1\$s", "%2\$s", "%3\$s")

@Composable
private fun Plain(text: String) {
    if (text.isEmpty()) return
    Box(Modifier.heightIn(min = Qafl.metrics.minTouchTarget).clearAndSetSemantics {}, contentAlignment = Alignment.Center) {
        Text(text, style = Qafl.type.sheetTitle, color = Qafl.colors.text)
    }
}

/** A word of the sentence that changes what it says. */
@Composable
private fun Marked(text: String, purpose: String, onClick: () -> Unit) {
    val c = Qafl.colors
    val m = Qafl.metrics
    val shape = RoundedCornerShape(m.radiusInput)
    Box(
        Modifier
            .heightIn(min = m.minTouchTarget)
            .focusRing(shape)
            .clickable(role = Role.Button, onClick = onClick)
            .semantics { contentDescription = "$purpose: $text" },
        contentAlignment = Alignment.Center,
    ) {
        Text(text, style = Qafl.type.sheetTitle, color = c.tintText, modifier = Modifier.clip(shape).background(c.tint).padding(horizontal = m.space10, vertical = m.space4))
    }
}

@Composable
private fun themeName(theme: ThemeMode): String = stringResource(
    when (theme) {
        ThemeMode.System -> R.string.theme_system
        ThemeMode.Light -> R.string.theme_light
        ThemeMode.Dark -> R.string.theme_dark
    },
)

// ---------------------------------------------------------------- the five pages

@Composable
private fun lockChoice(s: AppSettings, actions: SettingsActions): Choice {
    val options = AppSettings.AUTO_LOCK_MINUTES.map { it to stringResource(R.string.minutes_short, it) }
    return choiceOf(stringResource(R.string.settings_lock_after), options, s.autoLockMinutes) { v -> actions.onChange { it.copy(autoLockMinutes = v) } }
}

@Composable
private fun Security(state: SettingsTabState, actions: SettingsActions, onChoose: (Choice) -> Unit) {
    val s = state.settings
    Lines {
        SwitchLine(
            stringResource(R.string.settings_biometric),
            stringResource(if (state.biometricAvailable) R.string.settings_biometric_sub else R.string.settings_biometric_unavailable),
            s.biometric && state.biometricAvailable,
            enabled = state.biometricAvailable,
        ) { on -> actions.onChange { it.copy(biometric = on) } }
        val every = AppSettings.PASSWORD_EVERY_DAYS.map { it to pluralStringResource(R.plurals.days_short, it, it) }
        val title = stringResource(R.string.settings_password_every)
        ValueLine(title, stringResource(R.string.settings_password_every_sub), pluralStringResource(R.plurals.days_short, s.passwordEveryDays, s.passwordEveryDays)) {
            onChoose(choiceOf(title, every, s.passwordEveryDays) { v -> actions.onChange { it.copy(passwordEveryDays = v) } })
        }
    }
    Lines(stringResource(R.string.settings_section_locks)) {
        SwitchLine(stringResource(R.string.settings_lock_screen_off), null, s.lockOnScreenOff) { on -> actions.onChange { it.copy(lockOnScreenOff = on) } }
        val lock = lockChoice(s, actions)
        ValueLine(lock.title, null, stringResource(R.string.minutes_short, s.autoLockMinutes)) { onChoose(lock) }
    }
    Lines(stringResource(R.string.settings_section_privacy)) {
        val options = AppSettings.CLIPBOARD_SECONDS.map { it to stringResource(R.string.seconds_short, it) }
        val title = stringResource(R.string.settings_clear_after)
        ValueLine(title, null, stringResource(R.string.seconds_short, s.clipboardSeconds)) {
            onChoose(choiceOf(title, options, s.clipboardSeconds) { v -> actions.onChange { it.copy(clipboardSeconds = v) } })
        }
        SwitchLine(stringResource(R.string.settings_screenshots), stringResource(R.string.settings_screenshots_sub), s.allowScreenshots) { on ->
            actions.onChange { it.copy(allowScreenshots = on) }
        }
    }
}

@Composable
private fun Filling(state: SettingsTabState, actions: SettingsActions) {
    val s = state.settings
    if (!state.autofillEnabled) {
        QaflNote(QaflIcons.Keyboard, stringResource(R.string.fill_off_title), stringResource(R.string.fill_off_body), tone = NoteTone.Attention)
    }
    Lines {
        SetupLine(
            stringResource(R.string.settings_fill_apps),
            stringResource(if (state.autofillEnabled) R.string.settings_fill_apps_on else R.string.settings_fill_apps_off),
            done = state.autofillEnabled,
            main = true,
            onClick = actions.onAutofillSetup,
        )
        if (state.showPasskeys) {
            SetupLine(
                stringResource(R.string.settings_passkeys),
                stringResource(if (state.passkeysEnabled) R.string.settings_passkeys_on else R.string.settings_passkeys_sub),
                done = state.passkeysEnabled,
                main = state.autofillEnabled,
                onClick = actions.onPasskeySetup,
            )
        }
        // Chrome keeps its own switch and does not say how it stands, so this line has no tick.
        LineRow(stringResource(R.string.settings_chrome), detail = stringResource(R.string.settings_chrome_sub), opens = true, onClick = actions.onChromeSetup)
    }
    Lines(stringResource(R.string.settings_section_while_filling)) {
        SwitchLine(stringResource(R.string.settings_browsers), null, s.autofillInBrowsers) { on -> actions.onChange { it.copy(autofillInBrowsers = on) } }
        SwitchLine(stringResource(R.string.settings_inline), null, s.inlineSuggestions) { on -> actions.onChange { it.copy(inlineSuggestions = on) } }
        SwitchLine(stringResource(R.string.settings_copy_code), stringResource(R.string.settings_copy_code_sub), s.copyCodeAfterFill) { on ->
            actions.onChange { it.copy(copyCodeAfterFill = on) }
        }
        SwitchLine(stringResource(R.string.settings_offer_save), stringResource(R.string.settings_offer_save_sub), s.offerToSave) { on ->
            actions.onChange { it.copy(offerToSave = on) }
        }
    }
}

@Composable
private fun Look(state: SettingsTabState, actions: SettingsActions) {
    val s = state.settings
    val m = Qafl.metrics
    val stacked = LocalDensity.current.fontScale >= STACK_FONT
    val tile: @Composable (ThemeMode, Modifier) -> Unit = { theme, place ->
        ThemeTile(theme, s.accent, s.theme == theme, place) { actions.onChange { it.copy(theme = theme) } }
    }
    if (stacked) {
        Column(verticalArrangement = Arrangement.spacedBy(m.space10)) { for (theme in THEMES) tile(theme, Modifier.fillMaxWidth()) }
    } else {
        Row(horizontalArrangement = Arrangement.spacedBy(m.space10)) { for (theme in THEMES) tile(theme, Modifier.weight(1f)) }
    }
    Lines { AccentLine(s.accent) { a -> actions.onChange { it.copy(accent = a) } } }
    Lines {
        if (state.showLanguage) ValueLine(stringResource(R.string.settings_language), null, state.language ?: stringResource(R.string.language_system), onClick = actions.onLanguage)
        SwitchLine(stringResource(R.string.settings_keyboard), stringResource(R.string.settings_keyboard_sub), s.keyboardOnVault) { on ->
            actions.onChange { it.copy(keyboardOnVault = on) }
        }
    }
}

@Composable
private fun Vaults(state: SettingsTabState, actions: SettingsActions) {
    val m = Qafl.metrics
    Lines {
        for (v in state.vaults) {
            val open = v.uri == state.currentVaultUri
            val now = stringResource(if (open) R.string.vault_state_open else R.string.vault_state_locked)
            LineRow(
                v.name,
                detail = listOf(state.places[v.uri].orEmpty(), now).filter { it.isNotEmpty() }.joinToString(" · "),
                lead = { if (open) LiveLogo(m.softIcon) else LiveLogo(m.softIcon, pose = { LockPose() }) },
                opens = true,
                onClick = { actions.onOpenVault(v) },
            )
        }
        LineRow(stringResource(R.string.open_another_vault), icon = QaflIcons.Folder, onClick = actions.onOpenAnother)
        LineRow(stringResource(R.string.create_vault), icon = QaflIcons.Plus, onClick = actions.onCreateVault)
    }
    Lines(stringResource(R.string.settings_section_data)) {
        LineRow(stringResource(R.string.export_copy), detail = stringResource(R.string.export_copy_sub), icon = QaflIcons.File, onClick = actions.onExport)
        LineRow(stringResource(R.string.first_run_howto), icon = QaflIcons.Info, opens = true, onClick = actions.onHowTo)
    }
    Lines { LineRow(stringResource(R.string.lock_now), icon = QaflIcons.Lock, onClick = actions.onLockAll) }
}

@Composable
private fun About(state: SettingsTabState, actions: SettingsActions) {
    val c = Qafl.colors
    val m = Qafl.metrics
    Column(
        Modifier.fillMaxWidth().padding(vertical = m.space12),
        horizontalAlignment = Alignment.CenterHorizontally,
        verticalArrangement = Arrangement.spacedBy(m.space4),
    ) {
        LiveLogo(m.space68)
        Text(
            stringResource(R.string.about_version, state.version),
            style = Qafl.type.screenTitle,
            color = c.text,
            textAlign = TextAlign.Center,
            modifier = Modifier.padding(top = m.space10),
        )
        Text(stringResource(R.string.about_free), style = Qafl.type.subtitle, color = c.textSecondary, textAlign = TextAlign.Center)
    }
    if (state.updateState !is UpdateState.Idle) UpdateCard(state.updateState, actions)
    Lines {
        val checking = state.manualCheckStatus == ManualCheckStatus.Checking
        val release = state.updateState.releaseOrNull()
        LineRow(
            stringResource(R.string.settings_check_updates),
            Modifier.testTag(SETTINGS_CHECK_UPDATES_TAG),
            detail = when {
                checking -> stringResource(R.string.update_checking)
                state.manualCheckStatus == ManualCheckStatus.Failed -> stringResource(R.string.update_check_failed)
                release != null -> stringResource(R.string.update_available, release.version)
                state.manualCheckStatus == ManualCheckStatus.UpToDate -> stringResource(R.string.update_up_to_date)
                else -> null
            },
            icon = QaflIcons.Sync,
            onClick = if (checking) null else actions.onCheckUpdates,
        )
        LineRow(stringResource(R.string.settings_verify), detail = stringResource(R.string.verify_later), icon = QaflIcons.ShieldOk)
        LineRow(stringResource(R.string.settings_licences), detail = stringResource(R.string.about_built_on), icon = QaflIcons.Note, opens = true, onClick = actions.onLicences)
    }
}

// ---------------------------------------------------------------- the lines

/** A group of lines, with its name above it when the page has more than one. */
@Composable
private fun Lines(title: String? = null, content: @Composable () -> Unit) {
    val m = Qafl.metrics
    Column {
        if (title != null) {
            Text(
                title,
                style = Qafl.type.bodySmallStrong,
                color = Qafl.colors.textSecondary,
                modifier = Modifier.padding(start = m.space6, top = m.space6, bottom = m.space8).semantics { heading() },
            )
        }
        GroupCard(content = content)
    }
}

@Composable
private fun SwitchLine(title: String, detail: String?, checked: Boolean, enabled: Boolean = true, onChange: (Boolean) -> Unit) = LineRow(
    title,
    Modifier.focusRing(Qafl.metrics.radiusRow).toggleable(value = checked, enabled = enabled, role = Role.Switch, onValueChange = onChange),
    detail = detail,
    end = { SwitchMark(checked, enabled) },
)

/** A line with the value it has now; it opens the choices. With large text the value stands under the name. */
@Composable
private fun ValueLine(title: String, detail: String?, value: String, onClick: () -> Unit) {
    val c = Qafl.colors
    val m = Qafl.metrics
    val under = LocalDensity.current.fontScale >= STACK_FONT
    LineRow(
        title,
        detail = if (under) value else detail,
        onClick = onClick,
        end = if (under) {
            null
        } else {
            {
                Row(
                    Modifier.clip(RoundedCornerShape(m.radiusInput)).background(c.field).padding(start = m.space12, end = m.space8, top = m.space6, bottom = m.space6),
                    verticalAlignment = Alignment.CenterVertically,
                    horizontalArrangement = Arrangement.spacedBy(m.space4),
                ) {
                    Text(value, style = Qafl.type.bodySmallStrong, color = c.text)
                    QIcon(QaflIcons.Down, c.textSecondary, size = m.space16)
                }
            }
        },
    )
}

/** One of Android's own switches: a tick when it is on, the button that leads to it when not. */
@Composable
private fun SetupLine(title: String, detail: String, done: Boolean, main: Boolean, onClick: () -> Unit) {
    val c = Qafl.colors
    if (done) {
        LineRow(title, detail = detail, onClick = onClick, end = { QIcon(QaflIcons.Check, c.tintText) })
    } else {
        val turnOn = stringResource(R.string.turn_on)
        LineRow(title, detail = detail, end = { SmallButton(turnOn, onClick, Modifier.semantics { contentDescription = "$turnOn, $title" }, primary = main) })
    }
}

private val THEMES = listOf(ThemeMode.Light, ThemeMode.Dark, ThemeMode.System)

/** A small picture of the app in that look. "Like the phone" shows both. */
@Composable
private fun ThemeTile(theme: ThemeMode, accent: QaflAccent, selected: Boolean, modifier: Modifier, onClick: () -> Unit) {
    val c = Qafl.colors
    val m = Qafl.metrics
    val shape = RoundedCornerShape(m.radiusCard)
    Column(
        modifier
            .focusRing(shape)
            .clip(shape)
            .background(c.card)
            .then(if (selected) Modifier.border(m.focusRingWidth, c.accent, shape) else Modifier)
            .selectable(selected = selected, role = Role.RadioButton, onClick = onClick)
            .padding(m.space8),
        horizontalAlignment = Alignment.CenterHorizontally,
        verticalArrangement = Arrangement.spacedBy(m.space8),
    ) {
        Row(Modifier.fillMaxWidth().clip(RoundedCornerShape(m.radiusInput))) {
            if (theme != ThemeMode.Dark) LookPicture(false, accent, Modifier.weight(1f))
            if (theme != ThemeMode.Light) LookPicture(true, accent, Modifier.weight(1f))
        }
        Text(themeName(theme), style = Qafl.type.bodySmallStrong, color = c.text, textAlign = TextAlign.Center, modifier = Modifier.padding(bottom = m.space4))
    }
}

@Composable
private fun LookPicture(dark: Boolean, accent: QaflAccent, modifier: Modifier) {
    val look = qaflColors(dark, accent)
    val m = Qafl.metrics
    val line = RoundedCornerShape(m.radiusXs)
    Column(modifier.background(look.field).padding(m.space10), verticalArrangement = Arrangement.spacedBy(m.space6)) {
        Spacer(Modifier.fillMaxWidth().height(m.space14).clip(line).background(look.card))
        Spacer(Modifier.fillMaxWidth().height(m.space14).clip(line).background(look.card))
        Spacer(Modifier.fillMaxWidth(0.6f).height(m.space14).clip(line).background(look.accent))
    }
}

private val AccentNames = mapOf(
    QaflAccent.Teal to R.string.accent_teal,
    QaflAccent.Blue to R.string.accent_blue,
    QaflAccent.Indigo to R.string.accent_indigo,
    QaflAccent.Violet to R.string.accent_violet,
    QaflAccent.Berry to R.string.accent_berry,
    QaflAccent.Graphite to R.string.accent_graphite,
)

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun AccentLine(selected: QaflAccent, onSelect: (QaflAccent) -> Unit) {
    val c = Qafl.colors
    val m = Qafl.metrics
    Column(Modifier.fillMaxWidth().padding(start = m.space18, end = m.space12, top = m.space14, bottom = m.space8), verticalArrangement = Arrangement.spacedBy(m.space4)) {
        Text(stringResource(R.string.settings_accent), style = Qafl.type.bodyStrong, color = c.text)
        FlowRow(horizontalArrangement = Arrangement.spacedBy(m.space4)) {
            for (accent in QaflAccent.entries) {
                val on = accent == selected
                val name = stringResource(AccentNames.getValue(accent))
                Box(
                    Modifier
                        .size(m.minTouchTarget)
                        .focusRing(CircleShape)
                        .clip(CircleShape)
                        .selectable(selected = on, role = Role.RadioButton) { onSelect(accent) }
                        .semantics { contentDescription = name },
                    contentAlignment = Alignment.Center,
                ) {
                    Box(
                        Modifier
                            .size(m.space32)
                            .then(if (on) Modifier.border(m.borderStrong, c.text, CircleShape) else Modifier)
                            .padding(if (on) m.space4 else 0.dp)
                            .clip(CircleShape)
                            .background(qaflColors(c.isDark, accent).accent),
                    )
                }
            }
        }
    }
}

fun settingsPageTag(page: SettingsPage) = "settings-page-${page.name}"

const val SETTINGS_CHECK_UPDATES_TAG = "settings-check-updates"
