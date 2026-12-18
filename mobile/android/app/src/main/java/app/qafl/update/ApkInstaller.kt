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

package app.qafl.update

import android.app.PendingIntent
import android.content.BroadcastReceiver
import android.content.Context
import android.content.Intent
import android.content.pm.PackageInstaller
import android.os.Build
import androidx.core.content.IntentCompat
import app.qafl.QaflApplication
import java.io.File

/** Abstraction over Android's [PackageInstaller] session API and unknown-sources check. */
interface ApkInstaller {
    fun canRequestPackageInstalls(): Boolean

    /** Streams a verified APK into a [PackageInstaller] session and commits it. */
    fun commitInstallSession(apkFile: File): Boolean

    /** Best-effort abandon of the last pending install session when the user cancels. */
    fun abandonPendingSession() {}

    /** True if [sessionId] belongs to the active install session (or isn't a known stale/abandoned one). */
    fun isActiveSession(sessionId: Int): Boolean = true

    /** Marks [sessionId] as finished once a terminal PackageInstaller callback arrives. */
    fun clearActiveSession(sessionId: Int) {}
}

class AndroidApkInstaller(private val context: Context) : ApkInstaller {
    private val sessionLock = Any()
    private var lastSessionId: Int = -1
    private val abandonedSessionIds = HashSet<Int>()

    override fun canRequestPackageInstalls(): Boolean =
        runCatching { context.packageManager.canRequestPackageInstalls() }.getOrDefault(false)

    override fun isActiveSession(sessionId: Int): Boolean = synchronized(sessionLock) {
        if (sessionId in abandonedSessionIds) return false
        lastSessionId < 0 || lastSessionId == sessionId
    }

    override fun clearActiveSession(sessionId: Int) {
        synchronized(sessionLock) {
            if (lastSessionId == sessionId) lastSessionId = -1
            abandonedSessionIds.remove(sessionId)
        }
    }

    override fun abandonPendingSession() {
        val id = synchronized(sessionLock) {
            val cur = lastSessionId
            lastSessionId = -1
            if (cur >= 0) abandonedSessionIds.add(cur)
            cur
        }
        if (id >= 0) {
            runCatching { context.packageManager.packageInstaller.abandonSession(id) }
        }
    }

    override fun commitInstallSession(apkFile: File): Boolean {
        if (!apkFile.isFile) return false
        val installer = context.packageManager.packageInstaller
        val length = apkFile.length()
        if (length <= 0L) return false
        val params = PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_FULL_INSTALL).apply {
            setSize(length)
            setAppPackageName(context.packageName)
        }
        var sessionId = -1
        var session: PackageInstaller.Session? = null
        return try {
            sessionId = installer.createSession(params)
            synchronized(sessionLock) {
                if (lastSessionId >= 0 && lastSessionId != sessionId) {
                    abandonedSessionIds.add(lastSessionId)
                }
                lastSessionId = sessionId
                abandonedSessionIds.remove(sessionId)
            }
            session = installer.openSession(sessionId)
            session.openWrite("qafl-update.apk", 0, length).use { out ->
                apkFile.inputStream().use { input ->
                    val buf = ByteArray(64 * 1024)
                    while (true) {
                        val n = input.read(buf)
                        if (n <= 0) break
                        out.write(buf, 0, n)
                    }
                }
                session.fsync(out)
            }
            val callbackIntent = Intent(context, UpdateInstallReceiver::class.java)
            val flags = PendingIntent.FLAG_UPDATE_CURRENT or
                if (Build.VERSION.SDK_INT >= 31) PendingIntent.FLAG_MUTABLE else 0
            val pending = PendingIntent.getBroadcast(context, sessionId, callbackIntent, flags)
            session.commit(pending.intentSender)
            session.close()
            session = null
            true
        } catch (e: Exception) {
            synchronized(sessionLock) {
                if (lastSessionId == sessionId) lastSessionId = -1
                if (sessionId >= 0) abandonedSessionIds.add(sessionId)
            }
            runCatching { session?.abandon() }
            runCatching { session?.close() }
            if (sessionId >= 0) runCatching { installer.abandonSession(sessionId) }
            false
        }
    }
}

/** Receives [PackageInstaller] session callbacks and routes them to [UpdateController]. */
class UpdateInstallReceiver : BroadcastReceiver() {
    override fun onReceive(context: Context, intent: Intent) {
        val status = intent.getIntExtra(PackageInstaller.EXTRA_STATUS, PackageInstaller.STATUS_FAILURE)
        val sessionId = intent.getIntExtra(PackageInstaller.EXTRA_SESSION_ID, -1).takeIf { it >= 0 }
        val confirm = IntentCompat.getParcelableExtra(intent, Intent.EXTRA_INTENT, Intent::class.java)
        val app = context.applicationContext as? QaflApplication
        val updater = app?.graph?.updater
        if (updater != null) {
            updater.onInstallStatus(status, confirm, sessionId) { confirmIntent ->
                val activityLaunched = app.controller.launchInstallConfirmation(confirmIntent)
                if (activityLaunched) {
                    true
                } else {
                    runCatching {
                        context.startActivity(confirmIntent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK))
                    }.isSuccess
                }
            }
        } else if (status == PackageInstaller.STATUS_PENDING_USER_ACTION && confirm != null) {
            runCatching { context.startActivity(confirm.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK)) }
        }
    }
}
