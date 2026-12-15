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
import androidx.compose.foundation.clickable
import androidx.compose.foundation.layout.Arrangement
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.ExperimentalLayoutApi
import androidx.compose.foundation.layout.FlowRow
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.RowScope
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.heightIn
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.layout.size
import androidx.compose.foundation.layout.statusBarsPadding
import androidx.compose.foundation.rememberScrollState
import androidx.compose.foundation.selection.selectable
import androidx.compose.foundation.selection.toggleable
import androidx.compose.foundation.shape.CircleShape
import androidx.compose.foundation.verticalScroll
import androidx.compose.material3.Switch
import androidx.compose.material3.SwitchDefaults
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.graphics.vector.ImageVector
import androidx.compose.ui.res.pluralStringResource
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.Role
import androidx.compose.ui.semantics.contentDescription
import androidx.compose.ui.semantics.heading
import androidx.compose.ui.semantics.semantics
import androidx.compose.ui.semantics.stateDescription
import androidx.compose.ui.unit.Dp
import androidx.compose.ui.unit.dp
import app.qafl.R
import app.qafl.data.AppSettings
import app.qafl.data.VaultRef
import app.qafl.ui.components.DirectionalIcon
import app.qafl.ui.components.GroupCard
import app.qafl.ui.components.QaflChip
import app.qafl.ui.components.QaflIcons
import app.qafl.ui.components.RowDivider
import app.qafl.ui.components.SectionLabel
import app.qafl.ui.components.SoftIcon
import app.qafl.ui.components.focusRing
import app.qafl.ui.theme.Qafl
import app.qafl.ui.theme.QaflAccent
import app.qafl.ui.theme.ThemeMode
import app.qafl.ui.theme.qaflColors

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
)

