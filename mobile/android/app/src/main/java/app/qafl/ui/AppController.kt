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

import android.content.Context
import android.net.Uri
import android.text.format.DateUtils
import android.view.autofill.AutofillManager
import androidx.compose.runtime.Stable
import androidx.compose.runtime.getValue
import androidx.compose.runtime.mutableStateMapOf
import androidx.compose.runtime.mutableStateOf
import androidx.compose.runtime.setValue
import app.qafl.R
import app.qafl.core.ItemSummary
import app.qafl.core.QaflException
import app.qafl.core.QaflVault
import app.qafl.core.measureArgon2Millis
import app.qafl.core.passwordQuality
import app.qafl.data.AppGraph
import app.qafl.data.OpenVault
import app.qafl.data.UnlockResult
import app.qafl.data.VaultFiles
import app.qafl.data.VaultRef
import app.qafl.data.errorMessage
import app.qafl.ui.components.Tab
import app.qafl.ui.components.ToastState
import app.qafl.ui.components.ToastAction
import app.qafl.ui.components.Told
import app.qafl.ui.screens.CodeRowUi
import app.qafl.ui.screens.CodeUi
import app.qafl.ui.screens.CreateVaultState
import app.qafl.ui.screens.FILTER_ALL
import app.qafl.ui.screens.FILTER_FAVORITES
import app.qafl.ui.screens.FILTER_PASSKEYS
import app.qafl.ui.screens.HealthUi
import app.qafl.ui.screens.SafetyCheck
import app.qafl.ui.screens.SafetyTabState
import app.qafl.ui.screens.UnlockUiState
import app.qafl.ui.screens.SafetyNote
import app.qafl.ui.screens.ShowChoice
import app.qafl.ui.screens.VaultNotice
import app.qafl.ui.screens.VaultTabState
import app.qafl.ui.screens.filterFolder
import app.qafl.ui.screens.firstCheck
import app.qafl.ui.screens.folderFilter
import app.qafl.ui.vault.ListSection
import app.qafl.ui.vault.TopSection
import app.qafl.ui.vault.VaultLayout
import app.qafl.ui.vault.VaultSort
import app.qafl.ui.vault.otherLayout
import app.qafl.ui.vault.sectionedList
import java.io.IOException
import java.text.CollationKey
import java.text.Collator
import java.util.Locale
import java.util.concurrent.atomic.AtomicLong
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.delay
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

/** Pages that sit on top of the base screen; the back gesture pops them one by one. */
sealed interface Route {
    data object HowTo : Route
    data object Create : Route
    data object Search : Route
    data class Item(val id: String) : Route
    data class LargeType(val id: String, val key: String) : Route
    data object Licences : Route
    data object Edit : Route
    /** The camera, to add one-time codes ([forEdit]: one code into the open editor). */
    data class Scan(val forEdit: Boolean) : Route
}

sealed interface Sheet {
    data object Switcher : Sheet
    data class Quick(val item: ItemSummary) : Sheet
    data class WifiQr(val network: String, val payload: String) : Sheet
    /** The guided change of one item's password. */
    data object Change : Sheet
    data class TypePicker(val showMore: Boolean = false) : Sheet
    data object Generator : Sheet
    /** [largeKey]: the secret that Large type shows; null when the item has none. */
    data class ItemMenu(val item: ItemSummary, val largeKey: String?, val hasWebsite: Boolean, val canChange: Boolean = false) : Sheet
    data class Delete(val item: ItemSummary, val toRecycleBin: Boolean) : Sheet
    /** Pick a folder: for the editor ([itemId] null) or to move an item. */
    data class Folders(val itemId: String?) : Sheet
    data class History(val itemId: String, val rows: List<Pair<String, Boolean>>) : Sheet
    data object ScanResult : Sheet
    data object Show : Sheet
    /** The folder the list shows. */
    data object FolderFilter : Sheet
    /** What stands above the list. */
    data object Sections : Sheet

    /** The edits this phone kept from before a password change. */
    data object OldEdits : Sheet
}

/** Requests the activity carries out (pickers and the biometric prompt). */
interface Host {
    fun pickVaultFile()
    /** Opens the file picker hinted at [currentUri] to restore a lost SAF permission. */
    fun relinkVaultFile(currentUri: String) {}
    fun pickKeyFile()
    fun createVaultFile(suggestedName: String)
    fun promptBiometric(cipher: javax.crypto.Cipher, purpose: BiometricPurpose, onResult: (javax.crypto.Cipher?) -> Unit)
    fun openUrl(url: String)
    fun openAutofillSettings()
    fun openPasskeySettings()
    /** Chrome's own page where it is told to fill with another service. */
    fun openChromeAutofillSettings() {}
    /** Ask where to save an encrypted copy of the open vault (Settings, Backup & export). */
    fun exportVaultCopy(suggestedName: String) {}
    /** Android 13+: the system's per-app language page. */
    fun openAppLanguageSettings() {}
    /** Opens Android's "Install unknown apps" permission page for Qafl. */
    fun openUnknownAppSourcesSettings() {}
    /** Launches PackageInstaller's user confirmation intent from the foreground activity. */
    fun launchInstallConfirmation(intent: android.content.Intent): Boolean = false
}

enum class BiometricPurpose { Unlock, Enrol }

/**
 * The app's screen state and what the screens ask for. It lives as long as the process
 * (not the activity), never stores a secret value except the revealed field the user is
 * looking at, and drops everything when the vault locks.
 */
@Stable
class AppController(private val context: Context, val graph: AppGraph) {
    private val scope = graph.scope
    private val session = graph.session
    val toast = ToastState(scope)
    var host: Host? = null

    var routes by mutableStateOf(listOf<Route>())
        private set
    var sheet by mutableStateOf<Sheet?>(null)
    var tab by mutableStateOf(Tab.Vault)

    // Unlock.
    var unlockWorking by mutableStateOf(false)
        private set
    var unlockError by mutableStateOf<String?>(null)
        private set
    var unlockErrorCount by mutableStateOf(0)
        private set
    private var keyFile: ByteArray? = null
    var keyFileName by mutableStateOf<String?>(null)
        private set

    // The edits from before a password change (Sheet.OldEdits). Shares the picked key file.
    var oldEditsWorking by mutableStateOf(false)
        private set
    var oldEditsError by mutableStateOf<String?>(null)
        private set
    private var autoPromptedFor: String? = null
    private val vaultMetaCache = mutableStateMapOf<String, String>()
    private val biometricReadyCache = mutableStateMapOf<String, Boolean>()
    private val permissionLostCache = mutableStateMapOf<String, Boolean>()
    private var unlockInfoJob: Job? = null
    private var unlockJob: Job? = null
    private val unlockGeneration = AtomicLong(0L)

    // Settings checks loaded off the main thread.
    var biometricAvailable by mutableStateOf(false)
        private set
    var autofillServiceEnabled by mutableStateOf(false)
        private set

    /** Android 14+: Qafl is switched on as a place for passkeys. */
    var passkeysEnabled by mutableStateOf(false)
        private set

    // Vault tab.
    var query by mutableStateOf("")
        private set
    var filter by mutableStateOf(FILTER_ALL)
        private set
    var results by mutableStateOf<List<ItemSummary>?>(null)
        private set
    /** What [results] are for, when only the same keys in the other language matched. */
    var otherKeys by mutableStateOf<String?>(null)
        private set
    private var searchJob: Job? = null
    private var cachedIndex: VaultIndex? = null

    // Codes tab.
    var codesQuery by mutableStateOf("")

    // Item page.
    val revealed = mutableStateMapOf<String, String>()

    // Editing (M4).
    var edit by mutableStateOf<app.qafl.ui.screens.EditState?>(null)
        private set
    private var editFolderId: String? = null
    private var editFolderChanged = false
    internal val isEditFolderChanged: Boolean get() = editFolderChanged
    private var editQualityJob: Job? = null

    /** Title of an edit that a lock discarded, told once after the next unlock. */
    var droppedEdit by mutableStateOf<String?>(null)
        private set
    var generator by mutableStateOf(app.qafl.ui.screens.GeneratorState())
        private set
    private var generatorFor: String? = null

    // Create vault.
    var createState by mutableStateOf(CreateVaultState())
        private set
    private var pendingCreate: Pair<String, ByteArray>? = null
    private var createQualityJob: Job? = null

    // ---------------------------------------------------------------- shortcuts

    /** A launcher shortcut waiting for the vault to be open. */
    private var pendingShortcut: String? = null

    val isGeneratorStandalone: Boolean get() = generatorFor == null

    /** A launcher shortcut's action ([app.qafl.Shortcuts]); runs now or right after unlock. */
    fun onShortcut(action: String?) {
        if (action !in setOf(app.qafl.Shortcuts.ACTION_SEARCH, app.qafl.Shortcuts.ACTION_NEW_ITEM, app.qafl.Shortcuts.ACTION_GENERATOR)) return
        pendingShortcut = action
        runShortcut()
    }

    private var searchedFor: Any? = null

    /** The vault is on the screen: carries out a waiting shortcut, or opens search for people who always start there. */
    fun onVaultShown() {
        val open = session.open.value ?: return
        val first = searchedFor !== open.vault
        searchedFor = open.vault
        when {
            pendingShortcut != null -> runShortcut()
            changeToResume != null -> resumeChange()
            first && graph.settings.value.keyboardOnVault -> openSearch()
        }
    }

