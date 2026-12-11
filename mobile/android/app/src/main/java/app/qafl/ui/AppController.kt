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
import app.qafl.ui.components.Tab
import app.qafl.ui.components.ToastState
import app.qafl.ui.screens.Attention
import app.qafl.ui.screens.CodeRowUi
import app.qafl.ui.screens.CodeUi
import app.qafl.ui.screens.CreateVaultState
import app.qafl.ui.screens.FILTER_ALL
import app.qafl.ui.screens.FILTER_PASSKEYS
import app.qafl.ui.screens.HealthUi
import app.qafl.ui.screens.SafetyCheck
import app.qafl.ui.screens.SafetyTabState
import app.qafl.ui.screens.UnlockUiState
import app.qafl.ui.screens.VaultTabState
import java.io.IOException
import java.util.Locale
import kotlinx.coroutines.Dispatchers
import kotlinx.coroutines.Job
import kotlinx.coroutines.launch
import kotlinx.coroutines.withContext

/** Pages that sit on top of the base screen; the back gesture pops them one by one. */
sealed interface Route {
    data object HowTo : Route
    data object Create : Route
    data class Item(val id: String) : Route
    data class LargeType(val id: String, val key: String) : Route
    data class SafetyList(val check: SafetyCheck) : Route
    data object Licences : Route
}

sealed interface Sheet {
    data object Switcher : Sheet
    data class Quick(val item: ItemSummary) : Sheet
    data class WifiQr(val network: String, val payload: String) : Sheet
}

/** Requests the activity carries out (pickers and the biometric prompt). */
interface Host {
    fun pickVaultFile()
    fun pickKeyFile()
    fun createVaultFile(suggestedName: String)
    fun promptBiometric(cipher: javax.crypto.Cipher, purpose: BiometricPurpose, onResult: (javax.crypto.Cipher?) -> Unit)
    fun openUrl(url: String)
    fun openAutofillSettings()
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
    private var autoPromptedFor: String? = null

    // Vault tab.
    var query by mutableStateOf("")
        private set
    var filter by mutableStateOf(FILTER_ALL)
        private set
    var results by mutableStateOf<List<ItemSummary>?>(null)
        private set
    private var searchJob: Job? = null

    // Codes tab.
    var codesQuery by mutableStateOf("")

    // Item page.
    val revealed = mutableStateMapOf<String, String>()

    // Create vault.
    var createState by mutableStateOf(CreateVaultState())
        private set
    private var pendingCreate: Pair<String, ByteArray>? = null

    init {
        scope.launch {
            session.open.collect { open ->
                if (open == null) onLocked()
            }
        }
    }

    // ---------------------------------------------------------------- navigation

    fun push(route: Route) {
        routes = routes + route
    }

    fun back(): Boolean {
        if (sheet != null) {
            sheet = null
            return true
        }
        val top = routes.lastOrNull() ?: return false
        if (top is Route.Item || top is Route.LargeType) revealed.clear()
        routes = routes.dropLast(1)
        return true
    }

    private fun onLocked() {
        sheet = null
        revealed.clear()
        routes = routes.filter { it is Route.HowTo || it is Route.Create }
        query = ""
        results = null
        filter = FILTER_ALL
        tab = Tab.Vault
        autoPromptedFor = null
    }

    // ---------------------------------------------------------------- files

    fun onVaultFilePicked(uri: Uri) {
        val ref = graph.files.adopt(uri)
        session.lock()
        session.adopt(ref)
        routes = emptyList()
        clearUnlock()
    }

    fun onKeyFilePicked(uri: Uri) {
        try {
            keyFile?.fill(0)
            keyFile = graph.files.readKeyFile(uri)
            keyFileName = graph.files.adopt(uri).fileName.takeIf { it.isNotEmpty() } ?: context.getString(R.string.key_file)
            val ref = session.selected.value
            if (ref != null) session.rememberKeyFileUse(ref, true)
            unlockError = null
        } catch (e: IOException) {
            unlockError = context.getString(R.string.error_key_file_unreadable)
        }
    }

    fun switchTo(ref: VaultRef) {
        sheet = null
        if (session.open.value?.ref?.uri == ref.uri) return
        session.lock()
        session.select(ref)
        clearUnlock()
    }

