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

#ifndef QAFL_CLOUD_CLOUDSYNCMANAGER_H
#define QAFL_CLOUD_CLOUDSYNCMANAGER_H

#include "CloudSyncEngine.h"
#include "CloudSyncTypes.h"
#include "SyncedFolderProvider.h"
#include "TokenStore.h"

#include <QHash>
#include <QObject>
#include <QPointer>
#include <QSharedPointer>
#include <QString>

#include <memory>
#include <optional>

class Database;
class QNetworkAccessManager;

namespace Qafl::Cloud
{
    /**
     * Application-level manager owning per-vault CloudSyncEngine instances,
     * non-secret profile persistence (%LOCALAPPDATA%/Qafl/cloud-sync.json),
     * OS-protected TokenStore, and QNetworkInformation reachability wiring.
     */
    class CloudSyncManager : public QObject
    {
        Q_OBJECT

    public:
        explicit CloudSyncManager(QNetworkAccessManager* netMgr = nullptr,
                                  const QString& configDir = {},
                                  QObject* parent = nullptr);
        ~CloudSyncManager() override;

        static CloudSyncManager* instance();

        QString profilesFilePath() const;
        QString cloudCacheDirectory() const;
        QString cloudCachePathForProfile(const QString& profileId) const;
        bool isCloudCachePath(const QString& filePath) const;
        bool isCloudOnlyProfilePath(const QString& filePath) const;
        bool isCloudRecoverableProfilePath(const QString& filePath) const;
        QString resolveMigratedVaultPath(const QString& filePath) const;
        QString providerDisplayNameForPath(const QString& filePath) const;
        QString displayNameForVaultPath(const QString& filePath) const;
        QString displayLocationForVaultPath(const QString& filePath) const;
        QNetworkAccessManager* networkAccessManager() const;
        std::optional<OAuthTokenSet> findReusableTokensForProvider(ProviderType type,
                                                                   QString* customClientIdOut = nullptr,
                                                                   QString* sourceProfileIdOut = nullptr) const;
        void ensureCloudVaultReady(const QString& localPath,
                                   std::function<void(bool ok, const QString& error)> cb);
        void ensureCloudOnlyCacheReady(const QString& localPath,
                                       std::function<void(bool ok, const QString& error)> cb);
        static void migrateConfigVaultPath(const QString& oldPath, const QString& newPath);
        static bool scrubAndRemoveFile(const QString& filePath);
        TokenStore* tokenStore();
        const TokenStore* tokenStore() const;

        bool loadProfiles(QString* errorOut = nullptr);
        bool saveProfiles(QString* errorOut = nullptr) const;

        std::optional<SyncProfile> profileForVault(const QString& vaultFilePath) const;
        QList<SyncProfile> allProfiles() const;
        bool upsertProfile(const SyncProfile& profile, QString* errorOut = nullptr);
        bool removeProfile(const QString& profileId, bool deleteTokens = true, QString* errorOut = nullptr);
        QString switchStorageMode(const QString& vaultFilePath,
                                  StorageMode targetMode,
                                  const QString& permanentLocalPath = {},
                                  QString* errorOut = nullptr);

        CloudSyncEngine* attachDatabase(const QSharedPointer<Database>& db,
                                        CloudSyncEngine::EditGuardCallback editGuard = {},
                                        CloudSyncEngine::MergeHookCallback mergeHook = {});
        void detachDatabase(const QString& vaultFilePath);
        CloudSyncEngine* engineForVault(const QString& vaultFilePath) const;

        ICloudProvider* createProvider(ProviderType type, QObject* parent = nullptr) const;
        static QList<DetectedSyncFolder> detectCloudFolders();

    signals:
        void profileChanged(const QString& vaultFilePath);
        void vaultSyncStateChanged(const QString& vaultFilePath,
                                   Qafl::Cloud::SyncState state,
                                   const QString& detail);
        void vaultMergeResolved(const QString& vaultFilePath, int changeCount);
        void vaultConflictNeedsUser(const QString& vaultFilePath,
                                    const QString& savedRemoteCopyPath,
                                    const QString& reason);

    private:
        static QString normalizedVaultKey(const QString& vaultFilePath);
        void wireNetworkReachability();

        QPointer<QNetworkAccessManager> m_netMgr;
        bool m_ownsNetMgr = false;
        QString m_configDir;
        TokenStore m_tokenStore;
        QHash<QString, SyncProfile> m_profilesByVault; // key = normalized localFilePath
        QHash<QString, QPointer<CloudSyncEngine>> m_enginesByVault;
    };
} // namespace Qafl::Cloud

#endif // QAFL_CLOUD_CLOUDSYNCMANAGER_H