    private fun runShortcut() {
        val action = pendingShortcut ?: return
        if (session.open.value == null) return
        pendingShortcut = null
        routes = emptyList()
        tab = Tab.Vault
        when (action) {
            app.qafl.Shortcuts.ACTION_SEARCH -> openSearch()
            app.qafl.Shortcuts.ACTION_NEW_ITEM -> sheet = Sheet.TypePicker()
            app.qafl.Shortcuts.ACTION_GENERATOR -> {
                generatorFor = null
                regenerate()
                sheet = Sheet.Generator
            }
        }
    }

    // ---------------------------------------------------------------- navigation

    fun push(route: Route) {
        if (route is Route.Item) revealed.clear()
        routes = routes + route
    }

    fun back(): Boolean {
        val currentSheet = sheet
        if (currentSheet != null) {
            if (currentSheet is Sheet.ScanResult) clearScan()
            if (currentSheet is Sheet.OldEdits) dropOldEditsInput()
            if (currentSheet is Sheet.Generator) {
                dismissGenerator()
                return true
            }
            if (currentSheet is Sheet.Change) {
                endChange()
                return true
            }
            sheet = null
            return true
        }
        val top = routes.lastOrNull() ?: return false
        if (top is Route.Item || top is Route.LargeType) revealed.clear()
        if (top is Route.Scan) scanMessage = null
        if (top is Route.Search) changeQuery("")
        if (top is Route.Create) {
            pendingCreate?.second?.fill(0)
            pendingCreate = null
            createState = CreateVaultState()
        }
        routes = routes.dropLast(1)
        return true
    }

    private fun onLocked() {
        if (sheet == Sheet.OldEdits) dropOldEditsInput()
        clearScan()
        sheet = null
        revealed.clear()
        // Nothing from the vault stays in memory once it locks: an open edit and the
        // generator's last password go too. The next unlock says so if changes were lost.
        // One that was already being saved is kept (VaultSession.change), so it isn't lost.
        droppedEdit = edit?.takeIf { it.dirty && !it.saving }?.let(::titleOf)
        edit = null
        editFolderId = null
        editFolderChanged = false
        editQualityJob?.cancel()
        generator = generator.copy(preview = "", entropyBits = 0)
        generatorFor = null
        routes = routes.filter { it is Route.HowTo || it is Route.Create }
        query = ""
        codesQuery = ""
        results = null
        otherKeys = null
        searchedFor = null
        cachedIndex = null
        copied = null
        change?.let { changeToResume = it.itemId.takeIf { _ -> it.left } }
        change = null
        safetyCheck = null
        filter = FILTER_ALL
        tab = Tab.Vault
        autoPromptedFor = null
    }

    // ---------------------------------------------------------------- files

    fun onVaultFilePicked(uri: Uri, grantedFlags: Int = VaultFiles.DEFAULT_PERSIST_FLAGS) {
        scope.launch {
            val ref = withContext(Dispatchers.IO) { graph.files.adopt(uri, grantedFlags) }
            permissionLostCache[ref.uri] = false
            session.lock()
            session.adopt(ref)
            routes = emptyList()
            clearUnlock()
        }
    }

    /** Launches the picker to restore SAF access to [ref] without creating a duplicate vault. */
    fun findVaultAgain(ref: VaultRef) {
        host?.relinkVaultFile(ref.uri)
    }

    /**
     * Replaces [oldUri] with [newUri] after the user re-picked the vault file, keeping its
     * name, biometric key, offline copy and settings.
     */
    fun onVaultRelinked(oldUri: String, newUri: Uri, grantedFlags: Int = VaultFiles.DEFAULT_PERSIST_FLAGS) {
        scope.launch {
            val updated = withContext(Dispatchers.IO) {
                session.relink(oldUri, newUri, grantedFlags, graph.biometric)
            }
            permissionLostCache.remove(oldUri)
            permissionLostCache[updated.uri] = false
            vaultMetaCache.remove(oldUri)
            biometricReadyCache.remove(oldUri)
            clearUnlock()
            loadUnlockInfo(updated)
        }
    }

    private fun titleOf(edit: app.qafl.ui.screens.EditState): String =
        edit.title.ifBlank { context.getString(R.string.untitled) }

    fun onKeyFilePicked(uri: Uri) {
        scope.launch {
            val loaded = withContext(Dispatchers.IO) {
                try {
                    val bytes = graph.files.readKeyFile(uri)
                    val name = graph.files.displayName(uri)?.takeIf { it.isNotEmpty() }
                        ?: context.getString(R.string.key_file)
                    bytes to name
                } catch (e: IOException) {
                    null
                } catch (e: SecurityException) {
                    null
                }
            }
            if (loaded == null) {
                val message = context.getString(R.string.error_key_file_unreadable)
                if (sheet == Sheet.OldEdits) oldEditsError = message else unlockError = message
                return@launch
            }
            keyFile?.fill(0)
            keyFile = loaded.first
            keyFileName = loaded.second
            unlockError = null
            oldEditsError = null
        }
    }

    /** Clears an accidentally picked key file from the unlock screen. */
    fun clearKeyFile() {
        if (unlockWorking) return
        keyFile?.fill(0)
        keyFile = null
        keyFileName = null
        unlockError = null
    }

    fun switchTo(ref: VaultRef) {
        sheet = null
        if (session.open.value?.ref?.uri == ref.uri) return
        session.lock()
        session.select(ref)
        clearUnlock()
    }

    private fun clearUnlock(cancelActive: Boolean = true) {
        unlockGeneration.incrementAndGet()
        if (cancelActive) {
            unlockJob?.cancel()
        }
        unlockJob = null
        unlockError = null
        unlockErrorCount = 0
        unlockWorking = false
        keyFile?.fill(0)
        keyFile = null
        keyFileName = null
        autoPromptedFor = null
    }

    // ---------------------------------------------------------------- unlock

    /** Loads vault file metadata and biometric readiness off the main thread. */
    fun loadUnlockInfo(ref: VaultRef) {
        unlockInfoJob?.cancel()
        unlockInfoJob = scope.launch {
            val settings = graph.awaitSettings()
            val loaded = withContext(Dispatchers.IO) {
                val modified = graph.files.info(ref.uri).lastModifiedMillis
                val formatted = formatVaultMeta(ref, modified)
                val bio = graph.biometric
                val bioReady = settings.biometric && bio.available() && bio.hasKey(ref.uri) &&
                    !bio.passwordDue(ref.uri, settings.passwordEveryDays)
                val permLost = !graph.files.hasPersistedPermission(ref.uri) && !graph.files.canOpenRead(ref.uri)
                val hasOffline = session.saver.hasOfflineCopy(ref.uri)
                UnlockInfo(formatted, bioReady, permLost, hasOffline)
            }
            vaultMetaCache[ref.uri] = loaded.meta
            biometricReadyCache[ref.uri] = loaded.biometricReady
            permissionLostCache[ref.uri] = loaded.permissionLost
            if (loaded.biometricReady && (!loaded.permissionLost || loaded.hasOffline) &&
                session.open.value == null && session.selected.value?.uri == ref.uri
            ) {
                maybeAutoPrompt(ref)
            }
        }
    }

    private data class UnlockInfo(
        val meta: String,
        val biometricReady: Boolean,
        val permissionLost: Boolean,
        val hasOffline: Boolean,
    )

    /** Refreshes biometric availability and autofill service status off the main thread. */
    fun refreshSettingsChecks() {
        scope.launch {
            val (bioOk, afOk, pkOk) = withContext(Dispatchers.IO) {
                val bio = graph.biometric.available()
                val af = runCatching {
                    context.getSystemService(AutofillManager::class.java)?.hasEnabledAutofillServices() == true
                }.getOrDefault(false)
                Triple(bio, af, app.qafl.passkey.passkeysEnabled(context))
            }
            biometricAvailable = bioOk
            autofillServiceEnabled = afOk
            passkeysEnabled = pkOk
        }
    }

    fun unlockState(ref: VaultRef): UnlockUiState {
        return UnlockUiState(
            vaultName = ref.name,
            meta = vaultMeta(ref),
            biometricReady = biometricReadyCache[ref.uri] == true,
            usesKeyFile = ref.usesKeyFile || keyFile != null,
            keyFileName = keyFileName,
            working = unlockWorking,
            error = unlockError,
            errorCount = unlockErrorCount,
            permissionLost = permissionLostCache[ref.uri] == true,
            fileName = ref.fileName,
        )
    }

    fun vaultMeta(ref: VaultRef): String = vaultMetaCache[ref.uri] ?: placeName(ref.place)

    private fun formatRelativeSpan(timeMillis: Long, minResolution: Long): String {
        val raw = DateUtils.getRelativeTimeSpanString(timeMillis, System.currentTimeMillis(), minResolution).toString()
        val latin = buildString(raw.length) {
            for (ch in raw) {
                when (ch) {
                    in '\u0660'..'\u0669' -> append(('0'.code + (ch.code - '\u0660'.code)).toChar())
                    in '\u06F0'..'\u06F9' -> append(('0'.code + (ch.code - '\u06F0'.code)).toChar())
                    else -> append(ch)
                }
            }
        }
        return if (latin.equals("Yesterday", ignoreCase = true) || latin.equals("Today", ignoreCase = true)) {
            latin.lowercase(Locale.ROOT)
        } else {
            latin
        }
    }

    private fun formatVaultMeta(ref: VaultRef, modified: Long?): String {
        val place = placeName(ref.place)
        return if (modified != null) {
            val ago = formatRelativeSpan(modified, DateUtils.MINUTE_IN_MILLIS)
            context.getString(R.string.unlock_meta, ago, place)
        } else {
            place
        }
    }

    fun placeName(place: String): String =
        if (place == VaultFiles.PHONE) context.getString(R.string.place_phone) else place