    private fun clearUnlock() {
        unlockError = null
        unlockWorking = false
        keyFile?.fill(0)
        keyFile = null
        keyFileName = null
        autoPromptedFor = null
    }

    // ---------------------------------------------------------------- unlock

    fun unlockState(ref: VaultRef): UnlockUiState {
        val settings = graph.settings.value
        val bio = graph.biometric
        val ready = settings.biometric && bio.available() && bio.hasKey(ref.uri) &&
            !bio.passwordDue(ref.uri, settings.passwordEveryDays)
        return UnlockUiState(
            vaultName = ref.name,
            meta = vaultMeta(ref),
            biometricReady = ready,
            usesKeyFile = ref.usesKeyFile || keyFile != null,
            keyFileName = keyFileName,
            working = unlockWorking,
            error = unlockError,
            errorCount = unlockErrorCount,
        )
    }

    fun vaultMeta(ref: VaultRef): String {
        val place = placeName(ref.place)
        val modified = graph.files.info(ref.uri).lastModifiedMillis
        return if (modified != null) {
            val ago = DateUtils.getRelativeTimeSpanString(modified, System.currentTimeMillis(), DateUtils.MINUTE_IN_MILLIS)
            context.getString(R.string.unlock_meta, ago.toString().lowercase(Locale.getDefault()), place)
        } else {
            place
        }
    }

    fun placeName(place: String): String =
        if (place == VaultFiles.PHONE) context.getString(R.string.place_phone) else place

    /** Opens the biometric prompt once when Unlock appears (MOBILE.md §5.1). */
    fun maybeAutoPrompt(ref: VaultRef) {
        if (autoPromptedFor == ref.uri) return
        autoPromptedFor = ref.uri
        if (unlockState(ref).biometricReady) unlockWithBiometric(ref)
    }

    fun unlockWithBiometric(ref: VaultRef) {
        val cipher = graph.biometric.decryptCipher(ref.uri)
        if (cipher == null) {
            unlockError = context.getString(R.string.error_biometric_changed)
            unlockErrorCount++
            return
        }
        host?.promptBiometric(cipher, BiometricPurpose.Unlock) { approved ->
            if (approved == null) return@promptBiometric
            val raw = try {
                graph.biometric.load(ref.uri, approved)
            } catch (e: Exception) {
                graph.biometric.delete(ref.uri)
                unlockError = context.getString(R.string.error_biometric_changed)
                unlockErrorCount++
                return@promptBiometric
            }
            scope.launch {
                unlockWorking = true
                val result = session.unlockWithRawKey(ref, raw)
                unlockWorking = false
                handle(result, ref, viaPassword = false)
            }
        }
    }

    fun unlockWithPassword(ref: VaultRef, password: ByteArray) {
        if (unlockWorking) return
        unlockWorking = true
        unlockError = null
        val key = keyFile?.copyOf()
        scope.launch {
            val result = session.unlockWithPassword(ref, password.takeIf { it.isNotEmpty() }, key)
            unlockWorking = false
            handle(result, ref, viaPassword = true)
        }
    }

    private fun handle(result: UnlockResult, ref: VaultRef, viaPassword: Boolean) {
        val message = when (result) {
            UnlockResult.Success -> null
            UnlockResult.WrongKey -> context.getString(
                if (keyFile != null || ref.usesKeyFile) R.string.error_wrong_key else R.string.error_wrong_password,
            )
            is UnlockResult.NeedsTooMuchMemory ->
                context.getString(R.string.error_kdf_memory, result.requiredMib.toInt(), result.allowedMib.toInt())
            UnlockResult.UnsupportedFormat -> context.getString(R.string.error_unsupported)
            UnlockResult.Damaged -> context.getString(R.string.error_damaged)
            UnlockResult.InvalidKeyFile -> context.getString(R.string.error_key_file_invalid)
            UnlockResult.FileUnavailable -> context.getString(R.string.error_file_unavailable)
        }
        if (message != null) {
            unlockError = message
            unlockErrorCount++
            return
        }
        clearUnlock()
        if (viaPassword) {
            graph.biometric.notePasswordUnlock(ref.uri)
            offerBiometric(ref)
        }
    }

