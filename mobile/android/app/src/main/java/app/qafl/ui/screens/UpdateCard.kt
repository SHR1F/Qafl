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
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.Row
import androidx.compose.foundation.layout.fillMaxWidth
import androidx.compose.foundation.layout.height
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.shape.RoundedCornerShape
import androidx.compose.material3.LinearProgressIndicator
import androidx.compose.material3.Text
import androidx.compose.runtime.Composable
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.draw.clip
import androidx.compose.ui.platform.LocalDensity
import androidx.compose.ui.platform.testTag
import androidx.compose.ui.res.stringResource
import androidx.compose.ui.semantics.LiveRegionMode
import androidx.compose.ui.semantics.liveRegion
import androidx.compose.ui.semantics.semantics
import app.qafl.R
import app.qafl.ui.components.QIcon
import app.qafl.ui.components.QaflButton
import app.qafl.ui.components.QaflIcons
import app.qafl.ui.components.STACK_FONT
import app.qafl.ui.components.TextAction
import app.qafl.ui.theme.Qafl
import app.qafl.update.ReleaseInfo
import app.qafl.update.UpdateFailure
import app.qafl.update.UpdateState

internal fun UpdateState.releaseOrNull(): ReleaseInfo? = when (this) {
    is UpdateState.Available -> release
    is UpdateState.Downloading -> release
    is UpdateState.Verifying -> release
    is UpdateState.NeedsInstallPermission -> release
    is UpdateState.Installing -> release
    is UpdateState.Failed -> release
    UpdateState.Idle -> null
}

@Composable
private fun headline(state: UpdateState): String = when (state) {
    is UpdateState.Available -> stringResource(R.string.update_available, state.release.version)
    is UpdateState.Downloading -> stringResource(R.string.update_downloading, state.release.version)
    is UpdateState.Verifying -> stringResource(R.string.update_verifying)
    is UpdateState.NeedsInstallPermission -> stringResource(R.string.update_permission_title)
    is UpdateState.Installing -> stringResource(R.string.update_installing, state.release.version)
    is UpdateState.Failed -> stringResource(
        when (state.failure) {
            UpdateFailure.VerificationFailed -> R.string.update_error_verify
            UpdateFailure.DownloadFailed -> R.string.update_error_download
            UpdateFailure.InstallFailed -> R.string.update_error_install
        },
    )
    UpdateState.Idle -> ""
}

/** A newer Qafl, from the news to the installer: calm on the soft green, amber when it went wrong. */
@Composable
internal fun UpdateCard(state: UpdateState, actions: SettingsActions) {
    val c = Qafl.colors
    val m = Qafl.metrics
    val failed = state is UpdateState.Failed
    val ink = if (failed) c.attentionText else c.tintText
    Column(
        Modifier
            .fillMaxWidth()
            .clip(RoundedCornerShape(m.radiusCard))
            .background(if (failed) c.attention else c.tint)
            .padding(horizontal = m.space18, vertical = m.space16)
            .testTag(SETTINGS_UPDATE_CARD_TAG),
        verticalArrangement = Arrangement.spacedBy(m.space12),
    ) {
        Row(horizontalArrangement = Arrangement.spacedBy(m.space12)) {
            QIcon(if (failed) QaflIcons.ShieldWarn else QaflIcons.Download, ink, modifier = Modifier.padding(top = m.space2))
            Column(Modifier.weight(1f), verticalArrangement = Arrangement.spacedBy(m.space2)) {
                Text(
                    headline(state),
                    style = Qafl.type.bodyStrong,
                    color = if (failed) ink else c.text,
                    modifier = if (failed) Modifier.semantics { liveRegion = LiveRegionMode.Assertive } else Modifier,
                )
                val detail = when {
                    state is UpdateState.Downloading && state.totalBytes > 0L -> "${((state.downloadedBytes * 100L) / state.totalBytes).coerceIn(0L, 100L)}%"
                    state is UpdateState.NeedsInstallPermission -> stringResource(R.string.update_permission_explain)
                    else -> null
                }
                if (detail != null) Text(detail, style = Qafl.type.bodySmall, color = c.textSecondary)
            }
        }
        val bar = Modifier.fillMaxWidth().height(m.strengthBarHeight).clip(RoundedCornerShape(m.radiusXs))
        when {
            state is UpdateState.Downloading && state.totalBytes > 0L -> {
                val done = (state.downloadedBytes.toFloat() / state.totalBytes).coerceIn(0f, 1f)
                LinearProgressIndicator(progress = { done }, modifier = bar, color = c.accent, trackColor = c.card, drawStopIndicator = {})
            }
            state is UpdateState.Downloading || state is UpdateState.Verifying || state is UpdateState.Installing ->
                LinearProgressIndicator(modifier = bar, color = c.accent, trackColor = c.card)
        }
        when (state) {
            is UpdateState.Available, is UpdateState.Failed -> {
                val release = state.releaseOrNull()
                if (release != null) {
                    CardButtons(
                        { QaflButton(stringResource(R.string.update_action), actions.onStartUpdate, it.testTag(SETTINGS_UPDATE_ACTION_TAG)) },
                        { TextAction(stringResource(R.string.update_whats_new), { actions.onWhatsNew(release.htmlUrl) }, it.testTag(SETTINGS_UPDATE_WHATS_NEW_TAG)) },
                    )
                }
            }
            is UpdateState.NeedsInstallPermission -> CardButtons(
                { QaflButton(stringResource(R.string.update_allow_installs), actions.onAllowInstalls, it.testTag(SETTINGS_UPDATE_ALLOW_TAG)) },
                { TextAction(stringResource(R.string.cancel), actions.onCancelUpdate, it.testTag(SETTINGS_UPDATE_CANCEL_TAG)) },
            )
            is UpdateState.Downloading, is UpdateState.Installing ->
                TextAction(stringResource(R.string.cancel), actions.onCancelUpdate, Modifier.testTag(SETTINGS_UPDATE_CANCEL_TAG))
            is UpdateState.Verifying, UpdateState.Idle -> Unit
        }
    }
}

/** The bolt and the words beside it, or under it when the text is large. */
@Composable
private fun CardButtons(main: @Composable (Modifier) -> Unit, other: @Composable (Modifier) -> Unit) {
    val m = Qafl.metrics
    if (LocalDensity.current.fontScale >= STACK_FONT) {
        Column(verticalArrangement = Arrangement.spacedBy(m.space8)) {
            main(Modifier.fillMaxWidth())
            other(Modifier.fillMaxWidth())
        }
    } else {
        Row(verticalAlignment = Alignment.CenterVertically, horizontalArrangement = Arrangement.spacedBy(m.space8)) {
            main(Modifier.weight(1f))
            other(Modifier)
        }
    }
}

const val SETTINGS_UPDATE_CARD_TAG = "settings-update-card"
const val SETTINGS_UPDATE_ACTION_TAG = "settings-update-action"
const val SETTINGS_UPDATE_WHATS_NEW_TAG = "settings-update-whats-new"
const val SETTINGS_UPDATE_CANCEL_TAG = "settings-update-cancel"
const val SETTINGS_UPDATE_ALLOW_TAG = "settings-update-allow"
