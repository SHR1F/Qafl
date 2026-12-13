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

package app.qafl.ui

import androidx.activity.compose.BackHandler
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.padding
import androidx.compose.runtime.Composable
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.withFrameNanos
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.dp
import app.qafl.BuildConfig
import app.qafl.R
import app.qafl.data.OpenVault
import app.qafl.ui.components.QaflNavBar
import app.qafl.ui.components.QaflToast
import app.qafl.ui.components.Tab
import app.qafl.ui.components.fieldLabel
import app.qafl.ui.screens.CodesTab
import app.qafl.ui.screens.CodesTabState
import app.qafl.ui.screens.CreateVaultScreen
import app.qafl.ui.screens.FirstRunScreen
import app.qafl.ui.screens.HowToScreen
import app.qafl.ui.screens.ItemActions
import app.qafl.ui.screens.ItemScreen
import app.qafl.ui.screens.ItemScreenState
import app.qafl.ui.screens.LargeTypeScreen
import app.qafl.ui.screens.LicencesScreen
import app.qafl.ui.screens.QuickAction
import app.qafl.ui.screens.QuickActionsContent
import app.qafl.ui.screens.QaflSheet
import app.qafl.ui.screens.SafetyCheck
import app.qafl.ui.screens.SafetyListScreen
import app.qafl.ui.screens.SafetyTab
import app.qafl.ui.screens.SettingsActions
import app.qafl.ui.screens.SettingsTab
import app.qafl.ui.screens.SettingsTabState
import app.qafl.ui.screens.UnlockScreen
import app.qafl.ui.screens.VaultSwitcherContent
import app.qafl.ui.screens.VaultTab
import app.qafl.ui.screens.VaultTabActions
import app.qafl.ui.screens.WifiQrContent
import app.qafl.ui.theme.Qafl
import kotlinx.coroutines.delay