    /** Opens the biometric prompt once when Unlock appears (MOBILE.md §5.1). */
    fun maybeAutoPrompt(ref: VaultRef) {
        if (host == null) return
        if (autoPromptedFor == ref.uri) return
        if (biometricReadyCache[ref.uri] != true) return
        autoPromptedFor = ref.uri
        unlockWithBiometric(ref)
    }

    fun unlockWithBiometric(ref: VaultRef) {
        if (unlockWorking) return
        val activeHost = host ?: return
        val cipher = graph.biometric.decryptCipher(ref.uri)
        if (cipher == null) {
            biometricReadyCache[ref.uri] = false
            unlockError = context.getString(R.string.error_biometric_changed)
            unlockErrorCount++
            return
        }
        val promptGeneration = unlockGeneration.get()
        val selectedAtPrompt = session.selected.value?.uri
        activeHost.promptBiometric(cipher, BiometricPurpose.Unlock) { approved ->
            val selectedNow = session.selected.value?.uri
            val switchedDuringPrompt = selectedNow != selectedAtPrompt && selectedNow != ref.uri
            if (approved == null || unlockWorking || unlockGeneration.get() != promptGeneration || switchedDuringPrompt) {
                return@promptBiometric
            }
            // Show progress the moment the fingerprint is accepted.
            unlockWorking = true
            val raw = try {
                graph.biometric.load(ref.uri, approved)
            } catch (e: Exception) {
                unlockWorking = false
                graph.biometric.delete(ref.uri)
                biometricReadyCache[ref.uri] = false
                unlockError = context.getString(R.string.error_biometric_changed)
                unlockErrorCount++
                return@promptBiometric
            }
            val attempt = unlockGeneration.incrementAndGet()
            unlockJob?.cancel()
            unlockJob = scope.launch {
                try {
                    val result = session.unlockWithRawKey(ref, raw)
                    if (result is UnlockResult.WrongKey) {
                        graph.biometric.delete(ref.uri)
                        biometricReadyCache[ref.uri] = false
                    }
                    val currentSelected = session.selected.value?.uri
                    val switchedDuringUnlock = currentSelected != selectedNow && currentSelected != ref.uri
                    if (unlockGeneration.get() == attempt && !switchedDuringUnlock) {
                        handle(result, ref, viaPassword = false, usedKeyFile = ref.usesKeyFile)
                    }
                } finally {
                    if (unlockGeneration.get() == attempt) {
                        unlockWorking = false
                        unlockJob = null
                    }
                }
            }
        }
    }

    fun unlockWithPassword(ref: VaultRef, password: ByteArray) {
        if (unlockWorking) {
            password.fill(0)
            return
        }
        unlockWorking = true
        unlockError = null
        val key = keyFile?.copyOf()
        val usedKeyFile = key != null
        val selectedAtStart = session.selected.value?.uri
        val attempt = unlockGeneration.incrementAndGet()
        unlockJob?.cancel()
        unlockJob = scope.launch {
            try {
                val result = session.unlockWithPassword(ref, password.takeIf { it.isNotEmpty() }, key)
                val selectedNow = session.selected.value?.uri
                val switchedDuringUnlock = selectedNow != selectedAtStart && selectedNow != ref.uri
                if (unlockGeneration.get() == attempt && !switchedDuringUnlock) {
                    handle(result, ref, viaPassword = true, usedKeyFile = usedKeyFile)
                }
            } finally {
                if (unlockGeneration.get() == attempt) {
                    unlockWorking = false
                    unlockJob = null
                }
            }
        }
    }

    private fun handle(result: UnlockResult, ref: VaultRef, viaPassword: Boolean, usedKeyFile: Boolean) {
        if (result == UnlockResult.PermissionLost) {
            permissionLostCache[ref.uri] = true
        }
        val message = result.errorMessage(context, usedKeyFile || ref.usesKeyFile)
        if (message != null) {
            unlockError = message
            unlockErrorCount++
            return
        }
        if (viaPassword) {
            session.rememberKeyFileUse(ref, usedKeyFile)
        }
        if (session.open.value?.banner != app.qafl.data.VaultBanner.OfflineCopy) {
            permissionLostCache[ref.uri] = false
        }
        clearUnlock(cancelActive = false)
        droppedEdit?.let { title ->
            droppedEdit = null
            toast.show(context.getString(R.string.toast_edit_dropped, title), isError = true)
        }
        if (viaPassword) {
            graph.biometric.notePasswordUnlock(ref.uri)
            offerBiometric(ref)
        }
    }

    /** After a password unlock, store the key for biometric unlock if it is on and missing. */
    private fun offerBiometric(ref: VaultRef) {
        val settings = graph.settings.value
        val bio = graph.biometric
        if (!settings.biometric) return
        val open = session.open.value ?: return
        scope.launch {
            val cipher = withContext(Dispatchers.IO) {
                if (!bio.available() || bio.hasKey(ref.uri)) null else bio.encryptCipher(ref.uri)
            } ?: return@launch
            if (session.open.value?.vault !== open.vault) return@launch
            host?.promptBiometric(cipher, BiometricPurpose.Enrol) { approved ->
                if (approved == null) return@promptBiometric
                val raw = runCatching { open.vault.rawKey() }.getOrNull() ?: return@promptBiometric
                scope.launch {
                    val stored = withContext(Dispatchers.IO) { runCatching { bio.store(ref.uri, approved, raw) }.isSuccess }
                    if (stored) {
                        biometricReadyCache[ref.uri] = true
                        toast.show(context.getString(R.string.biometric_on))
                    }
                }
            }
        }
    }

    fun lock() = session.lock()

    // ---------------------------------------------------------------- edits from before a password change

    fun openOldEdits() {
        dropOldEditsInput()
        sheet = Sheet.OldEdits
    }

    fun closeOldEdits() {
        sheet = null
        dropOldEditsInput()
    }

    private fun dropOldEditsInput() {
        oldEditsError = null
        keyFile?.fill(0)
        keyFile = null
        keyFileName = null
    }

    /** Merges them, opened with the master password (and key file) of that time. */
    fun bringInOldEdits(password: ByteArray) {
        if (oldEditsWorking) {
            password.fill(0)
            return
        }
        oldEditsWorking = true
        oldEditsError = null
        val key = keyFile?.copyOf()
        val withKeyFile = key != null
        scope.launch {
            try {
                val result = session.bringInOldEdits(password.takeIf { it.isNotEmpty() }, key) ?: return@launch
                val message = result.errorMessage(context, withKeyFile)
                if (message != null) {
                    oldEditsError = message
                } else {
                    if (sheet == Sheet.OldEdits) closeOldEdits()
                    toast.show(context.getString(R.string.toast_old_edits_added))
                }
            } finally {
                oldEditsWorking = false
            }
        }
    }

    fun deleteOldEdits() {
        closeOldEdits()
        scope.launch {
            session.deleteOldEdits()
            toast.show(context.getString(R.string.toast_old_edits_deleted))
        }
    }

    // ---------------------------------------------------------------- vault tab

    fun vaultIndex(items: List<ItemSummary>, locale: Locale = Locale.getDefault()): VaultIndex {
        val tag = locale.toLanguageTag()
        val current = cachedIndex
        if (current != null && current.source === items && current.localeTag == tag) return current
        return buildVaultIndex(items, locale).also { cachedIndex = it }
    }

    /** Search is a page of its own; the vault's list stays where it was behind it. */
    fun openSearch() {
        if (routes.lastOrNull() != Route.Search) push(Route.Search)
    }

    fun changeQuery(text: String) {
        query = text
        searchJob?.cancel()
        val open = session.open.value ?: return
        if (text.isBlank()) {
            results = null
            otherKeys = null
            return
        }
        val byId = vaultIndex(open.items).byId
        searchJob = scope.launch {
            val (found, keys) = withContext(Dispatchers.Default) {
                fun find(words: String) =
                    runCatching { open.vault.search(words, 200u) }.getOrDefault(emptyList()).mapNotNull { byId[it] }
                val typed = find(text)
                // Nothing at all: perhaps the keyboard was in the other language.
                val other = if (typed.isEmpty() && text.trim().length >= 2) otherLayout(text.trim()) else null
                val otherFound = other?.let(::find).orEmpty()
                if (otherFound.isEmpty()) typed to null else otherFound to other
            }
            if (query == text) {
                results = found
                otherKeys = keys
            }
        }
    }

    fun chooseFilter(value: String) {
        sheet = null
        filter = value
    }

    fun vaultTabState(
        open: OpenVault,
        index: VaultIndex = vaultIndex(open.items),
        sections: List<ListSection> = emptyList(),
        settings: app.qafl.data.AppSettings = graph.settings.value,
        layout: VaultLayout = VaultLayout.decode(settings.vaultSections, settings.vaultCollapsed),
    ): VaultTabState = VaultTabState(
        vaultName = open.ref.name,
        itemCount = open.items.size,
        // Nothing stands twice above the list: what the favorites show is left out of the last used.
        recent = if (TopSection.Favorites in layout.visible && TopSection.Favorites !in layout.collapsed) index.recentOthers else index.recent,
        favorites = index.favorites,
        all = index.all,
        filter = filter,
        notice = if (open.oldPasswordEdits) VaultNotice.OldEdits else when (open.banner) {
            app.qafl.data.VaultBanner.OfflineCopy -> VaultNotice.OfflineCopy
            app.qafl.data.VaultBanner.SavedOnPhone -> VaultNotice.SavedOnPhone
            // Told once beside the logo when it happened; there is nothing to do about it.
            app.qafl.data.VaultBanner.Merged, null -> null
        },
        place = placeName(open.ref.place),
        safety = open.safety?.let(::safetyNote),
        changing = if (open.changing.isEmpty()) emptyList() else index.all.filter { it.id in open.changing },
        layout = layout,
        sections = sections,
    )

