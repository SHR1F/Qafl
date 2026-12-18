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
import androidx.compose.foundation.layout.ColumnScope
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.RowScope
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
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.Switch
import androidx.compose.material3.SwitchDefaults
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.setValue
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.LiveRegionMode
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.liveRegion
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.stateDescription
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import app.qafl.R
import app.qafl.data.AppSettings
import app.qafl.data.VaultRef
import app.qafl.ui.components.DirectionalIcon
import app.qafl.ui.components.GhostIconButton
import app.qafl.ui.components.QIcon
import app.qafl.ui.components.QaflButton
import app.qafl.ui.components.QaflIcons
import app.qafl.ui.components.focusRing
import app.qafl.ui.theme.Qafl
import app.qafl.ui.theme.QaflAccent
import app.qafl.ui.theme.ThemeMode
import app.qafl.ui.theme.qaflColors
import app.qafl.update.ManualCheckStatus
import app.qafl.update.ReleaseInfo
import app.qafl.update.UpdateFailure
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
    val onVerifyRelease: () -> Unit,
    val onPasskeySetup: () -> Unit = {},
    val onExport: () -> Unit = {},
    val onHowTo: () -> Unit = {},
    val onLanguage: () -> Unit = {},
    val onCheckUpdates: () -> Unit = {},
    val onStartUpdate: () -> Unit = {},
    val onCancelUpdate: () -> Unit = {},
    val onWhatsNew: (String) -> Unit = {},
    val onAllowInstalls: () -> Unit = {},
)

/** The pages under the Settings root (spec §1.7). */
enum class SettingsPage { Security, Autofill, Appearance, Vaults, Backup, About }

/** A value picked from a short list, shown in a sheet with radios. */
private class Choice(val title: String, val labels: List<String>, val selected: Int, val onPick: (Int) -> Unit)

/** A [Choice] over typed values. */
private fun <T> choiceOf(title: String, options: List<Pair<T, String>>, selected: T, onPick: (T) -> Unit) =
    Choice(title, options.map { it.second }, options.indexOfFirst { it.first == selected }) { i -> onPick(options[i].first) }

/**
 * Settings (spec §1.7, polish guide C): a root of grouped cards with round tinted icons and the
 * current value at the end of each row, then a short page per group. Pages open inside the tab,
 * and Back returns to the root.
 */
@Composable
fun SettingsTab(state: SettingsTabState, actions: SettingsActions, bottomPadding: Dp) {
    var page by rememberSaveable { mutableStateOf<SettingsPage?>(null) }
    var choice by androidx.compose.runtime.remember { mutableStateOf<Choice?>(null) }
    BackHandler(enabled = page != null) { page = null }
    val current = page
    if (current == null) {
        SettingsRoot(state, actions, bottomPadding) { page = it }
    } else {
        SettingsPageScreen(current, state, actions, bottomPadding, onBack = { page = null }) { choice = it }
    }
    val open = choice
    if (open != null) {
        QaflSheet(onDismiss = { choice = null }) { ChoiceContent(open) { choice = null } }
    }
}

@Composable
private fun ChoiceContent(choice: Choice, onDone: () -> Unit) {
    val c = Qafl.colors
    val m = Qafl.metrics
    Text(
        choice.title,
        style = Qafl.type.screenTitle,
        color = c.text,
        modifier = Modifier.padding(start = m.space4, end = m.space4, bottom = m.space12).semantics { heading() },
    )
    SettingsCard {
        choice.labels.forEachIndexed { index, label ->
            Row(
                Modifier
                    .fillMaxWidth()
                    .focusRing(m.radiusInput)
                    .selectable(selected = index == choice.selected, role = Role.RadioButton) {
                        choice.onPick(index)
                        onDone()
                    }
                    .heightIn(min = m.sheetActionHeight)
                    .padding(horizontal = m.space16),
                verticalAlignment = Alignment.CenterVertically,
            ) {
                Text(label, style = Qafl.type.bodyStrong, color = c.text, modifier = Modifier.weight(1f))
                Radio(index == choice.selected)
            }
        }
    }
}