/** The Settings tab (MOBILE.md §5.7): short, in the design's order. */
@Composable
fun SettingsTab(state: SettingsTabState, actions: SettingsActions, bottomPadding: Dp) {
    val c = Qafl.colors
    val t = Qafl.type
    val s = state.settings
    Column(
        Modifier
            .fillMaxSize()
            .background(c.screen)
            .statusBarsPadding()
            .verticalScroll(rememberScrollState())
            .padding(start = 20.dp, end = 20.dp, top = 20.dp, bottom = bottomPadding + 24.dp),
        verticalArrangement = Arrangement.spacedBy(8.dp),
    ) {
        Text(stringResource(R.string.tab_settings), style = t.largeTitle, color = c.text, modifier = Modifier.semantics { heading() })

        Section(stringResource(R.string.settings_unlock)) {
            ToggleRow(
                QaflIcons.FingerprintSmall,
                stringResource(R.string.settings_biometric),
                if (state.biometricAvailable) stringResource(R.string.settings_biometric_sub) else stringResource(R.string.settings_biometric_unavailable),
                s.biometric && state.biometricAvailable,
                enabled = state.biometricAvailable,
            ) { on -> actions.onChange { it.copy(biometric = on) } }
            RowDivider()
            ChoiceRow(
                QaflIcons.Key,
                stringResource(R.string.settings_password_every),
                AppSettings.PASSWORD_EVERY_DAYS.map { it to pluralStringResource(R.plurals.days_short, it, it) },
                s.passwordEveryDays,
            ) { v -> actions.onChange { it.copy(passwordEveryDays = v) } }
            RowDivider()
            ToggleRow(
                QaflIcons.Lock,
                stringResource(R.string.settings_lock_screen_off),
                null,
                s.lockOnScreenOff,
            ) { on -> actions.onChange { it.copy(lockOnScreenOff = on) } }
            RowDivider()
            ChoiceRow(
                QaflIcons.Timer,
                stringResource(R.string.settings_lock_after),
                AppSettings.AUTO_LOCK_MINUTES.map { it to stringResource(R.string.minutes_short, it) },
                s.autoLockMinutes,
            ) { v -> actions.onChange { it.copy(autoLockMinutes = v) } }
        }

        if (state.showAutofill) {
            Section(stringResource(R.string.settings_autofill)) {
                ActionRow(
                    QaflIcons.Layers,
                    stringResource(R.string.settings_autofill_turn_on),
                    stringResource(if (state.autofillEnabled) R.string.settings_autofill_on else R.string.settings_autofill_off),
                    actions.onAutofillSetup,
                )
                RowDivider()
                ToggleRow(QaflIcons.Layers, stringResource(R.string.settings_inline), null, s.inlineSuggestions) { on ->
                    actions.onChange { it.copy(inlineSuggestions = on) }
                }
                RowDivider()
                ToggleRow(QaflIcons.Globe, stringResource(R.string.settings_browsers), null, s.autofillInBrowsers) { on ->
                    actions.onChange { it.copy(autofillInBrowsers = on) }
                }
                RowDivider()
                ToggleRow(QaflIcons.Plus, stringResource(R.string.settings_offer_save), stringResource(R.string.settings_offer_save_sub), s.offerToSave) { on ->
                    actions.onChange { it.copy(offerToSave = on) }
                }
                RowDivider()
                ToggleRow(QaflIcons.Timer, stringResource(R.string.settings_copy_code), stringResource(R.string.settings_copy_code_sub), s.copyCodeAfterFill) { on ->
                    actions.onChange { it.copy(copyCodeAfterFill = on) }
                }
                if (state.showPasskeys) {
                    RowDivider()
                    ActionRow(
                        QaflIcons.Passkey,
                        stringResource(R.string.settings_passkeys),
                        stringResource(R.string.settings_passkeys_sub),
                        actions.onPasskeySetup,
                    )
                }
            }
        }

        Section(stringResource(R.string.settings_clipboard)) {
            ChoiceRow(
                QaflIcons.Clipboard,
                stringResource(R.string.settings_clear_after),
                AppSettings.CLIPBOARD_SECONDS.map { it to stringResource(R.string.seconds_short, it) },
                s.clipboardSeconds,
            ) { v -> actions.onChange { it.copy(clipboardSeconds = v) } }
        }

        Section(stringResource(R.string.settings_appearance)) {
            ChoiceRow(
                QaflIcons.Palette,
                stringResource(R.string.settings_theme),
                listOf(
                    ThemeMode.System to stringResource(R.string.theme_system),
                    ThemeMode.Light to stringResource(R.string.theme_light),
                    ThemeMode.Dark to stringResource(R.string.theme_dark),
                ),
                s.theme,
            ) { v -> actions.onChange { it.copy(theme = v) } }
            RowDivider()
            AccentRow(s.accent) { a -> actions.onChange { it.copy(accent = a) } }
        }

        Section(stringResource(R.string.settings_security)) {
            ToggleRow(
                QaflIcons.ShieldOk,
                stringResource(R.string.settings_screenshots),
                stringResource(R.string.settings_screenshots_sub),
                s.allowScreenshots,
            ) { on -> actions.onChange { it.copy(allowScreenshots = on) } }
            RowDivider()
            ToggleRow(QaflIcons.Search, stringResource(R.string.settings_keyboard), null, s.keyboardOnVault) { on ->
                actions.onChange { it.copy(keyboardOnVault = on) }
            }
            RowDivider()
            ActionRow(QaflIcons.Lock, stringResource(R.string.settings_lock_all), null, actions.onLockAll)
        }

        Section(stringResource(R.string.settings_vaults)) {
            state.vaults.forEachIndexed { i, v ->
                if (i > 0) RowDivider()
                val current = v.uri == state.currentVaultUri
                ActionRow(
                    QaflIcons.Vault,
                    v.name,
                    state.places[v.uri].orEmpty() + if (current) " · " + stringResource(R.string.vault_open_now) else "",
                    { actions.onOpenVault(v) },
                )
            }
            if (state.vaults.isNotEmpty()) RowDivider()
            ActionRow(QaflIcons.File, stringResource(R.string.open_another_vault), null, actions.onOpenAnother)
            RowDivider()
            ActionRow(QaflIcons.Plus, stringResource(R.string.create_vault), null, actions.onCreateVault)
        }

        Section(stringResource(R.string.settings_about)) {
            ActionRow(QaflIcons.Info, stringResource(R.string.settings_version), state.version, null)
            RowDivider()
            ActionRow(QaflIcons.Note, stringResource(R.string.settings_licences), null, actions.onLicences)
            RowDivider()
            ActionRow(QaflIcons.ShieldOk, stringResource(R.string.settings_verify), stringResource(R.string.settings_verify_sub), actions.onVerifyRelease)
        }
    }
}