    /** The folders the list can be narrowed to, after the way back to all of them. */
    fun folderChoicesToShow(index: VaultIndex): List<ShowChoice> =
        listOf(ShowChoice(FILTER_ALL, index.all.size)) + index.folders.map { (name, count) -> ShowChoice(folderFilter(name), count) }

    /** What the "Show" sheet offers for the vault that is open. */
    fun showChoices(index: VaultIndex): List<ShowChoice> = buildList {
        add(ShowChoice(FILTER_ALL, index.all.size))
        if (index.favorites.isNotEmpty()) add(ShowChoice(FILTER_FAVORITES, index.favorites.size))
        for (id in index.chips) add(ShowChoice(id, filterItems(index.all, id).size))
    }

    fun vaultSort(settings: app.qafl.data.AppSettings = graph.settings.value): VaultSort =
        VaultSort.entries.firstOrNull { it.name == settings.vaultSort } ?: VaultSort.Name

    /** The full list for the current filter and sort, in its groups (off the UI's hot path). */
    fun vaultSections(index: VaultIndex, filtered: List<ItemSummary>, sort: VaultSort, locale: Locale): List<ListSection> =
        sectionedList(filtered, sort, locale, neverUsedLabel = context.getString(R.string.never_used))

    fun chooseSort(sort: VaultSort) {
        sheet = null
        changeSettings { it.copy(vaultSort = sort.name) }
    }

    fun changeVaultLayout(layout: VaultLayout) {
        changeSettings { it.copy(vaultSections = layout.encodeOrder(), vaultCollapsed = layout.encodeCollapsed()) }
    }

    fun toggleVaultSection(section: TopSection) {
        val settings = graph.settings.value
        changeVaultLayout(VaultLayout.decode(settings.vaultSections, settings.vaultCollapsed).toggleCollapsed(section))
    }

    // ---------------------------------------------------------------- copy

    private fun clearsIn(): String = context.getString(R.string.toast_clears_in, graph.settings.value.clipboardSeconds)

    /** What was copied a moment ago (the item and the field), so that its row can say so. */
    var copied by mutableStateOf<Pair<String, String>?>(null)
        private set
    private var copiedJob: Job? = null

    private fun markCopied(id: String, key: String) {
        copied = id to key
        copiedJob?.cancel()
        copiedJob = scope.launch {
            delay(COPIED_MS)
            copied = null
        }
    }

    fun copyField(id: String, key: String, label: String) {
        val open = session.open.value ?: return
        val bytes = try {
            open.vault.fieldValue(id, key)
        } catch (e: QaflException) {
            return
        }
        if (bytes.isEmpty()) return
        val sensitive = key != "UserName" && key != "URL" && key != "Title"
        graph.clipboard.copy(bytes, sensitive, graph.settings.value.clipboardSeconds)
        markCopied(id, key)
        toast.show(context.getString(R.string.toast_copied, label), clearsIn())
    }

    /** Copies the current code, or the next one in its last 5 seconds (MOBILE.md §5.4). */
    fun copyCode(id: String) {
        val open = session.open.value ?: return
        val view = runCatching { open.vault.code(id, nowSeconds().toULong()) }.getOrNull() ?: return
        val bytes = if (view.remaining.toInt() <= 5) view.nextCode else view.code
        graph.clipboard.copy(bytes, true, graph.settings.value.clipboardSeconds)
        view.code.fill(0)
        view.nextCode.fill(0)
        markCopied(id, app.qafl.ui.screens.COPIED_CODE)
        toast.show(context.getString(R.string.toast_code_copied), clearsIn())
    }

    fun code(id: String): CodeUi? {
        val open = session.open.value ?: return null
        return codeFrom(open, id, nowSeconds())
    }

    suspend fun loadCode(open: OpenVault, id: String, unixSec: Long = nowSeconds()): CodeUi? =
        withContext(Dispatchers.Default) { codeFrom(open, id, unixSec) }

    private fun codeFrom(open: OpenVault, id: String, unixSec: Long): CodeUi? {
        val v = runCatching { open.vault.code(id, unixSec.toULong()) }.getOrNull() ?: return null
        val code = app.qafl.core.formatCode(v.code.decodeToString())
        val next = app.qafl.core.formatCode(v.nextCode.decodeToString())
        v.code.fill(0)
        v.nextCode.fill(0)
        return CodeUi(code, next, v.remaining.toInt(), v.period.toInt(), v.steam)
    }

    suspend fun loadCodeRows(
        open: OpenVault,
        query: String = codesQuery,
        locale: Locale = Locale.getDefault(),
        unixSec: Long = nowSeconds(),
    ): List<CodeRowUi> = withContext(Dispatchers.Default) {
        computeCodeRows(open, query, locale, unixSec)
    }

    fun codeRows(open: OpenVault): List<CodeRowUi> =
        computeCodeRows(open, codesQuery, Locale.getDefault(), nowSeconds())

    private fun computeCodeRows(open: OpenVault, query: String, locale: Locale, unixSec: Long): List<CodeRowUi> {
        val items = open.items.filter { it.hasCode }
        val filtered = if (query.isBlank()) {
            items
        } else {
            val ids = runCatching { open.vault.search(query, 500u) }.getOrDefault(emptyList()).toSet()
            items.filter { it.id in ids }
        }
        return sortItemsByTitle(filtered, locale).mapNotNull { item ->
            val code = codeFrom(open, item.id, unixSec) ?: return@mapNotNull null
            val title = item.title.ifBlank { context.getString(R.string.untitled) }
            val name = if (item.subtitle.isNotEmpty() && item.subtitleIsLtr) {
                title + " · " + item.subtitle.substringBefore('@')
            } else {
                title
            }
            CodeRowUi(item.id, name, item.tileLetter, item.tileHue.toInt(), code)
        }
    }

    // ---------------------------------------------------------------- item page

    fun toggleReveal(id: String, key: String) {
        if (revealed.containsKey(key)) {
            revealed.remove(key)
            return
        }
        val open = session.open.value ?: return
        val bytes = runCatching { open.vault.fieldValue(id, key) }.getOrNull() ?: return
        revealed[key] = bytes.decodeToString()
        bytes.fill(0)
    }

    fun health(id: String): HealthUi? {
        val open = session.open.value ?: return null
        val safety = open.safety ?: return null
        val h = runCatching { open.vault.itemHealth(id, nowSeconds()) }.getOrNull() ?: return null
        return HealthUi(h.quality, h.reusedWith.toInt(), expired = safety.expired.contains(id))
    }

    fun lastUsed(item: ItemSummary): String {
        if (item.usedUnix <= 0) return context.getString(R.string.never_used)
        val rel = formatRelativeSpan(item.usedUnix * 1000, DateUtils.DAY_IN_MILLIS)
        return context.getString(R.string.last_used, rel)
    }

    fun dates(created: Long, modified: Long, expires: Long?): String {
        val flags = DateUtils.FORMAT_SHOW_DATE or DateUtils.FORMAT_ABBREV_MONTH or DateUtils.FORMAT_SHOW_YEAR
        val c = DateUtils.formatDateTime(context, created * 1000, flags)
        val m = DateUtils.formatDateTime(context, modified * 1000, flags)
        val base = context.getString(R.string.item_dates, c, m)
        return if (expires != null) base + " · " + context.getString(R.string.item_expires, DateUtils.formatDateTime(context, expires * 1000, flags)) else base
    }

    fun showWifiQr(item: ItemSummary) {
        val open = session.open.value ?: return
        val bytes = runCatching { open.vault.wifiQrPayload(item.id) }.getOrNull() ?: return
        val network = runCatching { open.vault.item(item.id).fields.firstOrNull { it.key == "Network name" }?.value }.getOrNull()
        sheet = Sheet.WifiQr(network ?: item.title, bytes.decodeToString())
        bytes.fill(0)
    }

    fun openSite(item: ItemSummary) {
        val open = session.open.value ?: return
        val url = runCatching { open.vault.item(item.id).url }.getOrNull()?.trim() ?: return
        if (url.isEmpty()) return
        val withScheme = if ("://" in url) url else "https://$url"
        if (withScheme.startsWith("http://", ignoreCase = true) || withScheme.startsWith("https://", ignoreCase = true)) {
            host?.openUrl(withScheme)
        }
    }

    // ---------------------------------------------------------------- the guided change

    /** The password that is being changed; null while none is. */
    var change by mutableStateOf<app.qafl.ui.screens.ChangeUi?>(null)
        private set

    /** The change that was on the screen when the vault locked behind the browser. */
    private var changeToResume: String? = null

    /** After an unlock: goes on with the change the lock interrupted. */
    private fun resumeChange() {
        val id = changeToResume ?: return
        changeToResume = null
        val open = session.open.value ?: return
        val item = open.items.firstOrNull { it.id == id } ?: return
        if (id in open.changing) startChange(item)
    }