@Composable
private fun SettingsScaffold(title: String, bottomPadding: Dp, onBack: (() -> Unit)?, content: @Composable ColumnScope.() -> Unit) {
    val c = Qafl.colors
    val m = Qafl.metrics
    Column(
        Modifier
            .fillMaxSize()
            .background(c.screen)
            .statusBarsPadding()
            .verticalScroll(rememberScrollState())
            .padding(start = m.space16, end = m.space16, top = m.space8, bottom = bottomPadding + m.space24),
    ) {
        if (onBack != null) {
            GhostIconButton(QaflIcons.Back, stringResource(R.string.back), c.text, onBack, size = m.iconBar, directional = true)
        }
        Text(
            title,
            style = Qafl.type.largeTitle,
            color = c.text,
            modifier = Modifier.padding(start = m.space4, top = m.space8, bottom = m.space8).semantics { heading() },
        )
        content()
    }
}

@Composable
private fun SettingsRoot(
    state: SettingsTabState,
    actions: SettingsActions,
    bottomPadding: Dp,
    onOpen: (SettingsPage) -> Unit,
) {
    val s = state.settings
    SettingsScaffold(stringResource(R.string.tab_settings), bottomPadding, onBack = null) {
        if (state.updateState !is UpdateState.Idle) {
            UpdateBannerCard(state.updateState, actions)
        }
        Group(stringResource(R.string.settings_section_general)) {
            NavRow(
                QaflIcons.ShieldOk,
                stringResource(R.string.settings_security),
                stringResource(if (s.biometric && state.biometricAvailable) R.string.unlock_method_fingerprint else R.string.unlock_method_password),
                SettingsPage.Security,
                onOpen,
            )
            if (state.showAutofill) {
                NavRow(
                    QaflIcons.Layers,
                    stringResource(R.string.settings_autofill_keyboard),
                    stringResource(if (state.autofillEnabled) R.string.settings_autofill_on else R.string.settings_autofill_off),
                    SettingsPage.Autofill,
                    onOpen,
                )
            }
            NavRow(QaflIcons.Palette, stringResource(R.string.settings_appearance), themeName(s.theme), SettingsPage.Appearance, onOpen)
        }
        Group(stringResource(R.string.settings_section_data)) {
            val currentName = state.vaults.firstOrNull { it.uri == state.currentVaultUri }?.name
            NavRow(QaflIcons.Vault, stringResource(R.string.settings_vaults_sync), currentName, SettingsPage.Vaults, onOpen)
            NavRow(QaflIcons.File, stringResource(R.string.settings_backup), null, SettingsPage.Backup, onOpen)
        }
        Group(stringResource(R.string.settings_section_more)) {
            NavRow(QaflIcons.Info, stringResource(R.string.settings_about_help), state.version, SettingsPage.About, onOpen)
        }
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

@Composable
private fun SettingsPageScreen(
    page: SettingsPage,
    state: SettingsTabState,
    actions: SettingsActions,
    bottomPadding: Dp,
    onBack: () -> Unit,
    onChoose: (Choice) -> Unit,
) {
    val s = state.settings
    val title = stringResource(
        when (page) {
            SettingsPage.Security -> R.string.settings_security
            SettingsPage.Autofill -> R.string.settings_autofill_keyboard
            SettingsPage.Appearance -> R.string.settings_appearance
            SettingsPage.Vaults -> R.string.settings_vaults_sync
            SettingsPage.Backup -> R.string.settings_backup
            SettingsPage.About -> R.string.settings_about_help
        },
    )
    SettingsScaffold(title, bottomPadding, onBack) {
        when (page) {
            SettingsPage.Security -> {
                Label(stringResource(R.string.settings_unlock_with))
                UnlockTiles(s.biometric && state.biometricAvailable, state.biometricAvailable) { bio -> actions.onChange { it.copy(biometric = bio) } }
                if (!state.biometricAvailable) Hint(stringResource(R.string.settings_biometric_unavailable))
                Group(null) {
                    val every = pluralStringResource(R.plurals.days_short, s.passwordEveryDays, s.passwordEveryDays)
                    val everyOptions = AppSettings.PASSWORD_EVERY_DAYS.map { it to pluralStringResource(R.plurals.days_short, it, it) }
                    val everyTitle = stringResource(R.string.settings_password_every)
                    ValueRow(QaflIcons.Key, everyTitle, every) {
                        onChoose(choiceOf(everyTitle, everyOptions, s.passwordEveryDays) { v -> actions.onChange { it.copy(passwordEveryDays = v) } })
                    }
                    val lockTitle = stringResource(R.string.settings_lock_after)
                    val lockOptions = AppSettings.AUTO_LOCK_MINUTES.map { it to stringResource(R.string.minutes_short, it) }
                    ValueRow(QaflIcons.Timer, lockTitle, stringResource(R.string.minutes_short, s.autoLockMinutes)) {
                        onChoose(choiceOf(lockTitle, lockOptions, s.autoLockMinutes) { v -> actions.onChange { it.copy(autoLockMinutes = v) } })
                    }
                    val clipTitle = stringResource(R.string.settings_clear_after)
                    val clipOptions = AppSettings.CLIPBOARD_SECONDS.map { it to stringResource(R.string.seconds_short, it) }
                    ValueRow(QaflIcons.Clipboard, clipTitle, stringResource(R.string.seconds_short, s.clipboardSeconds)) {
                        onChoose(choiceOf(clipTitle, clipOptions, s.clipboardSeconds) { v -> actions.onChange { it.copy(clipboardSeconds = v) } })
                    }
                }
                Group(null) {
                    ToggleRow(QaflIcons.Lock, stringResource(R.string.settings_lock_screen_off), null, s.lockOnScreenOff) { on ->
                        actions.onChange { it.copy(lockOnScreenOff = on) }
                    }
                    ToggleRow(QaflIcons.ShieldOk, stringResource(R.string.settings_screenshots), stringResource(R.string.settings_screenshots_sub), s.allowScreenshots) { on ->
                        actions.onChange { it.copy(allowScreenshots = on) }
                    }
                    ActionRow(QaflIcons.Lock, stringResource(R.string.settings_lock_all), null, actions.onLockAll)
                }
            }
            SettingsPage.Autofill -> {
                Group(null) {
                    ActionRow(
                        QaflIcons.Layers,
                        stringResource(R.string.settings_autofill_turn_on),
                        stringResource(if (state.autofillEnabled) R.string.settings_autofill_on else R.string.settings_autofill_off),
                        actions.onAutofillSetup,
                    )
                    if (state.showPasskeys) {
                        ActionRow(QaflIcons.Passkey, stringResource(R.string.settings_passkeys), stringResource(R.string.settings_passkeys_sub), actions.onPasskeySetup)
                    }
                }
                Group(null) {
                    ToggleRow(QaflIcons.Layers, stringResource(R.string.settings_inline), null, s.inlineSuggestions) { on -> actions.onChange { it.copy(inlineSuggestions = on) } }
                    ToggleRow(QaflIcons.Globe, stringResource(R.string.settings_browsers), null, s.autofillInBrowsers) { on -> actions.onChange { it.copy(autofillInBrowsers = on) } }
                    ToggleRow(QaflIcons.Plus, stringResource(R.string.settings_offer_save), stringResource(R.string.settings_offer_save_sub), s.offerToSave) { on ->
                        actions.onChange { it.copy(offerToSave = on) }
                    }
                    ToggleRow(QaflIcons.Timer, stringResource(R.string.settings_copy_code), stringResource(R.string.settings_copy_code_sub), s.copyCodeAfterFill) { on ->
                        actions.onChange { it.copy(copyCodeAfterFill = on) }
                    }
                    ToggleRow(QaflIcons.Search, stringResource(R.string.settings_keyboard), null, s.keyboardOnVault) { on -> actions.onChange { it.copy(keyboardOnVault = on) } }
                }
            }
            SettingsPage.Appearance -> {
                Group(null) {
                    val themeTitle = stringResource(R.string.settings_theme)
                    val themes = listOf(
                        ThemeMode.System to stringResource(R.string.theme_system),
                        ThemeMode.Light to stringResource(R.string.theme_light),
                        ThemeMode.Dark to stringResource(R.string.theme_dark),
                    )
                    ValueRow(QaflIcons.Palette, themeTitle, themeName(s.theme)) {
                        onChoose(choiceOf(themeTitle, themes, s.theme) { v -> actions.onChange { it.copy(theme = v) } })
                    }
                    if (state.showLanguage) {
                        ValueRow(QaflIcons.Globe, stringResource(R.string.settings_language), state.language ?: stringResource(R.string.language_system), onClick = actions.onLanguage)
                    }
                }
                Group(null) { AccentRow(s.accent) { a -> actions.onChange { it.copy(accent = a) } } }
            }
            SettingsPage.Vaults -> {
                Group(null) {
                    for (v in state.vaults) {
                        val current = v.uri == state.currentVaultUri
                        ActionRow(
                            QaflIcons.Vault,
                            v.name,
                            state.places[v.uri].orEmpty() + if (current) " · " + stringResource(R.string.vault_open_now) else "",
                            { actions.onOpenVault(v) },
                        )
                    }
                }
                Group(null) {
                    ActionRow(QaflIcons.File, stringResource(R.string.open_another_vault), null, actions.onOpenAnother)
                    ActionRow(QaflIcons.Plus, stringResource(R.string.create_vault), null, actions.onCreateVault)
                }
            }
            SettingsPage.Backup -> {
                Group(null) {
                    ActionRow(QaflIcons.File, stringResource(R.string.export_copy), stringResource(R.string.export_copy_sub), actions.onExport)
                }
            }
            SettingsPage.About -> {
                if (state.updateState !is UpdateState.Idle) {
                    UpdateBannerCard(state.updateState, actions)
                }
                Group(null) {
                    ActionRow(QaflIcons.Info, stringResource(R.string.settings_version), state.version, null)
                    val availableRelease = state.updateState.releaseOrNull()
                    val checkSubtitle = when {
                        state.manualCheckStatus == ManualCheckStatus.Checking -> stringResource(R.string.update_checking)
                        state.manualCheckStatus == ManualCheckStatus.Failed -> stringResource(R.string.update_check_failed)
                        availableRelease != null -> stringResource(R.string.update_available, availableRelease.version)
                        state.manualCheckStatus == ManualCheckStatus.UpToDate -> stringResource(R.string.update_up_to_date)
                        else -> null
                    }
                    ActionRow(
                        QaflIcons.Sync,
                        stringResource(R.string.settings_check_updates),
                        checkSubtitle,
                        if (state.manualCheckStatus == ManualCheckStatus.Checking) null else actions.onCheckUpdates,
                        modifier = Modifier.testTag(SETTINGS_CHECK_UPDATES_TAG),
                    )
                    ActionRow(QaflIcons.Note, stringResource(R.string.settings_licences), null, actions.onLicences)
                    ActionRow(QaflIcons.ShieldOk, stringResource(R.string.settings_verify), stringResource(R.string.verify_later), null)
                }
                Group(null) {
                    ActionRow(QaflIcons.Info, stringResource(R.string.first_run_howto), null, actions.onHowTo)
                }
            }
        }
    }
}

/** Password and Fingerprint as two tiles with a radio under each (spec §1.7, R9 pattern). */
@Composable
private fun UnlockTiles(fingerprint: Boolean, fingerprintAvailable: Boolean, onPick: (Boolean) -> Unit) {
    val m = Qafl.metrics
    Row(Modifier.fillMaxWidth().padding(bottom = m.space8), horizontalArrangement = Arrangement.spacedBy(m.space10)) {
        UnlockTile(QaflIcons.Key, stringResource(R.string.unlock_method_password), !fingerprint, true, Modifier.weight(1f)) { onPick(false) }
        UnlockTile(QaflIcons.FingerprintSmall, stringResource(R.string.unlock_method_fingerprint), fingerprint, fingerprintAvailable, Modifier.weight(1f)) { onPick(true) }
    }
}

@Composable
private fun UnlockTile(icon: ImageVector, label: String, selected: Boolean, enabled: Boolean, modifier: Modifier, onClick: () -> Unit) {
    val c = Qafl.colors
    val m = Qafl.metrics
    val shape = RoundedCornerShape(m.radiusCard)
    Column(
        modifier
            .focusRing(m.radiusCard)
            .clip(shape)
            .background(c.card)
            .border(if (selected) m.focusRingWidth else m.borderThin, if (selected) c.accent else c.hairline, shape)
            .selectable(selected = selected, enabled = enabled, role = Role.RadioButton, onClick = onClick)
            .padding(vertical = m.space16, horizontal = m.space12),
        horizontalAlignment = Alignment.CenterHorizontally,
        verticalArrangement = Arrangement.spacedBy(m.space10),
    ) {
        Box(Modifier.size(m.softIcon).clip(CircleShape).background(c.tint), contentAlignment = Alignment.Center) {
            QIcon(icon, if (enabled) c.tintText else c.disabledContent)
        }
        Text(label, style = Qafl.type.bodySmallStrong, color = if (enabled) c.text else c.disabledContent)
        Radio(selected)
    }
}

@Composable
private fun Label(text: String) {
    val m = Qafl.metrics
    Text(
        text,
        style = Qafl.type.label,
        color = Qafl.colors.textSecondary,
        modifier = Modifier.padding(start = m.space4, top = m.space16, bottom = m.space8).semantics { heading() },
    )
}

@Composable
private fun Hint(text: String) {
    val m = Qafl.metrics
    Text(text, style = Qafl.type.caption, color = Qafl.colors.textSecondary, modifier = Modifier.padding(horizontal = m.space4))
}

/** A section header above its card, then the card (polish guide C: headers sit outside). */
@Composable
private fun Group(title: String?, content: @Composable ColumnScope.() -> Unit) {
    if (title != null) Label(title) else androidx.compose.foundation.layout.Spacer(Modifier.padding(top = Qafl.metrics.space8))
    SettingsCard(content)
}

/** A grouped card whose rows are separated by inset hairlines, never above the first or below the last. */
@Composable
private fun SettingsCard(content: @Composable ColumnScope.() -> Unit) {
    val c = Qafl.colors
    val m = Qafl.metrics
    val shape = RoundedCornerShape(m.radiusCard)
    Column(
        Modifier.fillMaxWidth().clip(shape).background(c.card).border(m.borderThin, c.hairline, shape).padding(vertical = m.space4),
        content = content,
    )
}

@Composable
private fun RowShell(icon: ImageVector, modifier: Modifier = Modifier, content: @Composable RowScope.() -> Unit) {
    val c = Qafl.colors
    val m = Qafl.metrics
    Row(
        modifier
            .fillMaxWidth()
            .heightIn(min = m.sheetActionHeight)
            .padding(start = m.space14, end = m.space12, top = m.space10, bottom = m.space10),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(m.space12),
    ) {
        Box(Modifier.size(m.softIconCircle).clip(CircleShape).background(c.tint), contentAlignment = Alignment.Center) {
            QIcon(icon, c.tintText, size = m.icon)
        }
        content()
    }
}

@Composable
private fun NavRow(icon: ImageVector, title: String, value: String?, page: SettingsPage, onOpen: (SettingsPage) -> Unit) {
    ValueRow(icon, title, value, Modifier.testTag(settingsPageTag(page))) { onOpen(page) }
}

/** Title on the start side, the current value and a chevron at the end. */
@Composable
private fun ValueRow(icon: ImageVector, title: String, value: String?, modifier: Modifier = Modifier, onClick: () -> Unit) {
    val c = Qafl.colors
    val m = Qafl.metrics
    RowShell(icon, modifier.focusRing(m.radiusIconButton).clickable(role = Role.Button, onClick = onClick)) {
        Text(title, style = Qafl.type.bodyStrong, color = c.text, modifier = Modifier.weight(1f))
        if (!value.isNullOrEmpty()) Text(value, style = Qafl.type.caption, color = c.textSecondary, maxLines = 1)
        DirectionalIcon(QaflIcons.Chevron, c.textSecondary, size = m.iconSmall)
    }
}

/** A switch with one line under its title (spec §1.7). */
@Composable
private fun ToggleRow(
    icon: ImageVector,
    title: String,
    subtitle: String?,
    checked: Boolean,
    enabled: Boolean = true,
    onChange: (Boolean) -> Unit,
) {
    val c = Qafl.colors
    val t = Qafl.type
    val m = Qafl.metrics
    RowShell(
        icon,
        Modifier
            .focusRing(m.radiusIconButton)
            .toggleable(value = checked, enabled = enabled, role = Role.Switch, onValueChange = onChange),
    ) {
        Column(Modifier.weight(1f)) {
            Text(title, style = t.bodyStrong, color = if (enabled) c.text else c.textSecondary)
            if (subtitle != null) Text(subtitle, style = t.caption, color = c.textSecondary)
        }
        Switch(
            checked = checked,
            onCheckedChange = null,
            enabled = enabled,
            colors = SwitchDefaults.colors(
                checkedThumbColor = c.onAccent,
                checkedTrackColor = c.accent,
                uncheckedThumbColor = c.inputBorder,
                uncheckedTrackColor = c.screen,
                uncheckedBorderColor = c.inputBorder,
            ),
        )
    }
}

@Composable
private fun ActionRow(
    icon: ImageVector,
    title: String,
    subtitle: String?,
    onClick: (() -> Unit)?,
    modifier: Modifier = Modifier,
) {
    val c = Qafl.colors
    val t = Qafl.type
    val m = Qafl.metrics
    RowShell(
        icon,
        modifier.then(
            if (onClick != null) Modifier.focusRing(m.radiusIconButton).clickable(role = Role.Button, onClick = onClick) else Modifier,
        ),
    ) {
        Column(Modifier.weight(1f)) {
            Text(title, style = t.bodyStrong, color = c.text)
            if (!subtitle.isNullOrEmpty()) Text(subtitle, style = t.caption, color = c.textSecondary)
        }
        if (onClick != null) DirectionalIcon(QaflIcons.Chevron, c.textSecondary, size = m.iconSmall)
    }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun AccentRow(selected: QaflAccent, onSelect: (QaflAccent) -> Unit) {
    val c = Qafl.colors
    val t = Qafl.type
    val m = Qafl.metrics
    val names = mapOf(
        QaflAccent.Teal to R.string.accent_teal,
        QaflAccent.Blue to R.string.accent_blue,
        QaflAccent.Indigo to R.string.accent_indigo,
        QaflAccent.Violet to R.string.accent_violet,
        QaflAccent.Berry to R.string.accent_berry,
        QaflAccent.Graphite to R.string.accent_graphite,
    )
    RowShell(QaflIcons.Palette) {
        Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(m.space8)) {
            Text(stringResource(R.string.settings_accent), style = t.bodyStrong, color = c.text)
            FlowRow(horizontalArrangement = Arrangement.spacedBy(m.space4)) {
                for (accent in QaflAccent.entries) {
                    val on = accent == selected
                    val name = stringResource(names.getValue(accent))
                    val swatch = qaflColors(c.isDark, accent).accent
                    Box(
                        Modifier
                            .size(m.minTouchTarget)
                            .focusRing(m.radiusToast)
                            .clip(CircleShape)
                            .selectable(selected = on, role = Role.RadioButton) { onSelect(accent) }
                            .semantics {
                                contentDescription = name
                                stateDescription = name
                            },
                        contentAlignment = Alignment.Center,
                    ) {
                        Box(
                            Modifier
                                .size(m.countdownRing)
                                .then(if (on) Modifier.border(m.borderStrong, c.text, CircleShape) else Modifier)
                                .padding(if (on) m.space4 else 0.dp)
                                .clip(CircleShape)
                                .background(swatch),
                        )
                    }
                }
            }
        }
    }
}

private fun UpdateState.releaseOrNull(): ReleaseInfo? = when (this) {
    is UpdateState.Available -> release
    is UpdateState.Downloading -> release
    is UpdateState.Verifying -> release
    is UpdateState.NeedsInstallPermission -> release
    is UpdateState.Installing -> release
    is UpdateState.Failed -> release
    UpdateState.Idle -> null
}

/** Calm update banner shown at the top of Settings (and About) when a newer Qafl release exists. */
@Composable
private fun UpdateBannerCard(state: UpdateState, actions: SettingsActions) {
    val c = Qafl.colors
    val t = Qafl.type
    val m = Qafl.metrics
    val shape = RoundedCornerShape(m.radiusCard)
    val isFailed = state is UpdateState.Failed
    val borderColor = when (state) {
        is UpdateState.Failed -> c.danger
        is UpdateState.Available, is UpdateState.NeedsInstallPermission -> c.accent
        else -> c.hairline
    }
    val iconBg = if (isFailed) c.attention else c.tint
    val iconTint = if (isFailed) c.attentionText else c.tintText
    val icon = if (isFailed) QaflIcons.ShieldWarn else QaflIcons.Download

    Column(
        Modifier
            .fillMaxWidth()
            .padding(top = m.space4, bottom = m.space8)
            .clip(shape)
            .background(c.card)
            .border(m.borderThin, borderColor, shape)
            .padding(m.space16)
            .testTag(SETTINGS_UPDATE_CARD_TAG),
        verticalArrangement = Arrangement.spacedBy(m.space12),
    ) {
        Row(
            verticalAlignment = Alignment.CenterVertically,
            horizontalArrangement = Arrangement.spacedBy(m.space12),
        ) {
            Box(Modifier.size(m.softIconCircle).clip(CircleShape).background(iconBg), contentAlignment = Alignment.Center) {
                QIcon(icon, iconTint, size = m.icon)
            }
            Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(m.space2)) {
                val headline = when (state) {
                    is UpdateState.Available -> stringResource(R.string.update_available, state.release.version)
                    is UpdateState.Downloading -> stringResource(R.string.update_downloading, state.release.version)
                    is UpdateState.Verifying -> stringResource(R.string.update_verifying)
                    is UpdateState.NeedsInstallPermission -> stringResource(R.string.update_permission_title)
                    is UpdateState.Installing -> stringResource(R.string.update_installing, state.release.version)
                    is UpdateState.Failed -> when (state.failure) {
                        UpdateFailure.VerificationFailed -> stringResource(R.string.update_error_verify)
                        UpdateFailure.DownloadFailed -> stringResource(R.string.update_error_download)
                        UpdateFailure.InstallFailed -> stringResource(R.string.update_error_install)
                    }
                    UpdateState.Idle -> ""
                }
                Text(
                    headline,
                    style = t.bodyStrong,
                    color = if (isFailed) c.danger else c.text,
                    modifier = if (isFailed) Modifier.semantics { liveRegion = LiveRegionMode.Assertive } else Modifier,
                )
                val subtitle = when (state) {
                    is UpdateState.Downloading -> if (state.totalBytes > 0L) {
                        val pct = ((state.downloadedBytes * 100L) / state.totalBytes).coerceIn(0L, 100L)
                        "$pct%"
                    } else {
                        null
                    }
                    is UpdateState.NeedsInstallPermission -> stringResource(R.string.update_permission_explain)
                    else -> null
                }
                if (subtitle != null) {
                    Text(subtitle, style = t.caption, color = c.textSecondary)
                }
            }
        }

        when (state) {
            is UpdateState.Downloading -> {
                val barModifier = Modifier
                    .fillMaxWidth()
                    .height(m.strengthBarHeight)
                    .clip(RoundedCornerShape(m.radiusXs))
                if (state.totalBytes > 0L) {
                    val progress = (state.downloadedBytes.toFloat() / state.totalBytes.toFloat()).coerceIn(0f, 1f)
                    LinearProgressIndicator(progress = { progress }, modifier = barModifier, color = c.accent, trackColor = c.hairline)
                } else {
                    LinearProgressIndicator(modifier = barModifier, color = c.accent, trackColor = c.hairline)
                }
                QaflButton(
                    text = stringResource(R.string.cancel),
                    onClick = actions.onCancelUpdate,
                    modifier = Modifier.fillMaxWidth().testTag(SETTINGS_UPDATE_CANCEL_TAG),
                    primary = false,
                )
            }
            is UpdateState.Verifying -> {
                LinearProgressIndicator(
                    modifier = Modifier
                        .fillMaxWidth()
                        .height(m.strengthBarHeight)
                        .clip(RoundedCornerShape(m.radiusXs)),
                    color = c.accent,
                    trackColor = c.hairline,
                )
            }
            is UpdateState.Installing -> {
                LinearProgressIndicator(
                    modifier = Modifier
                        .fillMaxWidth()
                        .height(m.strengthBarHeight)
                        .clip(RoundedCornerShape(m.radiusXs)),
                    color = c.accent,
                    trackColor = c.hairline,
                )
                QaflButton(
                    text = stringResource(R.string.cancel),
                    onClick = actions.onCancelUpdate,
                    modifier = Modifier.fillMaxWidth().testTag(SETTINGS_UPDATE_CANCEL_TAG),
                    primary = false,
                )
            }
            is UpdateState.NeedsInstallPermission -> {
                Row(
                    Modifier.fillMaxWidth(),
                    horizontalArrangement = Arrangement.spacedBy(m.space10),
                ) {
                    QaflButton(
                        text = stringResource(R.string.cancel),
                        onClick = actions.onCancelUpdate,
                        modifier = Modifier.weight(1f).testTag(SETTINGS_UPDATE_CANCEL_TAG),
                        primary = false,
                    )
                    QaflButton(
                        text = stringResource(R.string.update_allow_installs),
                        onClick = actions.onAllowInstalls,
                        modifier = Modifier.weight(1f).testTag(SETTINGS_UPDATE_ALLOW_TAG),
                    )
                }
            }
            is UpdateState.Available, is UpdateState.Failed -> {
                val release = state.releaseOrNull()
                if (release != null) {
                    Row(
                        Modifier.fillMaxWidth(),
                        verticalAlignment = Alignment.CenterVertically,
                        horizontalArrangement = Arrangement.spacedBy(m.space10),
                    ) {
                        QaflButton(
                            text = stringResource(R.string.update_action),
                            onClick = actions.onStartUpdate,
                            modifier = Modifier.weight(1f).testTag(SETTINGS_UPDATE_ACTION_TAG),
                        )
                        TextLink(
                            text = stringResource(R.string.update_whats_new),
                            onClick = { actions.onWhatsNew(release.htmlUrl) },
                            modifier = Modifier.testTag(SETTINGS_UPDATE_WHATS_NEW_TAG),
                        )
                    }
                }
            }
            UpdateState.Idle -> Unit
        }
    }
}

fun settingsPageTag(page: SettingsPage) = "settings-page-${page.name}"

const val SETTINGS_UPDATE_CARD_TAG = "settings-update-card"
const val SETTINGS_UPDATE_ACTION_TAG = "settings-update-action"
const val SETTINGS_UPDATE_WHATS_NEW_TAG = "settings-update-whats-new"
const val SETTINGS_UPDATE_CANCEL_TAG = "settings-update-cancel"
const val SETTINGS_UPDATE_ALLOW_TAG = "settings-update-allow"
const val SETTINGS_CHECK_UPDATES_TAG = "settings-check-updates"