/** The whole app: the base screen (first run, unlock or the tabs), pages on top, sheets. */
@Composable
fun QaflAppUi(controller: AppController) {
    val graph = controller.graph
    val open by graph.session.open.collectAsState()
    val selected by graph.session.selected.collectAsState()
    val c = Qafl.colors

    BackHandler(enabled = controller.routes.isNotEmpty() || controller.sheet != null) {
        if (controller.sheet == null && controller.routes.lastOrNull() is Route.Edit) controller.editBack() else controller.back()
    }
    BackHandler(enabled = controller.routes.isEmpty() && controller.sheet == null && open != null && controller.tab != Tab.Vault) {
        controller.tab = Tab.Vault
    }

    Box(Modifier.fillMaxSize().background(c.screen)) {
        val top = controller.routes.lastOrNull()
        val current = open
        when {
            top is Route.HowTo -> HowToScreen(onBack = { controller.back() }, onOpen = { controller.host?.pickVaultFile() })
            top is Route.Create -> CreateVaultScreen(
                state = controller.createState,
                onPasswordChanged = controller::onCreatePasswordChanged,
                onCreate = controller::startCreate,
                onBack = { controller.back() },
            )
            top is Route.Licences -> {
                val context = LocalContext.current
                val text = remember {
                    val gpl = context.getString(R.string.licence_intro)
                    val ofl = runCatching { context.assets.open("fonts/LICENSE.OFL.txt").bufferedReader().readText() }.getOrDefault("")
                    gpl + "\n\n" + ofl
                }
                LicencesScreen(text) { controller.back() }
            }
            current != null && top is Route.Edit -> {
                val edit = controller.edit
                if (edit == null) {
                    LaunchedEffect(Unit) { controller.discardEdit() }
                } else {
                    app.qafl.ui.screens.EditItemScreen(
                        edit,
                        app.qafl.ui.screens.EditActions(
                            onBack = controller::editBack,
                            onSave = controller::saveEdit,
                            onTitle = { v -> controller.updateEdit { it.copy(title = v) } },
                            onField = controller::setEditField,
                            onToggleReveal = controller::toggleEditReveal,
                            onGenerate = controller::openGenerator,
                            onUrl = { v -> controller.updateEdit { it.copy(url = v) } },
                            onNotes = { v -> controller.updateEdit { it.copy(notes = v) } },
                            onOtp = { v -> controller.updateEdit { it.copy(otp = v) } },
                            onScanOtp = { controller.startScan(forEdit = true) },
                            onFavorite = { v -> controller.updateEdit { it.copy(favorite = v) } },
                            onFolder = { controller.openFolderPicker(null) },
                            onDiscard = controller::discardEdit,
                            onKeepEditing = { controller.updateEdit { it.copy(confirmDiscard = false) } },
                        ),
                    )
                }
            }
            current != null && top is Route.Scan -> androidx.compose.runtime.key(controller.scanAttempt) {
                app.qafl.ui.screens.ScanScreen(
                    onText = { controller.onScanned(it, top.forEdit) },
                    onClose = { controller.back() },
                    message = controller.scanMessage,
                )
            }
            current != null && top is Route.Item -> ItemPage(controller, current, top.id)
            current != null && top is Route.LargeType -> {
                val value = controller.revealed[top.key]
                LaunchedEffect(top) { if (value == null) controller.toggleReveal(top.id, top.key) }
                LargeTypeScreen(fieldLabel(top.key), controller.revealed[top.key].orEmpty()) { controller.back() }
            }
            current != null && top is Route.SafetyList -> {
                val (title, body) = when (top.check) {
                    SafetyCheck.Reused -> R.string.check_reused to R.string.check_reused_explain
                    SafetyCheck.Weak -> R.string.check_weak to R.string.check_weak_explain
                    SafetyCheck.NoCode -> R.string.check_no_code to R.string.check_no_code_explain
                    SafetyCheck.Expiring -> R.string.check_expiring to R.string.check_expiring_explain
                }
                SafetyListScreen(
                    androidx.compose.ui.res.stringResource(title),
                    androidx.compose.ui.res.stringResource(body),
                    controller.safetyGroups(current, top.check),
                    onBack = { controller.back() },
                    onOpen = { controller.push(Route.Item(it.id)) },
                )
            }
            current != null -> MainTabs(controller, current)
            selected != null -> {
                val ref = selected!!
                LaunchedEffect(ref.uri) { controller.maybeAutoPrompt(ref) }
                UnlockScreen(
                    state = controller.unlockState(ref),
                    onPassword = { controller.unlockWithPassword(ref, it) },
                    onBiometric = { controller.unlockWithBiometric(ref) },
                    onChooseKeyFile = { controller.host?.pickKeyFile() },
                    onSwitchVault = { controller.sheet = app.qafl.ui.Sheet.Switcher },
                )
            }
            else -> FirstRunScreen(
                onOpen = { controller.host?.pickVaultFile() },
                onCreate = { controller.push(Route.Create) },
                onHowTo = { controller.push(Route.HowTo) },
            )
        }

        QaflToast(
            controller.toast.current,
            Modifier.align(Alignment.BottomCenter).padding(bottom = if (current != null && controller.routes.isEmpty()) 112.dp else 40.dp),
        )
    }

    when (val sheet = controller.sheet) {
        null -> Unit
        is Sheet.Switcher -> QaflSheet(onDismiss = { controller.sheet = null }) {
            val vaults = graph.session.knownVaults()
            VaultSwitcherContent(
                vaults = vaults,
                places = vaults.associate { it.uri to controller.placeName(it.place) },
                currentUri = open?.ref?.uri ?: selected?.uri,
                onPick = controller::switchTo,
                onOpenAnother = {
                    controller.sheet = null
                    controller.host?.pickVaultFile()
                },
                onCreate = {
                    controller.sheet = null
                    controller.push(Route.Create)
                },
            )
        }
        is Sheet.Quick -> QaflSheet(onDismiss = { controller.sheet = null }) {
            val item = sheet.item
            val detail = remember(item.id) { runCatching { open?.vault?.item(item.id) }.getOrNull() }
            val context = LocalContext.current
            QuickActionsContent(
                item = item,
                hasUsername = detail?.fields?.any { it.key == "UserName" } == true,
                hasPassword = detail?.fields?.any { it.key == "Password" } == true,
            ) { action ->
                controller.sheet = null
                when (action) {
                    QuickAction.CopyUsername -> controller.copyField(item.id, "UserName", context.getString(R.string.field_username))
                    QuickAction.CopyPassword -> controller.copyField(item.id, "Password", context.getString(R.string.field_password))
                    QuickAction.CopyCode -> controller.copyCode(item.id)
                    QuickAction.OpenSite -> controller.openSite(item)
                    QuickAction.Favorite -> controller.toggleFavorite(item)
                }
            }
        }
        is Sheet.WifiQr -> QaflSheet(onDismiss = { controller.sheet = null }) {
            WifiQrContent(sheet.network, sheet.payload)
        }
        is Sheet.TypePicker -> QaflSheet(onDismiss = { controller.sheet = null }) {
            app.qafl.ui.screens.TypePickerContent(
                sheet.showMore,
                onMore = { controller.sheet = Sheet.TypePicker(showMore = true) },
                onPick = controller::startNew,
            )
        }
        is Sheet.Generator -> QaflSheet(onDismiss = { controller.sheet = null }) {
            app.qafl.ui.screens.GeneratorContent(
                controller.generator,
                app.qafl.ui.screens.GeneratorActions(controller::changeGenerator, controller::regenerate, controller::useGenerated),
            )
        }
        is Sheet.ItemMenu -> QaflSheet(onDismiss = { controller.sheet = null }) {
            app.qafl.ui.screens.ItemMenuContent(
                hasHistory = sheet.hasHistory,
                onDuplicate = { controller.duplicate(sheet.item) },
                onMove = { controller.openFolderPicker(sheet.item.id) },
                onHistory = { controller.showHistory(sheet.item) },
                onDelete = { controller.askDelete(sheet.item) },
            )
        }
        is Sheet.Delete -> QaflSheet(onDismiss = { controller.sheet = null }) {
            app.qafl.ui.screens.DeleteContent(
                sheet.item.title,
                sheet.toRecycleBin,
                onDelete = { controller.delete(sheet.item) },
                onCancel = { controller.sheet = null },
            )
        }
        is Sheet.Folders -> QaflSheet(onDismiss = { controller.sheet = null }) {
            app.qafl.ui.screens.FolderPickerContent(controller.folderChoices(), null) { id -> controller.pickFolder(sheet.itemId, id) }
        }
        is Sheet.ScanResult -> QaflSheet(onDismiss = controller::cancelScan) {
            app.qafl.ui.screens.ScanResultContent(
                codes = controller.scanCodes,
                saving = controller.scanSaving,
                onToggle = controller::toggleScanTarget,
                onAdd = controller::applyScan,
                onCancel = controller::cancelScan,
            )
        }
        is Sheet.History -> QaflSheet(onDismiss = { controller.sheet = null }) {
            app.qafl.ui.screens.HistoryContent(sheet.rows) { i -> controller.copyHistory(sheet.itemId, i) }
        }
    }
}