    /** Opens the three steps for [item], at the step they were left at. */
    fun startChange(item: ItemSummary) {
        val open = session.open.value ?: return
        val detail = runCatching { open.vault.item(item.id) }.getOrNull() ?: return
        val waiting = runCatching { open.vault.stagedPassword(item.id) }.getOrDefault(ByteArray(0))
        val new = waiting.decodeToString().also { waiting.fill(0) }
        val now = nowSeconds()
        val renews = runCatching { open.vault.expiryAfterChange(item.id, now) }.getOrNull()
        change = app.qafl.ui.screens.ChangeUi(
            itemId = item.id,
            title = item.title.ifBlank { context.getString(R.string.untitled) },
            hasSite = !detail.url.isNullOrBlank(),
            newPassword = new.ifEmpty { newPassword()?.first.orEmpty() },
            left = new.isNotEmpty(),
            renews = renews?.let { DateUtils.formatDateTime(context, it * 1000, DateUtils.FORMAT_SHOW_DATE or DateUtils.FORMAT_ABBREV_MONTH or DateUtils.FORMAT_SHOW_YEAR) },
        )
        sheet = Sheet.Change
    }

    /**
     * Step one: the new password is kept in the vault first, so that nothing that happens behind the
     * browser can lose it; then the old one is copied and the site opens.
     */
    fun leaveForSite() {
        val current = change ?: return
        val item = session.open.value?.items?.firstOrNull { it.id == current.itemId } ?: return
        keepNewPassword(current) {
            copyField(item.id, "Password", context.getString(R.string.old_password))
            if (current.hasSite) openSite(item)
        }
    }

    private fun keepNewPassword(current: app.qafl.ui.screens.ChangeUi, then: () -> Unit) {
        if (current.working) return
        change = current.copy(working = true, error = null)
        scope.launch {
            val outcome = runCatching { session.change { it.stagePassword(current.itemId, current.newPassword.encodeToByteArray()) } }.getOrNull()
            val shown = change?.takeIf { it.itemId == current.itemId } ?: return@launch
            if (outcome == null) {
                change = shown.copy(working = false, error = context.getString(R.string.error_save_failed))
                return@launch
            }
            change = shown.copy(working = false, left = true)
            then()
        }
    }

    fun copyNewPassword() {
        val current = change ?: return
        graph.clipboard.copyText(current.newPassword, true, graph.settings.value.clipboardSeconds)
        change = current.copy(copied = true)
        toast.show(context.getString(R.string.toast_copied, context.getString(R.string.new_password)), clearsIn())
    }

    /** The site wants another kind of password: the generator with all its choices, and back. */
    fun otherNewPassword() {
        openGenerator(CHANGE_KEY)
    }

    /** The site took it: the new password becomes the item's own. */
    fun confirmChange() {
        val current = change ?: return
        if (current.working) return
        change = current.copy(working = true, error = null)
        scope.launch {
            val outcome = runCatching { session.change { it.confirmPassword(current.itemId, nowSeconds()) } }.getOrNull()
            if (outcome == null) {
                change = change?.copy(working = false, error = context.getString(R.string.error_save_failed))
                return@launch
            }
            endChange()
            revealed.clear()
            toastSave(outcome.second)
        }
    }

    /** The password on the site is still the old one: the new one is forgotten. */
    fun dropChange() {
        val current = change ?: return
        if (current.working) return
        endChange()
        if (!current.left) return
        scope.launch { runCatching { session.change(saveIf = { it }) { it.dropStagedPassword(current.itemId) } } }
    }

    /** Puts the steps away; a new password that may be in use on the site stays with its item. */
    fun endChange() {
        change = null
        if (sheet is Sheet.Change) sheet = null
    }

    // ---------------------------------------------------------------- safety

    /** The check that is open under the pins; null until one was chosen. */
    var safetyCheck by mutableStateOf<SafetyCheck?>(null)

    /** The note of the vault, or a pin, leads to one check. */
    fun openSafety(check: SafetyCheck?) {
        safetyCheck = check
        tab = Tab.Safety
    }

    /** "Add a code" from Safety: the item's editor, with the camera over it. */
    fun addCode(item: ItemSummary) {
        startEdit(item.id)
        if (edit != null) startScan(forEdit = true)
    }

    fun safetyState(open: OpenVault): SafetyTabState {
        val s = open.safety ?: return SafetyTabState(checking = true)
        val counts = mapOf(
            SafetyCheck.Reused to s.reused.sumOf { it.size },
            SafetyCheck.Weak to s.weak.size,
            SafetyCheck.Old to s.old.size,
            SafetyCheck.NoCode to s.noCode.size,
            SafetyCheck.Expiring to s.expired.size + s.expiring.size,
        )
        val check = safetyCheck ?: firstCheck(counts)
        return SafetyTabState(
            counts = counts,
            toFix = itemsToFix(s),
            nothingToCheck = s.score == null && counts.values.all { it == 0 },
            check = check,
            groups = safetyGroups(open, check),
            changing = if (open.changing.isEmpty()) emptyList() else open.items.filter { it.id in open.changing },
        )
    }

    fun safetyGroups(open: OpenVault, check: SafetyCheck): List<List<ItemSummary>> =
        safetyGroups(open.items, open.safety, check)


    // ---------------------------------------------------------------- editing

    private val ltrKeys = setOf("UserName", "Email", "Phone", "IBAN", "SWIFT/BIC", "Hostname", "Network name", "Key ID", "Card number", "Port")

    private fun fieldUi(f: app.qafl.core.EditField): app.qafl.ui.screens.EditFieldUi {
        val value = f.value.decodeToString()
        f.value.fill(0)
        return app.qafl.ui.screens.EditFieldUi(f.key, value, f.protected, ltr = f.key in ltrKeys)
    }

    fun startEdit(id: String) {
        val open = session.open.value ?: return
        val values = runCatching { open.vault.editValues(id) }.getOrNull() ?: return
        val detail = runCatching { open.vault.item(id) }.getOrNull() ?: return
        val folders = runCatching { open.vault.folders() }.getOrDefault(emptyList())
        val folder = if (detail.summary.folder.isEmpty()) {
            folders.firstOrNull { it.path.isEmpty() }
        } else {
            folders.firstOrNull { it.path.substringAfterLast(" / ") == detail.summary.folder }
        }
        editFolderId = folder?.id
        editFolderChanged = false
        edit = app.qafl.ui.screens.EditState(
            itemId = id,
            typeId = detail.summary.typeId,
            title = values.title,
            fields = values.fields.map(::fieldUi),
            url = values.url,
            notes = values.notes.decodeToString().also { values.notes.fill(0) },
            otp = values.otp.decodeToString().also { values.otp.fill(0) },
            favorite = values.favorite,
            folderPath = folder?.path.orEmpty(),
        )
        refreshEditQuality()
        push(Route.Edit)
    }

    fun startNew(typeId: String, title: String = "") {
        sheet = null
        val rootId = session.open.value?.let { open ->
            runCatching { open.vault.folders().firstOrNull { it.path.isEmpty() }?.id }.getOrNull()
        }
        editFolderId = rootId
        editFolderChanged = false
        edit = app.qafl.ui.screens.EditState(
            itemId = null,
            typeId = typeId,
            title = title,
            fields = app.qafl.core.newItemFields(typeId).map(::fieldUi),
            url = "",
            notes = "",
            otp = "",
            favorite = false,
            folderPath = "",
        )
        push(Route.Edit)
    }

    fun updateEdit(change: (app.qafl.ui.screens.EditState) -> app.qafl.ui.screens.EditState) {
        val current = edit ?: return
        edit = change(current).copy(dirty = true, confirmDiscard = false)
    }

    fun setEditField(key: String, value: String) {
        updateEdit { s -> s.copy(fields = s.fields.map { if (it.key == key) it.copy(value = value) else it }) }
        if (key == "Password") refreshEditQuality()
    }

    fun toggleEditReveal(key: String) {
        val current = edit ?: return
        edit = current.copy(revealed = if (key in current.revealed) current.revealed - key else current.revealed + key)
    }

    private fun refreshEditQuality() {
        val password = edit?.fields?.firstOrNull { it.key == "Password" }?.value ?: return
        editQualityJob?.cancel()
        editQualityJob = scope.launch {
            val q = withContext(Dispatchers.Default) {
                if (password.isEmpty()) null else runCatching { passwordQuality(password.encodeToByteArray()) }.getOrNull()
            }
            val latest = edit ?: return@launch
            if (latest.fields.firstOrNull { it.key == "Password" }?.value == password) {
                edit = latest.copy(quality = q)
            }
        }
    }

    /** Back from the editor asks before dropping changes (§5.6). */
    fun editBack() {
        val current = edit ?: return
        if (current.saving) return
        if (current.dirty && !current.confirmDiscard) {
            edit = current.copy(confirmDiscard = true)
        } else {
            discardEdit()
        }
    }

    /** Shows the key of the one-time code in the editor. */
    fun openOtp() {
        edit = edit?.copy(otpOpen = true)
    }

    /** The editor asked, and the answer was to go on. */
    fun keepEditing() {
        edit = edit?.copy(confirmDiscard = false)
    }

    fun discardEdit() {
        edit = null
        editFolderId = null
        editFolderChanged = false
        editQualityJob?.cancel()
        routes = routes.filterNot { it is Route.Edit }
    }

