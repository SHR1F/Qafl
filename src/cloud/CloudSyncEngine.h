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

#ifndef QAFL_CLOUD_CLOUDSYNCENGINE_H
#define QAFL_CLOUD_CLOUDSYNCENGINE_H

#include "CloudSyncTypes.h"
#include "ICloudProvider.h"

#include <QDateTime>
#include <QObject>
#include <QPointer>
#include <QSharedPointer>
#include <QTimer>

#include <functional>

class Database;

namespace Qafl::Cloud
{
    class TokenStore;

    /**
     * Per-vault zero-knowledge bi-directional Cloud Sync state machine.
     *
     * Guarantees:
     * - Local .kdbx is always primary and writable offline.
     * - Remote providers only ever receive encrypted KDBX ciphertext.
     * - Divergent changes trigger: rolling pre-merge local backup -> decrypt remote with
     *   unlocked CompositeKey -> KeePassXC Merger (entry-level timestamp merge + history)
     *   -> local atomic save -> optimistic-concurrency upload (up to 3 retries).
     * - Network failures queue cleanly in OfflineQueued with exponential backoff.
     */
    class CloudSyncEngine : public QObject
    {
        Q_OBJECT

    public:
        using EditGuardCallback = std::function<bool()>;
        using TokenRefreshCallback = std::function<void(
            const SyncProfile&,
            const OAuthTokenSet&,
            std::function<void(bool ok, const OAuthTokenSet& refreshed, const QString& error, bool retryLater)>)>;
        using MergeHookCallback = std::function<bool(const QSharedPointer<Database>& remoteDb,
                                                     int& changeCountOut,
                                                     QString& errorOut)>;

        explicit CloudSyncEngine(QSharedPointer<Database> db,
                                 ICloudProvider* provider,
                                 const TokenStore* tokenStore,
                                 QObject* parent = nullptr);
        ~CloudSyncEngine() override;

        void setProfile(const SyncProfile& profile);
        const SyncProfile& profile() const;

        /** Point the engine at @p db and listen to its saves (instead of the previous database's). */
        void setDatabase(QSharedPointer<Database> db);
        void setProvider(ICloudProvider* provider);
        void setEditGuard(EditGuardCallback guard);
        void setTokenRefreshCallback(TokenRefreshCallback cb);
        void setMergeHook(MergeHookCallback hook);

        void setDebounceMs(int ms);
        void setPollIntervalMs(int ms);
        void setRetentionCount(int count);

        SyncState state() const;
        QString lastError() const;
        QString statusSubtitle() const;

        void notifyLocalSaved();
        void notifyVaultUnlocked();
        void notifyVaultLocked();
        void notifyWindowFocused();
        void notifyNetworkOnline();

        /**
         * Merge another device's version of the same vault into @p localDb: newest change wins and
         * deletions are applied. Returns the number of changes. May adjust times in @p remoteDb.
         */
        static int mergeRemoteInto(Database* remoteDb, Database* localDb);

    public slots:
        void syncNow();

    signals:
        void stateChanged(Qafl::Cloud::SyncState state, const QString& detail);
        void profileUpdated(const Qafl::Cloud::SyncProfile& profile);
        void mergeResolved(int changeCount);
        void conflictNeedsUser(const QString& savedRemoteCopyPath, const QString& reason);
        void authExpired();

    private:
        static constexpr int kMaxConflictRetries = 3;
        static constexpr int kFocusThrottleSecs = 30;
        static constexpr int kMaxBackoffMs = 300000; // 5 minutes

        void setState(SyncState next, const QString& detail = {});
        void beginSyncWithTokens();
        void handleTokenRefresh(bool ok, const OAuthTokenSet& refreshed, const QString& error, bool retryLater);
        void runSyncCycle(const OAuthTokenSet& tokens);
        void uploadLocalCiphertext(const OAuthTokenSet& tokens,
                                   const QString& expectedRev,
                                   const QByteArray& localHash);
        void downloadAndMerge(const OAuthTokenSet& tokens,
                              const RemoteFileMeta& remoteMeta,
                              bool fastForward,
                              const QByteArray& decisionLocalHash);
        bool mergeDownloadedCiphertext(const QByteArray& remoteCiphertext,
                                       bool& fastForwardIo,
                                       const QByteArray& decisionLocalHash,
                                       int& changeCountOut,
                                       QString& errorOut,
                                       QString& conflictCopyPathOut);
        void scheduleBackoffRetry();
        void resetBackoff();
        bool canRunNow() const;

        QSharedPointer<Database> m_db;
        QPointer<ICloudProvider> m_provider;
        const TokenStore* m_tokenStore = nullptr;
        SyncProfile m_profile;

        EditGuardCallback m_editGuard;
        TokenRefreshCallback m_tokenRefresh;
        MergeHookCallback m_mergeHook;

        SyncState m_state = SyncState::Disconnected;
        QString m_lastError;
        QTimer m_debounceTimer;
        QTimer m_pollTimer;
        QTimer m_backoffTimer;
        QDateTime m_lastCheckUtc;

        int m_debounceMs = 1500;
        int m_pollIntervalMs = 180000; // 3 minutes
        int m_backoffMs = 30000;
        int m_retentionCount = 10;
        int m_conflictRetryCount = 0;
        bool m_inFlight = false;
        bool m_pendingResync = false;
        bool m_suppressLocalSave = false;
        bool m_refreshedThisCycle = false;
        bool m_unlocked = true;
    };
} // namespace Qafl::Cloud

#endif // QAFL_CLOUD_CLOUDSYNCENGINE_H