    /** After a password unlock, store the key for biometric unlock if it is on and missing. */
    private fun offerBiometric(ref: VaultRef) {
        val settings = graph.settings.value
        val bio = graph.biometric
        if (!settings.biometric || !bio.available() || bio.hasKey(ref.uri)) return
        val open = session.open.value ?: return
        val cipher = bio.encryptCipher(ref.uri) ?: return
        host?.promptBiometric(cipher, BiometricPurpose.Enrol) { approved ->
            if (approved == null) return@promptBiometric
            val raw = runCatching { open.vault.rawKey() }.getOrNull() ?: return@promptBiometric
            runCatching { bio.store(ref.uri, approved, raw) }
            toast.show(context.getString(R.string.biometric_on))
        }
    }

    fun lock() = session.lock()

    // ---------------------------------------------------------------- vault tab

    fun changeQuery(text: String) {
        query = text
        searchJob?.cancel()
        val open = session.open.value ?: return
        if (text.isBlank()) {
            results = null
            return
        }
        searchJob = scope.launch {
            val found = withContext(Dispatchers.Default) {
                val ids = runCatching { open.vault.search(text, 200u) }.getOrDefault(emptyList())
                val byId = open.items.associateBy { it.id }
                ids.mapNotNull { byId[it] }
            }
            if (query == text) results = found
        }
    }

    fun changeFilter(value: String) {
        filter = value
    }

    fun vaultTabState(open: OpenVault): VaultTabState {
        val items = open.items
        val types = items.map { it.typeId }.toSet()
        val chips = buildList {
            for (id in listOf("login", "card")) if (id in types) add(id)
            if (items.any { it.hasPasskey }) add(FILTER_PASSKEYS)
            for (id in listOf("secure-note", "wifi")) if (id in types) add(id)
            for (id in listOf("identity", "api-key", "bank-account", "passport", "server", "software-licence")) {
                if (id in types) add(id)
            }
        }
        val safety = open.safety
        val attention = safety?.let {
            val reused = it.reused.sumOf { group -> group.size }
            val weak = it.weak.size
            val other = it.expired.size
            Attention(total = reused + weak + other, reused = reused, weak = weak, other = other)
        }
        return VaultTabState(
            vaultName = open.ref.name,
            itemCount = items.size,
            recent = items.filter { it.usedUnix > 0 }.sortedByDescending { it.usedUnix }.take(5),
            favorites = items.filter { it.favorite }.sortedBy { it.title.lowercase() },
            all = items.sortedBy { it.title.lowercase() },
            chips = chips,
            filter = filter,
            query = query,
            results = results,
            attention = attention,
            banner = when (open.banner) {
                app.qafl.data.VaultBanner.OfflineCopy -> context.getString(R.string.banner_offline_copy, placeName(open.ref.place))
                app.qafl.data.VaultBanner.SavedOnPhone -> context.getString(R.string.banner_saved_on_phone, placeName(open.ref.place))
                app.qafl.data.VaultBanner.Merged -> context.getString(R.string.banner_merged)
                null -> null
            },
            openKeyboard = graph.settings.value.keyboardOnVault,
        )
    }

    // ---------------------------------------------------------------- copy