    fun saveEdit() {
        val current = edit ?: return
        if (current.saving) return
        edit = current.copy(saving = true, error = null)
        val itemEdit = app.qafl.core.ItemEdit(
            title = current.title,
            fields = current.fields.map { app.qafl.core.EditField(it.key, it.value.encodeToByteArray(), it.protected) },
            url = current.url,
            notes = current.notes.encodeToByteArray(),
            otp = current.otp.encodeToByteArray(),
            favorite = current.favorite,
        )
        val folder = editFolderId
        val moveExisting = editFolderChanged
        scope.launch {
            val result = runCatching {
                session.change { vault ->
                    val id = current.itemId
                    if (id == null) {
                        vault.createItem(current.typeId, folder, itemEdit)
                    } else {
                        vault.updateItem(id, itemEdit)
                        if (moveExisting && folder != null) runCatching { vault.moveItem(id, folder) }
                        id
                    }
                }
            }
            itemEdit.fields.forEach { it.value.fill(0) }
            itemEdit.notes.fill(0)
            itemEdit.otp.fill(0)
            val outcome = result.getOrNull()
            if (outcome == null) {
                val message = when (val e = result.exceptionOrNull()) {
                    is QaflException.Invalid -> context.getString(R.string.error_invalid_code)
                    else -> context.getString(R.string.error_save_failed)
                }
                // Locked before the edit was made: say so after the next unlock.
                if (edit == null) droppedEdit = titleOf(current)
                edit = edit?.copy(saving = false, error = message)
                return@launch
            }
            val (newId, saved) = outcome
            revealed.clear()
            edit = null
            editFolderId = null
            editFolderChanged = false
            routes = routes.filterNot { it is Route.Edit }
            if (current.itemId == null && session.open.value != null) push(Route.Item(newId))
            toastSave(saved)
        }
    }

    private fun toastSave(outcome: app.qafl.data.SaveOutcome?) {
        val text = when (outcome) {
            is app.qafl.data.SaveOutcome.Saved -> R.string.toast_saved
            is app.qafl.data.SaveOutcome.Merged -> R.string.toast_merged
            app.qafl.data.SaveOutcome.OfflineOnly -> R.string.toast_saved_phone
            app.qafl.data.SaveOutcome.Conflict -> R.string.toast_conflict
            null -> return
        }
        toast.show(
            context.getString(text),
            isError = outcome == app.qafl.data.SaveOutcome.Conflict,
            told = if (outcome == app.qafl.data.SaveOutcome.Conflict) Told.Note else Told.Saved,
        )
    }

    fun openFolderPicker(itemId: String?) {
        sheet = Sheet.Folders(itemId)
    }

    fun currentFolderId(itemId: String?): String? {
        if (itemId == null) return editFolderId
        val open = session.open.value ?: return null
        val summary = open.items.firstOrNull { it.id == itemId } ?: return null
        val folders = runCatching { open.vault.folders() }.getOrDefault(emptyList())
        return if (summary.folder.isEmpty()) {
            folders.firstOrNull { it.path.isEmpty() }?.id
        } else {
            folders.firstOrNull { it.path.substringAfterLast(" / ") == summary.folder }?.id
        }
    }

    fun folderChoices(): List<Pair<String, String>> {
        val open = session.open.value ?: return emptyList()
        return runCatching { open.vault.folders() }.getOrDefault(emptyList()).map { it.id to it.path }
    }

    fun pickFolder(itemId: String?, folderId: String) {
        sheet = null
        if (itemId == null) {
            editFolderId = folderId
            editFolderChanged = true
            val path = folderChoices().firstOrNull { it.first == folderId }?.second.orEmpty()
            updateEdit { it.copy(folderPath = path) }
        } else {
            scope.launch {
                val outcome = runCatching { session.change { it.moveItem(itemId, folderId) } }
                if (outcome.isFailure) {
                    if (session.open.value != null) toast.show(context.getString(R.string.error_save_failed), isError = true)
                    return@launch
                }
                toastSave(outcome.getOrNull()?.second)
            }
        }
    }

    fun openItemMenu(item: ItemSummary) {
        val open = session.open.value ?: return
        val detail = runCatching { open.vault.item(item.id) }.getOrNull() ?: return
        val secrets = detail.fields.filter { it.protected }.map { it.key }
        sheet = Sheet.ItemMenu(item, secrets.firstOrNull { it == "Password" } ?: secrets.firstOrNull(), detail.url != null, canChange = item.typeId == "login" && "Password" in secrets)
    }

    fun duplicate(item: ItemSummary) {
        sheet = null
        val baseTitle = item.title.ifBlank { context.getString(R.string.untitled) }
        val title = context.getString(R.string.copy_of, baseTitle)
        scope.launch {
            val outcome = runCatching { session.change { it.duplicateItem(item.id, title) } }
            val result = outcome.getOrNull()
            if (result == null) {
                if (outcome.isFailure && session.open.value != null) toast.show(context.getString(R.string.error_save_failed), isError = true)
                return@launch
            }
            if (session.open.value != null) push(Route.Item(result.first))
            toastSave(result.second)
        }
    }

    /** The folder [item] is in, when its name leaves no doubt which one that is. */
    private fun folderOf(open: OpenVault, item: ItemSummary): String? =
        runCatching { open.vault.folders() }.getOrDefault(emptyList())
            .filter { if (item.folder.isEmpty()) it.path.isEmpty() else it.path.substringAfterLast(" / ") == item.folder }
            .singleOrNull()?.id

    /** Deletes at once when that can be undone from the message; asks first when it can't. */
    fun askDelete(item: ItemSummary) {
        val open = session.open.value ?: return
        // If the vault can't say, warn: a delete that turns out to be recoverable is the safe mistake.
        val toBin = runCatching { open.vault.deletesToRecycleBin() }.getOrDefault(false)
        if (toBin && folderOf(open, item) != null) delete(item) else sheet = Sheet.Delete(item, toBin)
    }

    fun delete(item: ItemSummary) {
        sheet = null
        val folder = session.open.value?.let { folderOf(it, item) }
        scope.launch {
            val outcome = runCatching { session.change { it.deleteItem(item.id) } }
            val result = outcome.getOrNull()
            if (result == null) {
                if (outcome.isFailure && session.open.value != null) {
                    toast.show(context.getString(R.string.error_save_failed), isError = true)
                }
                return@launch
            }
            revealed.clear()
            routes = routes.filterNot { it is Route.Item && it.id == item.id }
            val saveOutcome = result.second
            val undo = if (result.first && folder != null) {
                ToastAction(context.getString(R.string.undo)) { undoDelete(item.id, folder) }
            } else {
                null
            }
            if (saveOutcome == app.qafl.data.SaveOutcome.Conflict || (saveOutcome == app.qafl.data.SaveOutcome.OfflineOnly && undo == null)) {
                toastSave(saveOutcome)
            } else {
                toast.show(context.getString(if (result.first && undo == null) R.string.toast_deleted_bin else R.string.toast_deleted), action = undo)
            }
        }
    }

    /** Puts a deleted item back where it was. */
    private fun undoDelete(id: String, folder: String) {
        scope.launch {
            val outcome = runCatching { session.change { it.moveItem(id, folder) } }
            if (session.open.value == null) return@launch
            if (outcome.isFailure) {
                toast.show(context.getString(R.string.error_save_failed), isError = true)
            } else if (outcome.getOrNull()?.second == app.qafl.data.SaveOutcome.Conflict) {
                toastSave(app.qafl.data.SaveOutcome.Conflict)
            } else {
                toast.show(context.getString(R.string.toast_restored), told = Told.Saved)
            }
        }
    }

    fun toggleFavorite(item: ItemSummary) {
        scope.launch {
            val outcome = runCatching { session.change { it.setFavorite(item.id, !item.favorite) } }
            if (outcome.isFailure) {
                if (session.open.value != null) toast.show(context.getString(R.string.error_save_failed), isError = true)
                return@launch
            }
            toastSave(outcome.getOrNull()?.second)
        }
    }

    /** How many earlier passwords the item keeps. */
    fun earlierPasswords(open: OpenVault, id: String): Int =
        runCatching { open.vault.history(id).count { it.passwordChanged } }.getOrDefault(0)

    fun showHistory(item: ItemSummary) {
        val open = session.open.value ?: return
        val flags = DateUtils.FORMAT_SHOW_DATE or DateUtils.FORMAT_ABBREV_MONTH or DateUtils.FORMAT_SHOW_YEAR or DateUtils.FORMAT_SHOW_TIME
        val rows = runCatching { open.vault.history(item.id) }.getOrDefault(emptyList()).map {
            DateUtils.formatDateTime(context, it.modifiedUnix * 1000, flags) to it.passwordChanged
        }
        sheet = Sheet.History(item.id, rows)
    }

    fun copyHistory(itemId: String, index: Int) {
        val open = session.open.value ?: return
        val bytes = runCatching { open.vault.historyPassword(itemId, index.toUInt()) }.getOrNull() ?: return
        sheet = null
        graph.clipboard.copy(bytes, true, graph.settings.value.clipboardSeconds)
        toast.show(context.getString(R.string.toast_copied, context.getString(R.string.field_password)), clearsIn())
    }

    // ---------------------------------------------------------------- generator

    fun openGenerator(fieldKey: String) {
        generatorFor = fieldKey
        regenerate()
        sheet = Sheet.Generator
    }

    fun changeGenerator(state: app.qafl.ui.screens.GeneratorState) {
        val fixed = if (!state.upper && !state.lower && !state.digits && !state.symbols) state.copy(lower = true) else state
        generator = fixed
        regenerate()
    }

    fun regenerate() {
        val (text, bits) = newPassword() ?: return
        generator = generator.copy(preview = text, entropyBits = bits)
    }