@Composable
private fun MainTabs(controller: AppController, open: OpenVault) {
    val graph = controller.graph
    val settings by graph.settings.collectAsState()
    val context = LocalContext.current
    LaunchedEffect(open.vault) { controller.runShortcut() }
    LaunchedEffect(open.vault) {
        withFrameNanos { }
        val started = graph.session.unlockStartedNanos
        if (started != 0L) {
            graph.session.unlockStartedNanos = 0L
            // A time only, never anything from the vault.
            android.util.Log.i(
                app.qafl.data.TIMING_TAG,
                "first frame: %.1f ms after unlock started".format(java.util.Locale.ROOT, (System.nanoTime() - started) / 1_000_000.0),
            )
        }
    }
    Column(Modifier.fillMaxSize()) {
        Box(Modifier.weight(1f)) {
            when (controller.tab) {
                Tab.Vault -> VaultTab(
                    state = controller.vaultTabState(open),
                    actions = VaultTabActions(
                        onQuery = controller::changeQuery,
                        onFilter = controller::changeFilter,
                        onOpen = { controller.push(Route.Item(it.id)) },
                        onLongPress = { controller.sheet = Sheet.Quick(it) },
                        onCopy = { controller.copyField(it.id, it.copyKey, copyName(context, it.copyKey)) },
                        onAttention = { controller.tab = Tab.Safety },
                        onSwitchVault = { controller.sheet = Sheet.Switcher },
                        onLock = controller::lock,
                        onNewItem = { controller.sheet = Sheet.TypePicker() },
                    ),
                    bottomPadding = 0.dp,
                )
                Tab.Codes -> {
                    val tick = remember { mutableIntStateOf(0) }
                    LaunchedEffect(Unit) {
                        while (true) {
                            delay(1000 - System.currentTimeMillis() % 1000)
                            tick.intValue++
                        }
                    }
                    val rows = remember(tick.intValue, controller.codesQuery, open) { controller.codeRows(open) }
                    CodesTab(
                        state = CodesTabState(rows, controller.codesQuery, canScan = true),
                        onQuery = { controller.codesQuery = it },
                        onCopy = { controller.copyCode(it.id) },
                        onScan = { controller.startScan() },
                        bottomPadding = 0.dp,
                    )
                }
                Tab.Safety -> SafetyTab(
                    state = controller.safetyState(open),
                    onOpen = { controller.push(Route.SafetyList(it)) },
                    bottomPadding = 0.dp,
                )
                Tab.Settings -> {
                    val vaults = graph.session.knownVaults()
                    SettingsTab(
                        state = SettingsTabState(
                            settings = settings,
                            biometricAvailable = graph.biometric.available(),
                            vaults = vaults,
                            places = vaults.associate { it.uri to controller.placeName(it.place) },
                            currentVaultUri = open.ref.uri,
                            version = BuildConfig.VERSION_NAME,
                            showAutofill = true,
                            autofillEnabled = autofillEnabled(context),
                            showPasskeys = android.os.Build.VERSION.SDK_INT >= 34,
                        ),
                        actions = SettingsActions(
                            onChange = controller::changeSettings,
                            onAutofillSetup = { controller.host?.openAutofillSettings() },
                            onLockAll = controller::lock,
                            onOpenVault = controller::switchTo,
                            onOpenAnother = { controller.host?.pickVaultFile() },
                            onCreateVault = { controller.push(Route.Create) },
                            onLicences = { controller.push(Route.Licences) },
                            onVerifyRelease = { controller.toast.show(context.getString(R.string.verify_later)) },
                            onPasskeySetup = { controller.host?.openPasskeySettings() },
                        ),
                        bottomPadding = 0.dp,
                    )
                }
            }
        }
        QaflNavBar(controller.tab) { controller.tab = it }
    }
}