    private fun clearsIn(): String = context.getString(R.string.toast_clears_in, graph.settings.value.clipboardSeconds)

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
        toast.show(context.getString(R.string.toast_copied, label), clearsIn())
    }

    /** Copies the current code, or the next one in its last 5 seconds (MOBILE.md §5.4). */
    fun copyCode(id: String) {
        val open = session.open.value ?: return
        val view = runCatching { open.vault.code(id, nowSeconds().toULong()) }.getOrNull() ?: return
        val bytes = if (view.remaining.toInt() <= 5) view.nextCode else view.code
        view.code.fill(0)
        graph.clipboard.copy(bytes, true, graph.settings.value.clipboardSeconds)
        view.nextCode.fill(0)
        toast.show(context.getString(R.string.toast_code_copied), clearsIn())
    }

    fun code(id: String): CodeUi? {
        val open = session.open.value ?: return null
        val v = runCatching { open.vault.code(id, nowSeconds().toULong()) }.getOrNull() ?: return null
        val code = app.qafl.core.formatCode(v.code.decodeToString())
        val next = app.qafl.core.formatCode(v.nextCode.decodeToString())
        v.code.fill(0)
        v.nextCode.fill(0)
        return CodeUi(code, next, v.remaining.toInt(), v.period.toInt(), v.steam)
    }

    fun codeRows(open: OpenVault): List<CodeRowUi> {
        val items = open.items.filter { it.hasCode }
        val filtered = if (codesQuery.isBlank()) {
            items
        } else {
            val ids = runCatching { open.vault.search(codesQuery, 500u) }.getOrDefault(emptyList()).toSet()
            items.filter { it.id in ids }
        }
        return filtered.sortedBy { it.title.lowercase() }.mapNotNull { item ->
            val code = code(item.id) ?: return@mapNotNull null
            val name = if (item.subtitle.isNotEmpty() && item.subtitleIsLtr) {
                item.title + " · " + item.subtitle.substringBefore('@')
            } else {
                item.title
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
        val h = runCatching { open.vault.itemHealth(id, nowSeconds()) }.getOrNull() ?: return null
        return HealthUi(h.quality, h.reusedWith.toInt(), expired = open.safety?.expired?.contains(id) == true)
    }

    fun lastUsed(item: ItemSummary): String {
        if (item.usedUnix <= 0) return context.getString(R.string.never_used)
        val rel = DateUtils.getRelativeTimeSpanString(
            item.usedUnix * 1000,
            System.currentTimeMillis(),
            DateUtils.DAY_IN_MILLIS,
        ).toString().lowercase(Locale.getDefault())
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
        val url = runCatching { open.vault.item(item.id).url }.getOrNull() ?: return
        val withScheme = if ("://" in url) url else "https://$url"
        if (withScheme.startsWith("http://") || withScheme.startsWith("https://")) host?.openUrl(withScheme)
    }

    // ---------------------------------------------------------------- safety

    fun safetyState(open: OpenVault): SafetyTabState {
        val s = open.safety ?: return SafetyTabState(null, 0, emptyMap())
        val counts = mapOf(
            SafetyCheck.Reused to s.reused.sumOf { it.size },
            SafetyCheck.Weak to s.weak.size,
            SafetyCheck.NoCode to s.noCode.size,
            SafetyCheck.Expiring to s.expired.size + s.expiring.size,
        )
        return SafetyTabState(s.score?.toInt(), s.attention.toInt(), counts)
    }

    fun safetyGroups(open: OpenVault, check: SafetyCheck): List<List<ItemSummary>> {
        val s = open.safety ?: return emptyList()
        val byId = open.items.associateBy { it.id }
        fun map(ids: List<String>) = ids.mapNotNull { byId[it] }
        return when (check) {
            SafetyCheck.Reused -> s.reused.map(::map).filter { it.isNotEmpty() }
            SafetyCheck.Weak -> listOf(map(s.weak))
            SafetyCheck.NoCode -> listOf(map(s.noCode))
            SafetyCheck.Expiring -> listOf(map(s.expired + s.expiring))
        }.filter { it.isNotEmpty() }
    }

    // ---------------------------------------------------------------- create

    fun onCreatePasswordChanged(text: String) {
        if (text.isEmpty()) {
            createState = createState.copy(quality = null)
            return
        }
        scope.launch {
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
    fun onCreateFilePicked(uri: Uri?) {
        val pending = pendingCreate ?: return
        pendingCreate = null
        if (uri == null) {
            pending.second.fill(0)
            return
        }
        createState = createState.copy(working = true, error = null)
        scope.launch {
            val ok = withContext(Dispatchers.Default) {
                try {
                    // Argon2id, 64 MiB, iterations measured for about one second (MOBILE.md §5.8).
                    val millis = measureArgon2Millis(64u, 1u).toLong().coerceAtLeast(1)
                    val iterations = (1000L / millis).coerceIn(1L, 64L).toUInt()
                    val vault = QaflVault.create(pending.first, pending.second, 64u, iterations)
                    val bytes = vault.save()
                    graph.files.writeChecked(uri.toString(), bytes)
                    val ref = graph.files.adopt(uri).copy(name = pending.first)
                    session.adoptOpen(ref, vault)
                    true
                } catch (e: Exception) {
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

    fun changeSettings(change: (app.qafl.data.AppSettings) -> app.qafl.data.AppSettings) {
        val before = graph.settings.value
        val after = change(before)
        scope.launch { graph.settingsStore.update(change) }
        // Turning biometrics off deletes every wrapped key (MOBILE.md §7).
        if (before.biometric && !after.biometric) graph.biometric.deleteAll()
    }

    private fun nowSeconds(): Long = System.currentTimeMillis() / 1000
}