    /** A password made with the generator's choices, and its strength in bits. */
    private fun newPassword(): Pair<String, Int>? {
        val g = generator
        val bytes = runCatching {
            if (g.passphrase) {
                app.qafl.core.generatePassphrase(app.qafl.core.PassphraseSettings(g.words.toUInt(), " ", false))
            } else {
                app.qafl.core.generatePassword(
                    app.qafl.core.GeneratorOptions(g.length.toUInt(), g.lower, g.upper, g.digits, g.symbols, true),
                )
            }
        }.getOrNull() ?: return null
        val text = bytes.decodeToString()
        bytes.fill(0)
        val bits = if (g.passphrase) {
            (g.words * 12.92).toInt() // log2(7,772) per word
        } else {
            val pool = (if (g.lower) 23 else 0) + (if (g.upper) 23 else 0) + (if (g.digits) 8 else 0) + (if (g.symbols) 29 else 0)
            (g.length * kotlin.math.ln(pool.coerceAtLeast(2).toDouble()) / kotlin.math.ln(2.0)).toInt()
        }
        return text to bits
    }

    fun dismissGenerator() {
        val forChange = generatorFor == CHANGE_KEY
        generator = generator.copy(preview = "", entropyBits = 0)
        generatorFor = null
        if (sheet is Sheet.Generator) sheet = if (forChange && change != null) Sheet.Change else null
    }

    fun useGenerated() {
        val key = generatorFor
        val preview = generator.preview
        if (key == null) {
            // Opened on its own (the Generator shortcut): copy the password.
            graph.clipboard.copyText(preview, true, graph.settings.value.clipboardSeconds)
            toast.show(context.getString(R.string.toast_copied, context.getString(R.string.field_password)), clearsIn())
            dismissGenerator()
            return
        }
        if (key == CHANGE_KEY) {
            val current = change?.copy(newPassword = preview, copied = false)
            change = current
            dismissGenerator()
            // One that may already be on its way to the site is kept again at once.
            if (current != null && current.left) keepNewPassword(current) {}
            return
        }
        setEditField(key, preview)
        dismissGenerator()
    }

    // ---------------------------------------------------------------- create

    fun onCreatePasswordChanged(text: String) {
        createQualityJob?.cancel()
        if (text.isEmpty()) {
            createState = createState.copy(quality = null)
            return
        }
        createQualityJob = scope.launch {
            val q = withContext(Dispatchers.Default) {
                runCatching { passwordQuality(text.encodeToByteArray()) }.getOrNull()
            }
            createState = createState.copy(quality = q)
        }
    }

    fun startCreate(name: String, password: ByteArray) {
        pendingCreate?.second?.fill(0)
        pendingCreate = name to password
        host?.createVaultFile("$name.kdbx")
    }

    /** The user chose where the new vault goes. */
    /** Starts saving an encrypted copy of the open vault: the file picker, then [onExportPicked]. */
    fun exportVault() {
        val open = session.open.value ?: return
        val base = open.ref.name.removeSuffix(".kdbx").ifBlank { "vault" }
        host?.exportVaultCopy("$base copy.kdbx")
    }

    /**
     * Writes the open vault, encrypted with its own key (fresh seeds, the same format), to
     * [uri]. Nothing is decrypted on disk; the copy opens with the same master password.
     */
    fun onExportPicked(uri: Uri?) {
        if (uri == null) return
        val open = session.open.value
        if (open == null) {
            // It locked while the file picker was open. The picker already made the file, and it is empty.
            toast.show(context.getString(R.string.export_locked), isError = true)
            return
        }
        scope.launch {
            val ok = withContext(Dispatchers.IO) {
                // Read back like every save: a backup that isn't all there is worse than an error.
                runCatching { graph.files.writeChecked(uri.toString(), open.vault.save()) }.isSuccess
            }
            toast.show(context.getString(if (ok) R.string.export_done else R.string.export_failed), isError = !ok)
        }
    }

    fun onCreateFilePicked(uri: Uri?, grantedFlags: Int = VaultFiles.DEFAULT_PERSIST_FLAGS) {
        val pending = pendingCreate ?: return
        pendingCreate = null
        if (uri == null) {
            pending.second.fill(0)
            return
        }
        createState = createState.copy(working = true, error = null)
        scope.launch {
            val ok = withContext(Dispatchers.Default) {
                var createdVault: QaflVault? = null
                try {
                    // Argon2id, 64 MiB, iterations measured for about one second (MOBILE.md §5.8).
                    val millis = measureArgon2Millis(64u, 1u).toLong().coerceAtLeast(1)
                    val iterations = (1000L / millis).coerceIn(1L, 64L).toUInt()
                    val vault = QaflVault.create(pending.first, pending.second, 64u, iterations)
                    createdVault = vault
                    val bytes = vault.save()
                    graph.files.writeChecked(uri.toString(), bytes)
                    val ref = graph.files.adopt(uri, grantedFlags).copy(name = pending.first)
                    session.adoptOpen(ref, vault)
                    createdVault = null
                    true
                } catch (e: Exception) {
                    createdVault?.lock()
                    false
                } finally {
                    pending.second.fill(0)
                }
            }
            createState = if (ok) CreateVaultState() else createState.copy(working = false, error = context.getString(R.string.error_create_failed))
            if (ok) routes = emptyList()
        }
    }

    // ---------------------------------------------------------------- settings

    // ---------------------------------------------------------------- scanning (M5)

    /** A message on the camera screen ("not a one-time code"), cleared on the next try. */
    var scanMessage by mutableStateOf<String?>(null)
        private set
    /** Goes up after a QR code that was not a one-time code, so that the camera looks again. */
    var scanAttempt by mutableStateOf(0)
        private set
    var scanCodes by mutableStateOf<List<app.qafl.ui.screens.ScanCodeUi>>(emptyList())
        private set
    var scanSaving by mutableStateOf(false)
        private set
    private var scanText: ByteArray? = null
    private var scanSuggested: List<String?> = emptyList()

    fun startScan(forEdit: Boolean = false) {
        scanMessage = null
        push(Route.Scan(forEdit))
    }

    /** The camera or a picture found a QR code; [text] is wiped here. */
    fun onScanned(text: ByteArray, forEdit: Boolean) {
        val open = session.open.value
        if (open == null) {
            text.fill(0)
            return
        }
        if (forEdit) {
            scope.launch {
                val preview = withContext(Dispatchers.Default) { runCatching { open.vault.previewScan(text.copyOf()) }.getOrNull() }
                if (session.open.value?.vault !== open.vault) {
                    text.fill(0)
                    return@launch
                }
                val uri = text.decodeToString()
                text.fill(0)
                val problem = preview?.problem
                if (preview != null && problem == null && preview.codes.size == 1 && uri.startsWith("otpauth://totp", ignoreCase = true)) {
                    updateEdit { it.copy(otp = uri, otpOpen = false) }
                    back()
                } else {
                    val msg = when {
                        preview != null && preview.codes.size > 1 -> R.string.scan_edit_one_code
                        problem == app.qafl.core.ScanProblem.COUNTER_BASED -> R.string.scan_counter_based
                        problem == app.qafl.core.ScanProblem.UNREADABLE -> R.string.scan_unreadable
                        else -> R.string.scan_not_a_code
                    }
                    retryScan(context.getString(msg))
                }
            }
            return
        }
        scope.launch {
            val preview = withContext(Dispatchers.Default) { runCatching { open.vault.previewScan(text.copyOf()) }.getOrNull() }
            if (session.open.value?.vault !== open.vault) {
                text.fill(0)
                return@launch
            }
            val problem = preview?.problem
            if (preview == null || problem != null || preview.codes.isEmpty()) {
                text.fill(0)
                retryScan(
                    context.getString(
                        when (problem) {
                            app.qafl.core.ScanProblem.COUNTER_BASED -> R.string.scan_counter_based
                            app.qafl.core.ScanProblem.UNREADABLE -> R.string.scan_unreadable
                            else -> R.string.scan_not_a_code
                        },
                    ),
                )
                return@launch
            }
            scanText?.fill(0)
            scanText = text
            scanSuggested = preview.codes.map { it.suggestedItem }
            scanCodes = preview.codes.map {
                app.qafl.ui.screens.ScanCodeUi(
                    issuer = it.issuer,
                    account = it.account,
                    tileLetter = it.tileLetter,
                    tileHue = it.tileHue.toInt(),
                    suggestedTitle = it.suggestedTitle,
                    toSuggested = it.suggestedItem != null,
                )
            }
            routes = routes.filter { it !is Route.Scan }
            scanMessage = null
            tab = Tab.Codes
            sheet = Sheet.ScanResult
        }
    }

    /** The scan page's way out for a key that is written, not drawn: it is typed in the editor. */
    fun typeScanKey(forEdit: Boolean) {
        routes = routes.filterNot { it is Route.Scan }
        scanMessage = null
        if (!forEdit) startNew("login")
        openOtp()
    }

    private fun retryScan(message: String) {
        scanMessage = message
        scanAttempt++
    }

    fun toggleScanTarget(index: Int) {
        scanCodes = scanCodes.mapIndexed { i, code -> if (i == index) code.copy(toSuggested = !code.toSuggested) else code }
    }

    fun applyScan() {
        val text = scanText ?: return
        if (scanSaving) return
        val targets = scanCodes.mapIndexed { i, code ->
            app.qafl.core.ScanTarget(i.toUInt(), if (code.toSuggested) scanSuggested.getOrNull(i) else null)
        }
        val count = targets.size
        scanSaving = true
        scope.launch {
            val result = runCatching { session.change { it.applyScan(text.copyOf(), targets, null) } }.getOrNull()
            clearScan()
            sheet = null
            if (result == null) {
                toast.show(context.getString(R.string.error_save_failed), isError = true)
                return@launch
            }
            val outcome = result.second
            if (outcome == app.qafl.data.SaveOutcome.Conflict || outcome == app.qafl.data.SaveOutcome.OfflineOnly) {
                toastSave(outcome)
            } else {
                toast.show(context.resources.getQuantityString(R.plurals.toast_codes_added, count, count), told = Told.Saved)
            }
        }
    }