private fun autofillEnabled(context: android.content.Context): Boolean =
    runCatching {
        context.getSystemService(android.view.autofill.AutofillManager::class.java)?.hasEnabledAutofillServices() == true
    }.getOrDefault(false)

private fun copyName(context: android.content.Context, key: String): String = fieldLabel(context, key)

@Composable
private fun ItemPage(controller: AppController, open: OpenVault, id: String) {
    val detail = remember(id, open) { runCatching { open.vault.item(id) }.getOrNull() }
    if (detail == null) {
        LaunchedEffect(id) { controller.back() }
        return
    }
    val context = LocalContext.current
    val tick = remember { mutableIntStateOf(0) }
    if (detail.summary.hasCode) {
        LaunchedEffect(id) {
            while (true) {
                delay(1000 - System.currentTimeMillis() % 1000)
                tick.intValue++
            }
        }
    }
    val code = remember(tick.intValue, id, open) { if (detail.summary.hasCode) controller.code(id) else null }
    val health = remember(id, open.safety) { controller.health(id) }
    ItemScreen(
        state = ItemScreenState(
            detail = detail,
            lastUsed = controller.lastUsed(detail.summary),
            dates = controller.dates(detail.createdUnix, detail.summary.modifiedUnix, detail.expiresUnix),
            code = code,
            health = health,
            revealed = controller.revealed.toMap(),
            canEdit = true,
        ),
        actions = ItemActions(
            onBack = { controller.back() },
            onCopy = { key -> controller.copyField(id, key, copyName(context, key)) },
            onCopyCode = { controller.copyCode(id) },
            onToggleReveal = { key -> controller.toggleReveal(id, key) },
            onLargeType = { key -> controller.push(Route.LargeType(id, key)) },
            onOpenSite = { controller.openSite(detail.summary) },
            onShowWifiQr = { controller.showWifiQr(detail.summary) },
            onEdit = { controller.startEdit(id) },
            onFix = { controller.startEdit(id) },
            onMore = { controller.openItemMenu(detail.summary) },
            onFavorite = { controller.toggleFavorite(detail.summary) },
        ),
    )
}
