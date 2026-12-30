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
import androidx.compose.foundation.ScrollState
import androidx.compose.foundation.background
import androidx.compose.foundation.layout.Box
import androidx.compose.foundation.layout.Column
import androidx.compose.foundation.layout.fillMaxSize
import androidx.compose.foundation.layout.padding
import androidx.compose.foundation.lazy.LazyListState
import androidx.compose.runtime.Composable
import androidx.compose.runtime.CompositionLocalProvider
import androidx.compose.runtime.DisposableEffect
import androidx.compose.runtime.LaunchedEffect
import androidx.compose.runtime.SideEffect
import androidx.compose.runtime.collectAsState
import androidx.compose.runtime.derivedStateOf
import androidx.compose.runtime.getValue
import androidx.compose.runtime.key
import androidx.compose.runtime.mutableIntStateOf
import androidx.compose.runtime.mutableLongStateOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.remember
import androidx.compose.runtime.rememberCoroutineScope
import androidx.compose.runtime.saveable.SaveableStateHolder
import androidx.compose.runtime.saveable.rememberSaveable
import androidx.compose.runtime.saveable.rememberSaveableStateHolder
import androidx.compose.runtime.setValue
import androidx.compose.runtime.withFrameMillis
import androidx.compose.runtime.withFrameNanos
import androidx.compose.ui.Alignment
import androidx.compose.ui.Modifier
import androidx.compose.ui.platform.LocalAccessibilityManager
import androidx.compose.ui.platform.LocalConfiguration
import androidx.compose.ui.platform.LocalContext
import androidx.compose.ui.unit.dp
import androidx.lifecycle.Lifecycle
import androidx.lifecycle.LifecycleEventObserver
import androidx.lifecycle.compose.LocalLifecycleOwner
import app.qafl.BuildConfig
import app.qafl.R
import app.qafl.data.OpenVault
import app.qafl.data.VaultRef
import app.qafl.ui.components.Door
import app.qafl.ui.components.DoorState
import app.qafl.ui.components.LocalDoor
import app.qafl.ui.components.LocalToasts
import app.qafl.ui.components.QaflHaptic
import app.qafl.ui.components.QaflNavBar
import app.qafl.ui.components.QaflToast
import app.qafl.ui.components.Tab
import app.qafl.ui.components.fieldLabel
import app.qafl.ui.components.outsideDoor
import app.qafl.ui.components.rememberQaflHaptics
import app.qafl.ui.screens.CodeRowUi
import app.qafl.ui.screens.CodeUi
import app.qafl.ui.screens.CodesTab
import app.qafl.ui.screens.CodesTabState
import app.qafl.ui.screens.CreateVaultScreen
import app.qafl.ui.screens.FILTER_ALL
import app.qafl.ui.screens.FirstRunScreen
import app.qafl.ui.screens.HowToScreen
import app.qafl.ui.screens.ItemActions
import app.qafl.ui.screens.ItemScreen
import app.qafl.ui.screens.ItemScreenState
import app.qafl.ui.screens.LargeTypeScreen
import app.qafl.ui.screens.LicencesScreen
import app.qafl.ui.screens.QaflListSheet
import app.qafl.ui.screens.QaflSheet
import app.qafl.ui.screens.QuickAction
import app.qafl.ui.screens.QuickActionsContent
import app.qafl.ui.screens.SafetyActions
import app.qafl.ui.screens.SafetyTab
import app.qafl.ui.screens.SearchActions
import app.qafl.ui.screens.SearchScreen
import app.qafl.ui.screens.SearchState
import app.qafl.ui.screens.SettingsActions
import app.qafl.ui.screens.SettingsTab
import app.qafl.ui.screens.SettingsTabState
import app.qafl.ui.screens.UnlockScreen
import app.qafl.ui.screens.VaultSwitcherContent
import app.qafl.ui.screens.VaultTab
import app.qafl.ui.screens.VaultTabActions
import app.qafl.ui.screens.WifiQrContent
import app.qafl.ui.screens.folderFilterItems
import app.qafl.ui.screens.folderPickerItems
import app.qafl.ui.screens.historyItems
import app.qafl.ui.screens.nextCodeBoundarySec
import app.qafl.ui.screens.remainingSeconds
import app.qafl.ui.theme.Qafl
import java.util.Locale
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch

/** The whole app: the base screen (first run, unlock or the tabs), pages on top, sheets. */
@Composable
fun QaflAppUi(controller: AppController) {
    val graph = controller.graph
    val open by graph.session.open.collectAsState()
    val selected by graph.session.selected.collectAsState()
    val known by graph.session.known.collectAsState()
    val knownLoaded by graph.session.knownLoaded.collectAsState()
    val settings by graph.settings.collectAsState()
    val settingsLoaded by graph.settingsLoaded.collectAsState()
    val c = Qafl.colors
    val still = Qafl.reducedMotion
    val haptic = rememberQaflHaptics()
    val door = remember { DoorState() }
    // The tabs keep their place while an item, a page or search is on top of them, until the vault locks.
    val tabStates = rememberSaveableStateHolder()
    val vaultList = rememberSaveable(open?.vault, saver = LazyListState.Saver) { LazyListState() }
    // The editor keeps its place too while the camera is over it.
    val editScroll = rememberSaveable(controller.edit?.itemId, controller.edit == null, saver = ScrollState.Saver) { ScrollState(0) }
    LaunchedEffect(open?.vault) { if (open == null) Tab.entries.forEach { tabStates.removeState(it.name) } }
    val lock = {
        door.shut(still)
        controller.lock()
    }

    BackHandler(enabled = controller.routes.isNotEmpty() || controller.sheet != null) {
        if (controller.sheet == null && controller.routes.lastOrNull() is Route.Edit) controller.editBack() else controller.back()
    }
    BackHandler(enabled = controller.routes.isEmpty() && controller.sheet == null && open != null && controller.tab != Tab.Vault) {
        controller.tab = Tab.Vault
    }

    val accessibility = LocalAccessibilityManager.current
    SideEffect {
        controller.toast.stay = { ms, hasAction ->
            accessibility?.calculateRecommendedTimeoutMillis(ms, containsIcons = true, containsText = true, containsControls = hasAction) ?: ms
        }
    }

    CompositionLocalProvider(LocalDoor provides door, LocalToasts provides controller.toast) {
        Box(Modifier.fillMaxSize().background(c.screen)) {
            val top = controller.routes.lastOrNull()
            val current = open
            val vault = current?.vault

            // The vault opens on top of the door, ready for its first touch, and the door folds away under it.
            val wasShut = remember(vault) {
                if (vault != null) {
                    door.beginOpening(still)
                } else {
                    door.finish()
                    false
                }
            }
            LaunchedEffect(vault) { if (wasShut) haptic(QaflHaptic.Tick) }
            if (door.opening) {
                LaunchedEffect(vault, top) {
                    when (top) {
                        null, is Route.Search -> door.open()
                        is Route.Create -> Unit // its page is about to leave
                        else -> door.finish()
                    }
                }
            }
            val covered = top is Route.HowTo || top is Route.Create || top is Route.Licences
            val locked = selected.takeIf { !covered && (current == null || (door.opening && door.leaving)) }
            if (locked != null) {
                LaunchedEffect(locked.uri, settings.biometric, settings.passwordEveryDays) {
                    if (current == null) controller.loadUnlockInfo(locked)
                }
                key(locked.uri) {
                    val state = controller.unlockState(locked)
                    // What it showed while the key was worked out stays until its words have faded.
                    val last = remember { mutableStateOf(state) }
                    if (current == null) last.value = state
                    UnlockScreen(
                        state = if (current == null) state else last.value,
                        onPassword = { controller.unlockWithPassword(locked, it) },
                        onBiometric = { controller.unlockWithBiometric(locked) },
                        onChooseKeyFile = { controller.host?.pickKeyFile() },
                        onSwitchVault = { controller.sheet = Sheet.Switcher },
                        onFindAgain = { controller.findVaultAgain(locked) },
                        leaving = current != null,
                    )
                }
            } else if (door.opening && (top == null || top is Route.Search)) {
                Door(door, Modifier.fillMaxSize()) { }
            }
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
                                onOpenOtp = controller::openOtp,
                            ),
                            editScroll,
                        )
                    }
                }
                current != null && top is Route.Scan -> key(controller.scanAttempt) {
                    app.qafl.ui.screens.ScanScreen(
                        onText = { controller.onScanned(it, top.forEdit) },
                        onClose = { controller.back() },
                        onTypeKey = { controller.typeScanKey(top.forEdit) },
                        message = controller.scanMessage,
                    )
                }
                current != null && top is Route.Search -> Box(Modifier.fillMaxSize().outsideDoor(door)) { SearchPage(controller, current) }
                current != null && top is Route.Item -> ItemPage(controller, current, top.id)
                current != null && top is Route.LargeType -> {
                    val value = controller.revealed[top.key]
                    LaunchedEffect(top) { if (value == null) controller.toggleReveal(top.id, top.key) }
                    LargeTypeScreen(fieldLabel(top.key), controller.revealed[top.key].orEmpty()) { controller.back() }
                }
                current != null -> Box(Modifier.fillMaxSize().outsideDoor(door)) {
                    MainTabs(controller, current, known, lock, tabStates, vaultList)
                }
                selected != null -> Unit // the unlock screen above
                !knownLoaded || !settingsLoaded -> Box(Modifier.fillMaxSize().background(c.screen))
                else -> FirstRunScreen(
                    onOpen = { controller.host?.pickVaultFile() },
                    onCreate = { controller.push(Route.Create) },
                    onHowTo = { controller.push(Route.HowTo) },
                    write = !settings.doorWritten,
                    onWritten = { controller.changeSettings { it.copy(doorWritten = true) } },
                )
            }

            QaflToast(
                controller.toast.atBottom,
                Modifier.align(Alignment.BottomCenter).padding(bottom = if (current != null && controller.routes.isEmpty()) 112.dp else 40.dp),
            )
        }
    }

    val edited = controller.edit?.takeIf { it.confirmDiscard && open != null }
    if (edited != null && controller.sheet == null) {
        QaflSheet(onDismiss = controller::keepEditing) {
            app.qafl.ui.screens.DiscardContent(edited.title, edited.itemId == null, controller::keepEditing, controller::discardEdit)
        }
    }

    when (val sheet = controller.sheet) {
        null -> Unit
        is Sheet.Switcher -> QaflSheet(onDismiss = { controller.sheet = null }) {
            val places = remember(known) { known.associate { it.uri to controller.placeName(it.place) } }
            VaultSwitcherContent(
                vaults = known,
                places = places,
                currentUri = open?.ref?.uri ?: selected?.uri,
                open = open != null,
                onLock = lock,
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
        is Sheet.Generator -> QaflSheet(onDismiss = controller::dismissGenerator) {
            app.qafl.ui.screens.GeneratorContent(
                controller.generator.copy(copies = controller.isGeneratorStandalone),
                app.qafl.ui.screens.GeneratorActions(controller::changeGenerator, controller::regenerate, controller::useGenerated),
            )
        }
        is Sheet.Change -> QaflSheet(onDismiss = controller::endChange) {
            controller.change?.let {
                app.qafl.ui.screens.ChangeContent(
                    it,
                    app.qafl.ui.screens.ChangeActions(
                        onLeave = controller::leaveForSite,
                        onCopyNew = controller::copyNewPassword,
                        onOther = controller::otherNewPassword,
                        onConfirm = controller::confirmChange,
                        onDrop = controller::dropChange,
                        onClose = controller::endChange,
                    ),
                )
            }
        }
        is Sheet.ItemMenu -> QaflSheet(onDismiss = { controller.sheet = null }) {
            val website = fieldLabel("URL")
            app.qafl.ui.screens.ItemMenuContent(
                app.qafl.ui.screens.ItemMenuActions(
                    onChange = if (sheet.canChange) ({ controller.startChange(sheet.item) }) else null,
                    onLargeType = sheet.largeKey?.let { key ->
                        {
                            controller.sheet = null
                            controller.push(Route.LargeType(sheet.item.id, key))
                        }
                    },
                    onDuplicate = { controller.duplicate(sheet.item) },
                    onMove = { controller.openFolderPicker(sheet.item.id) },
                    onCopyWebsite = if (sheet.hasWebsite) {
                        {
                            controller.sheet = null
                            controller.copyField(sheet.item.id, "URL", website)
                        }
                    } else {
                        null
                    },
                    onDelete = { controller.askDelete(sheet.item) },
                ),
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
        is Sheet.OldEdits -> QaflSheet(onDismiss = controller::closeOldEdits) {
            app.qafl.ui.screens.OldEditsContent(
                keyFileName = controller.keyFileName,
                working = controller.oldEditsWorking,
                error = controller.oldEditsError,
                onAdd = controller::bringInOldEdits,
                onChooseKeyFile = { controller.host?.pickKeyFile() },
                onDelete = controller::deleteOldEdits,
            )
        }
        is Sheet.Folders -> {
            val folders = remember(sheet) { controller.folderChoices() }
            val currentId = remember(sheet) { controller.currentFolderId(sheet.itemId) }
            QaflListSheet(onDismiss = { controller.sheet = null }) {
                folderPickerItems(folders, currentId) { id -> controller.pickFolder(sheet.itemId, id) }
            }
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
        is Sheet.Show -> QaflSheet(onDismiss = { controller.sheet = null }) {
            val index = open?.let { controller.vaultIndex(it.items) } ?: return@QaflSheet
            app.qafl.ui.screens.ShowContent(
                app.qafl.ui.screens.ShowState(
                    choices = remember(index) { controller.showChoices(index) },
                    filter = controller.filter,
                    sort = controller.vaultSort(settings),
                    hasFolders = index.folders.isNotEmpty(),
                ),
                app.qafl.ui.screens.ShowActions(
                    onFilter = controller::chooseFilter,
                    onSort = controller::chooseSort,
                    onFolders = { controller.sheet = Sheet.FolderFilter },
                    onSections = { controller.sheet = Sheet.Sections },
                ),
            )
        }
        is Sheet.FolderFilter -> {
            val index = open?.let { controller.vaultIndex(it.items) }
            val folders = remember(index) { index?.let(controller::folderChoicesToShow).orEmpty() }
            QaflListSheet(onDismiss = { controller.sheet = null }) {
                folderFilterItems(folders, controller.filter, controller::chooseFilter)
            }
        }
        is Sheet.Sections -> QaflSheet(onDismiss = { controller.sheet = null }) {
            val layout = remember(settings.vaultSections, settings.vaultCollapsed) {
                app.qafl.ui.vault.VaultLayout.decode(settings.vaultSections, settings.vaultCollapsed)
            }
            app.qafl.ui.screens.SectionsContent(layout, controller::changeVaultLayout)
        }
        is Sheet.History -> QaflListSheet(onDismiss = { controller.sheet = null }) {
            historyItems(sheet.rows) { i -> controller.copyHistory(sheet.itemId, i) }
        }
    }
}

@Composable
private fun MainTabs(
    controller: AppController,
    open: OpenVault,
    known: List<VaultRef>,
    lock: () -> Unit,
    tabStates: SaveableStateHolder,
    vaultList: LazyListState,
) {
    val graph = controller.graph
    val settings by graph.settings.collectAsState()
    val updateState by graph.updater.state.collectAsState()
    val manualCheckStatus by graph.updater.manualCheckStatus.collectAsState()
    val hasUpdateBadge = when (val u = updateState) {
        is app.qafl.update.UpdateState.Idle -> false
        is app.qafl.update.UpdateState.Failed -> u.release != null
        else -> true
    }
    val context = LocalContext.current
    val locales = LocalConfiguration.current.locales
    val locale = if (locales.isEmpty) Locale.getDefault() else locales[0]
    val vaultIndex = remember(open.items, locale.toLanguageTag()) {
        controller.vaultIndex(open.items, locale)
    }
    val filteredItems by remember(vaultIndex) {
        derivedStateOf { filterItems(vaultIndex.all, controller.filter) }
    }
    val sort = controller.vaultSort(settings)
    val sections = remember(filteredItems, sort, locale.toLanguageTag()) {
        controller.vaultSections(vaultIndex, filteredItems, sort, locale)
    }
    val vaultTabState by remember(open, vaultIndex, settings, sections) {
        derivedStateOf { controller.vaultTabState(open, vaultIndex, sections, settings) }
    }
    val toLookAt = remember(open.safety) { open.safety?.let(::itemsToFix) ?: 0 }
    LaunchedEffect(open.vault) { controller.onVaultShown() }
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
            val scope = rememberCoroutineScope()
            tabStates.SaveableStateProvider(controller.tab.name) {
                when (controller.tab) {
                    Tab.Vault -> VaultTab(
                        state = vaultTabState,
                        actions = VaultTabActions(
                            onOpen = { controller.push(Route.Item(it.id)) },
                            onLongPress = { controller.sheet = Sheet.Quick(it) },
                            onCopy = { controller.copyField(it.id, it.copyKey, copyName(context, it.copyKey)) },
                            onSearch = controller::openSearch,
                            onNewItem = { controller.sheet = Sheet.TypePicker() },
                            onLock = lock,
                            onSwitchVault = { controller.sheet = Sheet.Switcher },
                            onShow = { controller.sheet = Sheet.Show },
                            onShowAll = {
                                controller.chooseFilter(FILTER_ALL)
                                scope.launch { vaultList.scrollToItem(0) }
                            },
                            onSafety = { controller.openSafety(vaultTabState.safety?.check) },
                            onFinishChange = controller::startChange,
                            onNotice = controller::openOldEdits,
                            onToggleSection = controller::toggleVaultSection,
                            onImport = { controller.push(Route.HowTo) },
                        ),
                        bottomPadding = 0.dp,
                        listState = vaultList,
                    )
                    Tab.Codes -> CodesTabHost(controller, open, locale)
                    Tab.Safety -> {
                        val safetyState = remember(open, controller.safetyCheck) { controller.safetyState(open) }
                        SafetyTab(
                            state = safetyState,
                            actions = SafetyActions(
                                onCheck = { controller.safetyCheck = it },
                                onOpen = { controller.push(Route.Item(it.id)) },
                                onLongPress = { controller.sheet = Sheet.Quick(it) },
                                onChange = controller::startChange,
                                onAddCode = controller::addCode,
                            ),
                            bottomPadding = 0.dp,
                        )
                    }
                    Tab.Settings -> {
                        val lifecycleOwner = LocalLifecycleOwner.current
                        LaunchedEffect(Unit) { controller.refreshSettingsChecks() }
                        DisposableEffect(lifecycleOwner) {
                            val observer = LifecycleEventObserver { _, event ->
                                if (event == Lifecycle.Event.ON_RESUME) controller.refreshSettingsChecks()
                            }
                            lifecycleOwner.lifecycle.addObserver(observer)
                            onDispose { lifecycleOwner.lifecycle.removeObserver(observer) }
                        }
                        val places = remember(known) { known.associate { it.uri to controller.placeName(it.place) } }
                        SettingsTab(
                            state = SettingsTabState(
                                settings = settings,
                                biometricAvailable = controller.biometricAvailable,
                                vaults = known,
                                places = places,
                                currentVaultUri = open.ref.uri,
                                version = BuildConfig.VERSION_NAME,
                                showAutofill = true,
                                autofillEnabled = controller.autofillServiceEnabled,
                                showPasskeys = android.os.Build.VERSION.SDK_INT >= 34,
                                passkeysEnabled = controller.passkeysEnabled,
                                showLanguage = android.os.Build.VERSION.SDK_INT >= 33,
                                language = appLanguageName(context),
                                updateState = updateState,
                                manualCheckStatus = manualCheckStatus,
                            ),
                            actions = SettingsActions(
                                onChange = controller::changeSettings,
                                onAutofillSetup = { controller.host?.openAutofillSettings() },
                                onLockAll = lock,
                                onOpenVault = controller::switchTo,
                                onOpenAnother = { controller.host?.pickVaultFile() },
                                onCreateVault = { controller.push(Route.Create) },
                                onLicences = { controller.push(Route.Licences) },
                                onPasskeySetup = { controller.host?.openPasskeySettings() },
                                onChromeSetup = { controller.host?.openChromeAutofillSettings() },
                                onExport = controller::exportVault,
                                onHowTo = { controller.push(Route.HowTo) },
                                onLanguage = { controller.host?.openAppLanguageSettings() },
                                onCheckUpdates = controller::checkForUpdates,
                                onStartUpdate = controller::startUpdate,
                                onCancelUpdate = controller::cancelUpdate,
                                onWhatsNew = controller::openUpdateReleasePage,
                                onAllowInstalls = controller::openUnknownAppSourcesSettings,
                            ),
                            bottomPadding = 0.dp,
                        )
                    }
                }
            }
        }
        QaflNavBar(controller.tab, settingsBadge = hasUpdateBadge, safetyCount = toLookAt) { controller.tab = it }
    }
}

private class CodeSnapshot(
    val rows: List<CodeRowUi>,
    val generatedAtSec: Long,
    val nextBoundarySec: Long,
) {
    companion object {
        val Empty = CodeSnapshot(emptyList(), 0L, 0L)
    }
}

@Composable
private fun CodesTabHost(controller: AppController, open: OpenVault, locale: Locale) {
    var snapshot by remember(open.vault) { mutableStateOf(CodeSnapshot.Empty) }
    var refreshGeneration by remember(open.vault) { mutableIntStateOf(0) }
    var pendingRefreshFor by remember(open.vault) { mutableStateOf<CodeSnapshot?>(null) }
    val nowMillis = remember { mutableLongStateOf(System.currentTimeMillis()) }

    LaunchedEffect(open.items, controller.codesQuery, locale.toLanguageTag(), refreshGeneration) {
        val nowSec = Math.floorDiv(System.currentTimeMillis(), 1000L)
        val rows = controller.loadCodeRows(open, controller.codesQuery, locale, nowSec)
        val nextBoundary = nextCodeBoundarySec(rows, nowSec)
        snapshot = CodeSnapshot(rows, nowSec, nextBoundary)
    }
    LaunchedEffect(open.vault) {
        while (true) {
            withFrameMillis {
                val now = System.currentTimeMillis()
                nowMillis.longValue = now
                val snap = snapshot
                if (snap.rows.isNotEmpty() && pendingRefreshFor !== snap) {
                    val nowSec = Math.floorDiv(now, 1000L)
                    if (nowSec >= snap.nextBoundarySec || nowSec < snap.generatedAtSec) {
                        pendingRefreshFor = snap
                        refreshGeneration++
                    }
                }
            }
        }
    }
    CodesTab(
        state = CodesTabState(
            rows = snapshot.rows,
            query = controller.codesQuery,
            canScan = true,
            nowMillis = { nowMillis.longValue },
            generatedAtSec = snapshot.generatedAtSec,
            loading = snapshot.generatedAtSec == 0L,
            copied = controller.copied?.takeIf { it.second == app.qafl.ui.screens.COPIED_CODE }?.first,
        ),
        onQuery = { controller.codesQuery = it },
        onCopy = { controller.copyCode(it.id) },
        onScan = { controller.startScan() },
        bottomPadding = 0.dp,
    )
}

@Composable
private fun SearchPage(controller: AppController, open: OpenVault) {
    val context = LocalContext.current
    val recent = remember(open.items) { controller.vaultIndex(open.items).recent }
    SearchScreen(
        SearchState(controller.query, controller.results, recent, controller.otherKeys),
        SearchActions(
            onQuery = controller::changeQuery,
            onBack = { controller.back() },
            onOpen = { controller.push(Route.Item(it.id)) },
            onLongPress = { controller.sheet = Sheet.Quick(it) },
            onCopy = { controller.copyField(it.id, it.copyKey, copyName(context, it.copyKey)) },
            onAdd = { controller.startNew("login", it) },
        ),
    )
}

private fun copyName(context: android.content.Context, key: String): String = fieldLabel(context, key)

@Composable
private fun ItemPage(controller: AppController, open: OpenVault, id: String) {
    val detail = remember(id, open.items) { runCatching { open.vault.item(id) }.getOrNull() }
    if (detail == null) {
        LaunchedEffect(id) { controller.back() }
        return
    }
    val context = LocalContext.current
    var code by remember(id, open.items) { mutableStateOf<CodeUi?>(null) }
    if (detail.summary.hasCode) {
        LaunchedEffect(id, open.items) {
            while (true) {
                val nowSec = Math.floorDiv(System.currentTimeMillis(), 1000L)
                val fresh = controller.loadCode(open, id, nowSec)
                code = fresh
                if (fresh == null) break
                val period = fresh.period.coerceAtLeast(1)
                val boundarySec = (Math.floorDiv(nowSec, period.toLong()) + 1L) * period.toLong()
                while (true) {
                    val nowMs = System.currentTimeMillis()
                    val waitMs = (1000L - Math.floorMod(nowMs, 1000L)).coerceAtLeast(16L)
                    delay(waitMs)
                    val afterMs = System.currentTimeMillis()
                    val afterSec = Math.floorDiv(afterMs, 1000L)
                    if (afterSec >= boundarySec || afterSec < nowSec) break
                    code = fresh.copy(remaining = remainingSeconds(afterMs, period))
                }
            }
        }
    }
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
            copied = controller.copied?.takeIf { it.first == id }?.second,
            earlierPasswords = remember(id, open.items) { controller.earlierPasswords(open, id) },
            changing = id in open.changing,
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
            onFix = { controller.startChange(detail.summary) },
            onMore = { controller.openItemMenu(detail.summary) },
            onFavorite = { controller.toggleFavorite(detail.summary) },
            onHistory = { controller.showHistory(detail.summary) },
        ),
    )
}


/** The language picked for Qafl alone in Android 13+ settings, in its own words, or null for the system's. */
@Composable
private fun appLanguageName(context: android.content.Context): String? {
    val configuration = LocalConfiguration.current
    return remember(configuration) {
        if (android.os.Build.VERSION.SDK_INT < 33) return@remember null
        val locales = runCatching { context.getSystemService(android.app.LocaleManager::class.java)?.applicationLocales }.getOrNull()
        val first = locales?.takeIf { !it.isEmpty }?.get(0) ?: return@remember null
        first.getDisplayName(first).replaceFirstChar { it.titlecase(first) }
    }
}