    fun cancelScan() {
        clearScan()
        sheet = null
    }

    private fun clearScan() {
        scanText?.fill(0)
        scanText = null
        scanSuggested = emptyList()
        scanCodes = emptyList()
        scanSaving = false
    }

    fun changeSettings(change: (app.qafl.data.AppSettings) -> app.qafl.data.AppSettings) {
        val before = graph.settings.value
        val after = change(before)
        scope.launch {
            graph.settingsStore.update(change)
            // Turning biometrics off deletes every wrapped key (MOBILE.md §7).
            if (before.biometric && !after.biometric) {
                withContext(Dispatchers.IO) { graph.biometric.deleteAll() }
                biometricReadyCache.clear()
            } else if (!before.biometric && after.biometric) {
                session.open.value?.ref?.let { offerBiometric(it) }
            }
        }
    }

    // ---------------------------------------------------------------- updates

    fun maybeAutoCheckForUpdates() {
        graph.updater.maybeAutoCheck()
    }

    fun checkForUpdates() {
        graph.updater.checkNow()
    }

    fun startUpdate() {
        graph.updater.startUpdate()
    }

    fun cancelUpdate() {
        graph.updater.cancelUpdate()
    }

    fun openUpdateReleasePage(url: String) {
        val safeUrl = if (app.qafl.update.UpdateUrls.isAllowedReleasePageUrl(url)) {
            url
        } else {
            app.qafl.update.UpdateUrls.RELEASES_PAGE_URL
        }
        host?.openUrl(safeUrl)
    }

    fun openUnknownAppSourcesSettings() {
        host?.openUnknownAppSourcesSettings()
    }

    fun onResumeForUpdates() {
        graph.updater.onResumeAfterPermissionCheck()
    }

    fun launchInstallConfirmation(intent: android.content.Intent): Boolean =
        host?.launchInstallConfirmation(intent) ?: false

    private fun nowSeconds(): Long = System.currentTimeMillis() / 1000

    // Last in the class: the first collection runs at once (Main.immediate) and may lock,
    // which touches every piece of state declared above.
    init {
        scope.launch {
            var lastItems: List<ItemSummary>? = null
            var lastBanner: app.qafl.data.VaultBanner? = null
            session.open.collect { open ->
                val merged = app.qafl.data.VaultBanner.Merged
                if (open?.banner == merged && lastBanner != merged) toast.show(context.getString(R.string.toast_merged), told = Told.Saved)
                lastBanner = open?.banner
                if (open == null) {
                    lastItems = null
                    onLocked()
                } else if (open.items !== lastItems) {
                    lastItems = open.items
                    if (query.isNotBlank()) changeQuery(query)
                }
            }
        }
    }
}

/**
 * The items behind one Safety check, in the report's order: one group per shared
 * password for Reused, one group otherwise. Ids the list doesn't know are left out.
 */
fun safetyGroups(items: List<ItemSummary>, safety: app.qafl.core.SafetyView?, check: SafetyCheck): List<List<ItemSummary>> {
    val s = safety ?: return emptyList()
    val byId = items.associateBy { it.id }
    fun map(ids: List<String>) = ids.mapNotNull { byId[it] }
    return when (check) {
        SafetyCheck.Reused -> s.reused.map(::map)
        SafetyCheck.Weak -> listOf(map(s.weak))
        SafetyCheck.Old -> listOf(map(s.old))
        SafetyCheck.NoCode -> listOf(map(s.noCode))
        SafetyCheck.Expiring -> listOf(map(s.expired + s.expiring))
    }.filter { it.isNotEmpty() }
}

/**
 * The one finding worth a line above the vault's list: something you would lose (an expired item)
 * first, then shared passwords, then weak ones. The rest waits in Safety, which counts everything.
 */
fun safetyNote(safety: app.qafl.core.SafetyView): SafetyNote? {
    val reused = safety.reused.sumOf { it.size }
    return when {
        safety.expired.isNotEmpty() -> SafetyNote(SafetyCheck.Expiring, safety.expired.size, expired = true)
        reused > 0 -> SafetyNote(SafetyCheck.Reused, reused)
        safety.weak.isNotEmpty() -> SafetyNote(SafetyCheck.Weak, safety.weak.size)
        else -> null
    }
}

/**
 * How many items need a new password, each counted once: shared, easy to guess, or with an end date
 * that has passed or is near. The number on the tab and over the pins, and the same one the desktop
 * shows beside Safety. Old passwords and missing codes have pins of their own and are not counted:
 * they are worth a look, and nothing is open because of them.
 */
fun itemsToFix(safety: app.qafl.core.SafetyView): Int {
    val ids = HashSet<String>()
    for (group in safety.reused) ids += group
    ids += safety.weak
    ids += safety.expired
    ids += safety.expiring
    return ids.size
}

/**
 * Pre-sorted and indexed view of a vault's items, recomputed only when [source] or
 * [localeTag] changes so composition never sorts or indexes the full vault repeatedly.
 */
class VaultIndex(
    val source: List<ItemSummary>,
    val localeTag: String,
    val all: List<ItemSummary>,
    val favorites: List<ItemSummary>,
    val recent: List<ItemSummary>,
    /** The last used that are no favorites. */
    val recentOthers: List<ItemSummary>,
    val chips: List<String>,
    /** The folders that hold items, by name, each with its count; the top level is the empty name. */
    val folders: List<Pair<String, Int>>,
    val byId: Map<String, ItemSummary>,
)

private class SortEntry(val item: ItemSummary, val key: CollationKey) : Comparable<SortEntry> {
    override fun compareTo(other: SortEntry): Int {
        val cmp = key.compareTo(other.key)
        return if (cmp != 0) cmp else item.id.compareTo(other.item.id)
    }
}

/**
 * Sorts [items] by title with [Collator] for [locale] (locale-correct Arabic and Latin order).
 * Precomputes [CollationKey] once per item so comparisons are fast byte-array comparisons.
 */
fun sortItemsByTitle(items: List<ItemSummary>, locale: Locale = Locale.getDefault()): List<ItemSummary> {
    if (items.size <= 1) return items
    val collator = Collator.getInstance(locale).apply { strength = Collator.SECONDARY }
    val entries = Array(items.size) { i -> SortEntry(items[i], collator.getCollationKey(items[i].title)) }
    entries.sort()
    return List(entries.size) { entries[it].item }
}

/** Top [limit] recently used items (`usedUnix > 0`) in O(n) without sorting the full list. */
fun topRecentItems(items: List<ItemSummary>, limit: Int = 5): List<ItemSummary> {
    if (limit <= 0 || items.isEmpty()) return emptyList()
    val top = ArrayList<ItemSummary>(limit + 1)
    for (item in items) {
        if (item.usedUnix <= 0) continue
        if (top.size < limit || item.usedUnix > top.last().usedUnix) {
            var pos = top.size
            while (pos > 0 && item.usedUnix > top[pos - 1].usedUnix) pos--
            top.add(pos, item)
            if (top.size > limit) top.removeAt(limit)
        }
    }
    return top
}

/** Builds a [VaultIndex] in a single scan plus one locale-collated sort. */
fun buildVaultIndex(items: List<ItemSummary>, locale: Locale = Locale.getDefault()): VaultIndex {
    val types = HashSet<String>(16)
    var hasPasskey = false
    val byId = HashMap<String, ItemSummary>((items.size * 4) / 3 + 1)
    val folderCounts = HashMap<String, Int>()
    for (item in items) {
        folderCounts[item.folder] = (folderCounts[item.folder] ?: 0) + 1
        types.add(item.typeId)
        if (item.hasPasskey) hasPasskey = true
        byId[item.id] = item
    }
    val chips = buildList {
        for (id in listOf("login", "card")) if (id in types) add(id)
        if (hasPasskey) add(FILTER_PASSKEYS)
        for (id in listOf("secure-note", "wifi")) if (id in types) add(id)
        for (id in listOf("identity", "api-key", "bank-account", "passport", "server", "software-licence")) {
            if (id in types) add(id)
        }
    }
    val all = sortItemsByTitle(items, locale)
    val favorites = all.filter { it.favorite }
    val recent = topRecentItems(items, RECENT_ITEMS)
    val collator = Collator.getInstance(locale)
    // A vault without folders has none to choose from.
    val folders = if (folderCounts.keys.all { it.isEmpty() }) emptyList() else folderCounts.toList().sortedWith { a, b -> collator.compare(a.first, b.first) }
    return VaultIndex(
        source = items,
        localeTag = locale.toLanguageTag(),
        all = all,
        favorites = favorites,
        recent = recent,
        recentOthers = topRecentItems(items.filterNot { it.favorite }, RECENT_ITEMS),
        chips = chips,
        folders = folders,
        byId = byId,
    )
}

/** The items a filter shows, in the order of the already-sorted [all]. */
fun filterItems(all: List<ItemSummary>, filter: String): List<ItemSummary> {
    val folder = filterFolder(filter)
    return when {
        folder != null -> all.filter { it.folder == folder }
        filter == FILTER_ALL -> all
        filter == FILTER_FAVORITES -> all.filter { it.favorite }
        filter == FILTER_PASSKEYS -> all.filter { it.hasPasskey }
        else -> all.filter { it.typeId == filter }
    }
}

/** How many of the last used items stand above the list. */
private const val RECENT_ITEMS = 4

/** How long a row says that it was copied. */
private const val COPIED_MS = 2600L

/** The generator's field when it makes the new password of the guided change. */
private const val CHANGE_KEY = "change"