@Composable
private fun Section(title: String, content: @Composable () -> Unit) {
    SectionLabel(title, Modifier.padding(top = 14.dp, bottom = 2.dp))
    GroupCard { content() }
}

@Composable
private fun RowShell(icon: ImageVector, modifier: Modifier = Modifier, content: @Composable RowScope.() -> Unit) {
    val c = Qafl.colors
    Row(
        modifier
            .fillMaxWidth()
            .heightIn(min = 64.dp)
            .padding(start = 14.dp, end = 14.dp, top = 10.dp, bottom = 10.dp),
        verticalAlignment = Alignment.CenterVertically,
        horizontalArrangement = Arrangement.spacedBy(12.dp),
    ) {
        SoftIcon(icon, c.tint, c.tintText)
        content()
    }
}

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

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun <T> ChoiceRow(icon: ImageVector, title: String, options: List<Pair<T, String>>, selected: T, onSelect: (T) -> Unit) {
    val c = Qafl.colors
    val t = Qafl.type
    RowShell(icon) {
        Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            Text(title, style = t.bodyStrong, color = c.text)
            FlowRow(horizontalArrangement = Arrangement.spacedBy(8.dp), verticalArrangement = Arrangement.spacedBy(8.dp)) {
                for ((value, label) in options) QaflChip(label, value == selected, role = Role.RadioButton) { onSelect(value) }
            }
        }
    }
}

@Composable
private fun ActionRow(icon: ImageVector, title: String, subtitle: String?, onClick: (() -> Unit)?) {
    val c = Qafl.colors
    val t = Qafl.type
    val m = Qafl.metrics
    RowShell(
        icon,
        if (onClick != null) Modifier.focusRing(m.radiusIconButton).clickable(role = Role.Button, onClick = onClick) else Modifier,
    ) {
        Column(Modifier.weight(1f)) {
            Text(title, style = t.bodyStrong, color = c.text)
            if (!subtitle.isNullOrEmpty()) Text(subtitle, style = t.caption, color = c.textSecondary)
        }
        if (onClick != null) DirectionalIcon(QaflIcons.Chevron, c.textSecondary, size = 18.dp)
    }
}

@OptIn(ExperimentalLayoutApi::class)
@Composable
private fun AccentRow(selected: QaflAccent, onSelect: (QaflAccent) -> Unit) {
    val c = Qafl.colors
    val t = Qafl.type
    val names = mapOf(
        QaflAccent.Teal to R.string.accent_teal,
        QaflAccent.Blue to R.string.accent_blue,
        QaflAccent.Indigo to R.string.accent_indigo,
        QaflAccent.Violet to R.string.accent_violet,
        QaflAccent.Berry to R.string.accent_berry,
        QaflAccent.Graphite to R.string.accent_graphite,
    )
    RowShell(QaflIcons.Palette) {
        Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(8.dp)) {
            Text(stringResource(R.string.settings_accent), style = t.bodyStrong, color = c.text)
            FlowRow(horizontalArrangement = Arrangement.spacedBy(4.dp)) {
                for (accent in QaflAccent.entries) {
                    val on = accent == selected
                    val name = stringResource(names.getValue(accent))
                    val swatch = qaflColors(c.isDark, accent).accent
                    Box(
                        Modifier
                            .size(48.dp)
                            .focusRing(Qafl.metrics.radiusToast)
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
                                .size(34.dp)
                                .then(if (on) Modifier.border(2.dp, c.text, CircleShape) else Modifier)
                                .padding(if (on) 4.dp else 0.dp)
                                .clip(CircleShape)
                                .background(swatch),
                        )
                    }
                }
            }
        }
    }
}
