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

#include "CloudSyncManager.h"

#include "BackupHistory.h"
#include "DropboxProvider.h"
#include "GoogleDriveProvider.h"
#include "OAuthLoopback.h"
#include "SyncedFolderProvider.h"
#include "WebDavProvider.h"

#include "core/Config.h"
#include "core/Database.h"
#include "core/Metadata.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkInformation>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QUuid>

#include <algorithm>

namespace Qafl::Cloud
{
    namespace
    {
        QString defaultConfigDir()
        {
            const QString base = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
            return base.isEmpty() ? QDir::homePath() + QStringLiteral("/.qafl") : base;
        }
    } // namespace

    CloudSyncManager::CloudSyncManager(QNetworkAccessManager* netMgr, const QString& configDir, QObject* parent)
        : QObject(parent)
        , m_netMgr(netMgr)
        , m_configDir(configDir.isEmpty() ? defaultConfigDir() : configDir)
        , m_tokenStore(m_configDir)
    {
        if (!m_netMgr) {
            m_netMgr = new QNetworkAccessManager(this);
            m_ownsNetMgr = true;
        }
        loadProfiles();
        wireNetworkReachability();
    }

    CloudSyncManager::~CloudSyncManager() = default;

    CloudSyncManager* CloudSyncManager::instance()
    {
        static QPointer<CloudSyncManager> s_instance;
        if (!s_instance) {
            s_instance = new CloudSyncManager(nullptr, {}, QCoreApplication::instance());
        }
        return s_instance;
    }

    QString CloudSyncManager::profilesFilePath() const
    {
        return QDir(m_configDir).filePath(QStringLiteral("cloud-sync.json"));
    }

    QString CloudSyncManager::cloudCacheDirectory() const
    {
        return QDir(m_configDir).filePath(QStringLiteral("cloud-cache"));
    }

    QString CloudSyncManager::cloudCachePathForProfile(const QString& profileId) const
    {
        const QString safeId = profileId.trimmed().isEmpty()
                                   ? QUuid::createUuid().toString(QUuid::WithoutBraces)
                                   : profileId.trimmed();
        return QDir(cloudCacheDirectory()).filePath(safeId + QStringLiteral(".kdbx"));
    }

    bool CloudSyncManager::isCloudCachePath(const QString& filePath) const
    {
        if (filePath.trimmed().isEmpty()) {
            return false;
        }
        const QString cacheDir = QDir::fromNativeSeparators(QFileInfo(cloudCacheDirectory()).absoluteFilePath()).toLower();
        const QString normFile = QDir::fromNativeSeparators(QFileInfo(filePath).absoluteFilePath()).toLower();
        return normFile.startsWith(cacheDir + QLatin1Char('/'));
    }

    bool CloudSyncManager::isCloudOnlyProfilePath(const QString& filePath) const
    {
        const auto profile = profileForVault(filePath);
        return profile.has_value() && profile->enabled && profile->storageMode == StorageMode::CloudOnly
               && profile->provider != ProviderType::None;
    }

    bool CloudSyncManager::isCloudRecoverableProfilePath(const QString& filePath) const
    {
        const auto profile = profileForVault(filePath);
        return profile.has_value() && profile->enabled && profile->provider != ProviderType::None;
    }

    QString CloudSyncManager::resolveMigratedVaultPath(const QString& filePath) const
    {
        if (filePath.trimmed().isEmpty() || QFileInfo::exists(filePath) || profileForVault(filePath).has_value()) {
            return filePath;
        }
        const QString needle = normalizedVaultKey(filePath);
        for (auto it = m_profilesByVault.cbegin(); it != m_profilesByVault.cend(); ++it) {
            const SyncProfile& p = it.value();
            if (!p.enabled || p.previousLocalPath.trimmed().isEmpty() || p.localFilePath.trimmed().isEmpty()) {
                continue;
            }
            if (normalizedVaultKey(p.previousLocalPath) == needle) {
                return p.localFilePath;
            }
        }
        return filePath;
    }

    QString CloudSyncManager::providerDisplayNameForPath(const QString& filePath) const
    {
        const auto profile = profileForVault(filePath);
        if (!profile.has_value()) {
            return {};
        }
        return !profile->displayProvider.trimmed().isEmpty() ? profile->displayProvider.trimmed()
                                                             : providerDisplayName(profile->provider);
    }

    QString CloudSyncManager::displayNameForVaultPath(const QString& filePath) const
    {
        const auto profile = profileForVault(filePath);
        if (profile.has_value()) {
            if (!profile->vaultDisplayName.trimmed().isEmpty()) {
                return profile->vaultDisplayName.trimmed();
            }
            if (!profile->remotePath.trimmed().isEmpty()) {
                const QString remoteBase = QFileInfo(profile->remotePath.trimmed()).completeBaseName().trimmed();
                if (!remoteBase.isEmpty()) {
                    return remoteBase;
                }
            }
        }
        return QFileInfo(filePath).completeBaseName().trimmed();
    }

    QString CloudSyncManager::displayLocationForVaultPath(const QString& filePath) const
    {
        const auto profile = profileForVault(filePath);
        if (profile.has_value() && profile->enabled && profile->provider != ProviderType::None) {
            const QString providerLabel = !profile->displayProvider.trimmed().isEmpty()
                                              ? profile->displayProvider.trimmed()
                                              : providerDisplayName(profile->provider);
            if (profile->storageMode == StorageMode::CloudOnly) {
                return tr("%1 · Cloud only").arg(providerLabel);
            }
            return tr("%1 · %2").arg(providerLabel, QDir::toNativeSeparators(QFileInfo(filePath).absolutePath()));
        }
        return QDir::toNativeSeparators(QFileInfo(filePath).absolutePath());
    }

    void CloudSyncManager::migrateConfigVaultPath(const QString& oldPath, const QString& newPath)
    {
        if (oldPath.trimmed().isEmpty() || newPath.trimmed().isEmpty() || !config()) {
            return;
        }
        const QString oldNorm = normalizedVaultKey(oldPath);
        const QString newNative = QDir::toNativeSeparators(newPath);
        const QString newNorm = normalizedVaultKey(newPath);

        const auto rewriteList = [&](Config::ConfigKey key, bool prependIfMissing) {
            QStringList items = config()->get(key).toStringList();
            QStringList updated;
            QSet<QString> seen;
            bool replaced = false;
            for (const QString& item : items) {
                const QString norm = normalizedVaultKey(item);
                if (norm == oldNorm) {
                    replaced = true;
                    if (!seen.contains(newNorm)) {
                        seen.insert(newNorm);
                        updated.append(newNative);
                    }
                    continue;
                }
                if (!norm.isEmpty() && !seen.contains(norm)) {
                    seen.insert(norm);
                    updated.append(item);
                }
            }
            if (!replaced && prependIfMissing && !seen.contains(newNorm)) {
                updated.prepend(newNative);
            }
            if (updated != items) {
                config()->set(key, updated);
            }
        };

        if (config()->get(Config::RememberLastDatabases).toBool()) {
            rewriteList(Config::LastDatabases, true);
        }
        rewriteList(Config::LastOpenedDatabases, false);

        const QString lastActive = config()->get(Config::LastActiveDatabase).toString();
        if (!lastActive.isEmpty() && normalizedVaultKey(lastActive) == oldNorm) {
            config()->set(Config::LastActiveDatabase, newNative);
        }
    }

    QNetworkAccessManager* CloudSyncManager::networkAccessManager() const
    {
        return m_netMgr.data();
    }

    std::optional<OAuthTokenSet> CloudSyncManager::findReusableTokensForProvider(ProviderType type,
                                                                                 QString* customClientIdOut,
                                                                                 QString* sourceProfileIdOut) const
    {
        if (type != ProviderType::GoogleDrive && type != ProviderType::Dropbox) {
            return std::nullopt;
        }
        for (auto it = m_profilesByVault.cbegin(); it != m_profilesByVault.cend(); ++it) {
            const SyncProfile& p = it.value();
            if (p.provider != type || p.profileId.trimmed().isEmpty()) {
                continue;
            }
            const auto loaded = m_tokenStore.loadTokens(p.profileId);
            if (loaded.has_value() && (!loaded->accessToken.isEmpty() || !loaded->refreshToken.isEmpty())) {
                if (customClientIdOut) {
                    *customClientIdOut = p.customClientId;
                }
                if (sourceProfileIdOut) {
                    *sourceProfileIdOut = p.profileId;
                }
                return loaded;
            }
        }
        return std::nullopt;
    }

    void CloudSyncManager::ensureCloudOnlyCacheReady(const QString& localPath,
                                                     std::function<void(bool ok, const QString& error)> cb)
    {
        ensureCloudVaultReady(localPath, std::move(cb));
    }

    void CloudSyncManager::ensureCloudVaultReady(const QString& localPath,
                                                 std::function<void(bool ok, const QString& error)> cb)
    {
        const auto profileOpt = profileForVault(localPath);
        if (!profileOpt.has_value() || !profileOpt->enabled || profileOpt->provider == ProviderType::None) {
            if (cb) {
                cb(false, tr("No cloud sync profile was found for this vault."));
            }
            return;
        }

        const QFileInfo existingInfo(localPath);
        if (existingInfo.exists() && existingInfo.isFile() && existingInfo.size() > 0) {
            if (cb) {
                cb(true, {});
            }
            return;
        }

        const SyncProfile prof = *profileOpt;
        const QString providerLabel =
            !prof.displayProvider.trimmed().isEmpty() ? prof.displayProvider.trimmed() : providerDisplayName(prof.provider);

        auto* provider = createProvider(prof.provider, this);
        if (!provider) {
            if (cb) {
                cb(false, tr("Cloud provider %1 is unavailable.").arg(providerLabel));
            }
            return;
        }

        OAuthTokenSet initialTokens;
        if (provider->requiresAuth()) {
            QString tokErr;
            const auto loaded = m_tokenStore.loadTokens(prof.profileId, &tokErr);
            if (!loaded.has_value()) {
                provider->deleteLater();
                if (cb) {
                    cb(false,
                       tokErr.isEmpty() ? tr("Sign in to %1 to download this vault.").arg(providerLabel) : tokErr);
                }
                return;
            }
            initialTokens = *loaded;
        }

        auto runDownload = std::make_shared<std::function<void(OAuthTokenSet, bool)>>();
        QPointer<CloudSyncManager> self(this);
        QPointer<ICloudProvider> provPtr(provider);

        *runDownload = [self, provPtr, prof, localPath, providerLabel, runDownload, cb](OAuthTokenSet tokens,
                                                                                        bool allowRefresh) mutable {
            auto releaseSelfCycle = [runDownload]() {
                if (runDownload) {
                    *runDownload = {};
                }
            };
            if (!self || !provPtr) {
                releaseSelfCycle();
                if (cb) {
                    cb(false, tr("Cloud sync manager shut down before download completed."));
                }
                return;
            }

            const bool canRefresh = allowRefresh && !tokens.refreshToken.isEmpty()
                                    && (prof.provider == ProviderType::GoogleDrive || prof.provider == ProviderType::Dropbox);
            if (provPtr->requiresAuth() && canRefresh && tokens.isAccessTokenExpired()) {
                OAuthEndpointConfig cfg;
                if (prof.provider == ProviderType::GoogleDrive) {
                    cfg = GoogleDriveProvider::oauthConfig(prof.customClientId, tokens.clientSecret);
                } else {
                    cfg = DropboxProvider::oauthConfig(prof.customClientId, tokens.clientSecret);
                }
                OAuthLoopback::refreshAccessToken(
                    self->m_netMgr,
                    cfg,
                    tokens.refreshToken,
                    [self, provPtr, prof, tokens, runDownload, releaseSelfCycle, cb](bool ok,
                                                                                     const OAuthTokenSet& refreshed,
                                                                                     const QString& refreshErr,
                                                                                     bool /*retryLater*/) mutable {
                        if (!self || !provPtr) {
                            releaseSelfCycle();
                            if (cb) {
                                cb(false, tr("Cloud sync manager shut down during sign-in refresh."));
                            }
                            return;
                        }
                        if (!ok) {
                            provPtr->deleteLater();
                            releaseSelfCycle();
                            if (cb) {
                                cb(false,
                                   refreshErr.isEmpty() ? tr("Cloud session expired. Please sign in again.")
                                                        : refreshErr);
                            }
                            return;
                        }
                        OAuthTokenSet merged = refreshed;
                        if (merged.refreshToken.isEmpty()) {
                            merged.refreshToken = tokens.refreshToken;
                        }
                        if (merged.clientSecret.isEmpty()) {
                            merged.clientSecret = tokens.clientSecret;
                        }
                        self->m_tokenStore.saveTokens(prof.profileId, merged);
                        (*runDownload)(std::move(merged), false);
                    });
                return;
            }

            provPtr->downloadFile(
                prof,
                tokens,
                [self, provPtr, prof, localPath, providerLabel, tokens, canRefresh, runDownload, releaseSelfCycle, cb](
                    const SyncResult& res) mutable {
                    if (!self) {
                        if (provPtr) {
                            provPtr->deleteLater();
                        }
                        releaseSelfCycle();
                        return;
                    }
                    if (res.authExpired && canRefresh && provPtr) {
                        OAuthEndpointConfig cfg;
                        if (prof.provider == ProviderType::GoogleDrive) {
                            cfg = GoogleDriveProvider::oauthConfig(prof.customClientId, tokens.clientSecret);
                        } else {
                            cfg = DropboxProvider::oauthConfig(prof.customClientId, tokens.clientSecret);
                        }
                        OAuthLoopback::refreshAccessToken(
                            self->m_netMgr,
                            cfg,
                            tokens.refreshToken,
                            [self, provPtr, prof, tokens, origErr = res.error, runDownload, releaseSelfCycle, cb](
                                bool ok,
                                const OAuthTokenSet& refreshed,
                                const QString& refreshErr,
                                bool /*retryLater*/) mutable {
                                if (!self || !provPtr) {
                                    releaseSelfCycle();
                                    return;
                                }
                                if (!ok) {
                                    provPtr->deleteLater();
                                    releaseSelfCycle();
                                    if (cb) {
                                        cb(false, !refreshErr.isEmpty() ? refreshErr : origErr);
                                    }
                                    return;
                                }
                                OAuthTokenSet merged = refreshed;
                                if (merged.refreshToken.isEmpty()) {
                                    merged.refreshToken = tokens.refreshToken;
                                }
                                if (merged.clientSecret.isEmpty()) {
                                    merged.clientSecret = tokens.clientSecret;
                                }
                                self->m_tokenStore.saveTokens(prof.profileId, merged);
                                (*runDownload)(std::move(merged), false);
                            });
                        return;
                    }

                    if (provPtr) {
                        provPtr->deleteLater();
                    }
                    releaseSelfCycle();

                    if (!res.ok || res.data.isEmpty()) {
                        if (cb) {
                            const QString err = !res.error.isEmpty()
                                                    ? res.error
                                                    : tr("Could not download encrypted vault from %1.").arg(providerLabel);
                            cb(false, err);
                        }
                        return;
                    }

                    const QFileInfo destInfo(localPath);
                    if (!QDir().mkpath(destInfo.absolutePath())) {
                        if (cb) {
                            cb(false, tr("Could not create local cloud cache directory."));
                        }
                        return;
                    }

                    QSaveFile out(localPath);
                    if (!out.open(QIODevice::WriteOnly)) {
                        if (cb) {
                            cb(false, out.errorString());
                        }
                        return;
                    }
                    out.setPermissions(QFile::ReadOwner | QFile::WriteOwner);
                    if (out.write(res.data) != res.data.size() || !out.commit()) {
                        if (cb) {
                            cb(false, out.errorString());
                        }
                        return;
                    }

                    SyncProfile updated = prof;
                    if (!res.meta.fileId.isEmpty()) {
                        updated.remoteFileId = res.meta.fileId;
                    }
                    if (!res.meta.etagOrRev.isEmpty()) {
                        updated.lastSyncedRev = res.meta.etagOrRev;
                    }
                    updated.lastSyncedHash = QCryptographicHash::hash(res.data, QCryptographicHash::Sha256).toHex();
                    updated.lastSyncedAtUtc = QDateTime::currentDateTimeUtc();
                    self->upsertProfile(updated);

                    if (cb) {
                        cb(true, {});
                    }
                });
        };

        (*runDownload)(std::move(initialTokens), true);
    }

    bool CloudSyncManager::scrubAndRemoveFile(const QString& filePath)
    {
        if (filePath.trimmed().isEmpty() || !QFileInfo::exists(filePath)) {
            return true;
        }
        QFile file(filePath);
        const qint64 sz = file.size();
        if (sz > 0 && file.open(QIODevice::ReadWrite)) {
            QByteArray zeros(64 * 1024, '\0');
            qint64 remaining = sz;
            while (remaining > 0) {
                const qint64 chunk = (std::min)(remaining, static_cast<qint64>(zeros.size()));
                if (file.write(zeros.constData(), chunk) != chunk) {
                    break;
                }
                remaining -= chunk;
            }
            file.flush();
            file.close();
        }
        return QFile::remove(filePath);
    }

    QString CloudSyncManager::switchStorageMode(const QString& vaultFilePath,
                                                StorageMode targetMode,
                                                const QString& permanentLocalPath,
                                                QString* errorOut)
    {
        if (vaultFilePath.trimmed().isEmpty()) {
            if (errorOut) {
                *errorOut = QObject::tr("Vault file path is empty.");
            }
            return {};
        }

        const auto existing = profileForVault(vaultFilePath);
        if (targetMode == StorageMode::LocalOnly) {
            QString finalPath = vaultFilePath;
            if (isCloudCachePath(vaultFilePath)) {
                if (permanentLocalPath.trimmed().isEmpty()) {
                    if (errorOut) {
                        *errorOut = QObject::tr("Choose a local file location before switching to Local only.");
                    }
                    return {};
                }
                if (!BackupHistory::verifiedCopy(vaultFilePath, permanentLocalPath, errorOut)) {
                    return {};
                }
                finalPath = permanentLocalPath;
            }
            if (existing.has_value()) {
                removeProfile(existing->profileId, true, errorOut);
            }
            if (isCloudCachePath(vaultFilePath) && vaultFilePath != finalPath) {
                scrubAndRemoveFile(vaultFilePath);
            }
            if (finalPath != vaultFilePath) {
                migrateConfigVaultPath(vaultFilePath, finalPath);
            }
            return finalPath;
        }

        if (!existing.has_value() || existing->provider == ProviderType::None) {
            if (errorOut) {
                *errorOut = QObject::tr("Connect a cloud provider first.");
            }
            return {};
        }

        SyncProfile updated = *existing;
        updated.storageMode = targetMode;
        updated.enabled = true;
        if (updated.vaultDisplayName.trimmed().isEmpty()) {
            if (!isCloudCachePath(vaultFilePath)) {
                updated.vaultDisplayName = QFileInfo(vaultFilePath).completeBaseName().trimmed();
            } else if (!updated.remotePath.trimmed().isEmpty()) {
                updated.vaultDisplayName = QFileInfo(updated.remotePath.trimmed()).completeBaseName().trimmed();
            }
        }

        if (targetMode == StorageMode::CloudAndLocal) {
            QString finalPath = vaultFilePath;
            if (isCloudCachePath(vaultFilePath)) {
                if (permanentLocalPath.trimmed().isEmpty()) {
                    if (errorOut) {
                        *errorOut = QObject::tr("Choose where to save your permanent local copy.");
                    }
                    return {};
                }
                if (!BackupHistory::verifiedCopy(vaultFilePath, permanentLocalPath, errorOut)) {
                    return {};
                }
                finalPath = permanentLocalPath;
            }
            const QString oldKey = normalizedVaultKey(vaultFilePath);
            if (finalPath != vaultFilePath) {
                m_profilesByVault.remove(oldKey);
                updated.previousLocalPath = vaultFilePath;
                updated.localFilePath = finalPath;
            }
            if (!upsertProfile(updated, errorOut)) {
                return {};
            }
            if (isCloudCachePath(vaultFilePath) && vaultFilePath != finalPath) {
                scrubAndRemoveFile(vaultFilePath);
            }
            if (finalPath != vaultFilePath) {
                migrateConfigVaultPath(vaultFilePath, finalPath);
            }
            return finalPath;
        }

        // targetMode == StorageMode::CloudOnly
        if (updated.lastSyncedAtUtc.isNull() && updated.lastSyncedRev.isEmpty()) {
            if (errorOut) {
                *errorOut = QObject::tr("Complete at least one cloud sync before switching to Cloud only.");
            }
            return {};
        }
        const QString cachePath = cloudCachePathForProfile(updated.profileId);
        if (!QDir().mkpath(cloudCacheDirectory())) {
            if (errorOut) {
                *errorOut = QObject::tr("Could not create cloud cache directory.");
            }
            return {};
        }
        if (QFileInfo::exists(vaultFilePath) && vaultFilePath != cachePath) {
            if (!BackupHistory::verifiedCopy(vaultFilePath, cachePath, errorOut)) {
                return {};
            }
        }
        if (updated.lastSyncedHash.isEmpty() && QFileInfo::exists(cachePath)) {
            updated.lastSyncedHash = computeFileSha256(cachePath);
        }
        const QString oldKey = normalizedVaultKey(vaultFilePath);
        if (cachePath != vaultFilePath) {
            m_profilesByVault.remove(oldKey);
            updated.previousLocalPath = vaultFilePath;
            updated.localFilePath = cachePath;
        }
        if (!upsertProfile(updated, errorOut)) {
            return {};
        }
        if (cachePath != vaultFilePath) {
            migrateConfigVaultPath(vaultFilePath, cachePath);
        }
        return cachePath;
    }

    TokenStore* CloudSyncManager::tokenStore()
    {
        return &m_tokenStore;
    }

    const TokenStore* CloudSyncManager::tokenStore() const
    {
        return &m_tokenStore;
    }

    QString CloudSyncManager::normalizedVaultKey(const QString& vaultFilePath)
    {
        if (vaultFilePath.trimmed().isEmpty()) {
            return {};
        }
        const QFileInfo fi(vaultFilePath);
        const QString path = fi.exists() ? fi.canonicalFilePath() : fi.absoluteFilePath();
        return QDir::fromNativeSeparators(path).toLower();
    }

    void CloudSyncManager::wireNetworkReachability()
    {
        if (QNetworkInformation::loadDefaultBackend()) {
            if (auto* netInfo = QNetworkInformation::instance()) {
                connect(netInfo, &QNetworkInformation::reachabilityChanged, this, [this](QNetworkInformation::Reachability r) {
                    if (r == QNetworkInformation::Reachability::Online) {
                        const auto engines = m_enginesByVault.values();
                        for (const auto& engine : engines) {
                            if (engine) {
                                engine->notifyNetworkOnline();
                            }
                        }
                    }
                });
            }
        }
    }

    bool CloudSyncManager::loadProfiles(QString* errorOut)
    {
        m_profilesByVault.clear();
        QFile file(profilesFilePath());
        if (!file.exists()) {
            return true;
        }
        if (!file.open(QIODevice::ReadOnly)) {
            if (errorOut) {
                *errorOut = file.errorString();
            }
            return false;
        }
        QJsonParseError err{};
        const QJsonDocument doc = QJsonDocument::fromJson(file.readAll(), &err);
        if (err.error != QJsonParseError::NoError || !doc.isObject()) {
            if (errorOut) {
                *errorOut = err.errorString();
            }
            return false;
        }
        const QJsonArray arr = doc.object().value(QStringLiteral("profiles")).toArray();
        for (const QJsonValue& val : arr) {
            if (!val.isObject()) {
                continue;
            }
            SyncProfile p = SyncProfile::fromJson(val.toObject());
            const QString key = normalizedVaultKey(p.localFilePath);
            if (!key.isEmpty()) {
                m_profilesByVault.insert(key, p);
            }
        }
        return true;
    }

    bool CloudSyncManager::saveProfiles(QString* errorOut) const
    {
        const QFileInfo info(profilesFilePath());
        if (!QDir().mkpath(info.absolutePath())) {
            if (errorOut) {
                *errorOut = QObject::tr("Could not create cloud sync configuration directory.");
            }
            return false;
        }

        QJsonArray arr;
        for (auto it = m_profilesByVault.cbegin(); it != m_profilesByVault.cend(); ++it) {
            arr.append(it.value().toJson());
        }
        const QJsonObject root{{QStringLiteral("version"), 1}, {QStringLiteral("profiles"), arr}};
        const QByteArray payload = QJsonDocument(root).toJson(QJsonDocument::Indented);

        QSaveFile out(profilesFilePath());
        if (!out.open(QIODevice::WriteOnly) || out.write(payload) != payload.size() || !out.commit()) {
            if (errorOut) {
                *errorOut = out.errorString();
            }
            return false;
        }
        return true;
    }

    std::optional<SyncProfile> CloudSyncManager::profileForVault(const QString& vaultFilePath) const
    {
        const QString key = normalizedVaultKey(vaultFilePath);
        auto it = m_profilesByVault.constFind(key);
        if (it != m_profilesByVault.cend()) {
            return it.value();
        }
        if (isCloudCachePath(vaultFilePath)) {
            const QString targetName = QFileInfo(vaultFilePath).fileName().toLower();
            for (auto pit = m_profilesByVault.cbegin(); pit != m_profilesByVault.cend(); ++pit) {
                if (pit.value().storageMode == StorageMode::CloudOnly
                    && QFileInfo(cloudCachePathForProfile(pit.value().profileId)).fileName().toLower() == targetName) {
                    return pit.value();
                }
            }
        }
        return std::nullopt;
    }

    QList<SyncProfile> CloudSyncManager::allProfiles() const
    {
        return m_profilesByVault.values();
    }

    bool CloudSyncManager::upsertProfile(const SyncProfile& profile, QString* errorOut)
    {
        SyncProfile copy = profile;
        if (copy.profileId.trimmed().isEmpty()) {
            copy.profileId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        }
        const QString key = normalizedVaultKey(copy.localFilePath);
        if (key.isEmpty()) {
            if (errorOut) {
                *errorOut = QObject::tr("Vault file path is empty.");
            }
            return false;
        }
        // Keep profileId -> vault path 1:1 (remove stale key if this profile moved paths).
        for (auto it = m_profilesByVault.begin(); it != m_profilesByVault.end();) {
            if (it.value().profileId == copy.profileId && it.key() != key) {
                it = m_profilesByVault.erase(it);
            } else {
                ++it;
            }
        }
        m_profilesByVault.insert(key, copy);
        const bool saved = saveProfiles(errorOut);
        if (auto engine = m_enginesByVault.value(key)) {
            engine->setProvider(createProvider(copy.provider, engine));
            engine->setProfile(copy);
        }
        emit profileChanged(copy.localFilePath);
        return saved;
    }

    bool CloudSyncManager::removeProfile(const QString& profileId, bool deleteTokens, QString* errorOut)
    {
        QList<QPair<QString, QString>> removedEntries;
        for (auto it = m_profilesByVault.begin(); it != m_profilesByVault.end();) {
            if (it.value().profileId == profileId) {
                removedEntries.append({it.key(), it.value().localFilePath});
                it = m_profilesByVault.erase(it);
            } else {
                ++it;
            }
        }
        if (removedEntries.isEmpty()) {
            return true;
        }
        if (deleteTokens) {
            m_tokenStore.removeTokens(profileId);
        }
        for (const auto& [removedKey, removedVaultPath] : removedEntries) {
            if (auto engine = m_enginesByVault.value(removedKey)) {
                SyncProfile empty;
                empty.localFilePath = removedVaultPath;
                engine->setProfile(empty);
            }
        }
        const bool saved = saveProfiles(errorOut);
        for (const auto& [removedKey, removedVaultPath] : removedEntries) {
            Q_UNUSED(removedKey)
            emit profileChanged(removedVaultPath);
        }
        return saved;
    }

    ICloudProvider* CloudSyncManager::createProvider(ProviderType type, QObject* parent) const
    {
        QObject* owner = parent ? parent : const_cast<CloudSyncManager*>(this);
        switch (type) {
        case ProviderType::SyncedFolder:
            return new SyncedFolderProvider(owner);
        case ProviderType::WebDav:
            return new WebDavProvider(m_netMgr, owner);
        case ProviderType::GoogleDrive:
            return new GoogleDriveProvider(m_netMgr, owner);
        case ProviderType::Dropbox:
            return new DropboxProvider(m_netMgr, owner);
        case ProviderType::OneDrive:
        case ProviderType::None:
            return nullptr;
        }
        return nullptr;
    }

    CloudSyncEngine* CloudSyncManager::attachDatabase(const QSharedPointer<Database>& db,
                                                      CloudSyncEngine::EditGuardCallback editGuard,
                                                      CloudSyncEngine::MergeHookCallback mergeHook)
    {
        if (!db || db->filePath().isEmpty()) {
            return nullptr;
        }
        const QString vaultPath = db->filePath();
        const QString key = normalizedVaultKey(vaultPath);

        if (auto existing = m_enginesByVault.value(key)) {
            // The vault was reloaded from disk (or reopened): follow the new Database object, not the old one.
            existing->setDatabase(db);
            if (editGuard) {
                existing->setEditGuard(std::move(editGuard));
            }
            if (mergeHook) {
                existing->setMergeHook(std::move(mergeHook));
            }
            return existing;
        }

        SyncProfile profile;
        if (auto found = profileForVault(vaultPath)) {
            profile = *found;
            if (profile.vaultDisplayName.trimmed().isEmpty() && db->metadata()
                && !db->metadata()->name().trimmed().isEmpty()) {
                profile.vaultDisplayName = db->metadata()->name().trimmed();
                m_profilesByVault.insert(key, profile);
                saveProfiles();
            }
        } else {
            // Auto-detect Tier 1 synced folder if the vault already lives inside OneDrive/Dropbox/Google Drive.
            const QString detected = SyncedFolderProvider::detectProviderForPath(vaultPath);
            profile.localFilePath = vaultPath;
            profile.vaultUuid = db->uuid().toString(QUuid::WithoutBraces);
            if (!detected.isEmpty()) {
                profile.provider = ProviderType::SyncedFolder;
                profile.displayProvider = detected;
                profile.remotePath = vaultPath;
                profile.enabled = true;
            }
        }

        auto* engine = new CloudSyncEngine({}, nullptr, &m_tokenStore, this);
        engine->setDatabase(db);
        engine->setProvider(createProvider(profile.provider, engine));
        engine->setEditGuard(std::move(editGuard));
        engine->setMergeHook(std::move(mergeHook));
        engine->setTokenRefreshCallback(
            [this](const SyncProfile& prof,
                   const OAuthTokenSet& cur,
                   std::function<void(bool, const OAuthTokenSet&, const QString&, bool)> cb) {
                OAuthEndpointConfig cfg;
                if (prof.provider == ProviderType::GoogleDrive) {
                    cfg = GoogleDriveProvider::oauthConfig(prof.customClientId, cur.clientSecret);
                } else if (prof.provider == ProviderType::Dropbox) {
                    cfg = DropboxProvider::oauthConfig(prof.customClientId, cur.clientSecret);
                }
                OAuthLoopback::refreshAccessToken(m_netMgr, cfg, cur.refreshToken, std::move(cb));
            });
        engine->setProfile(profile);

        connect(engine, &CloudSyncEngine::profileUpdated, this, [this, key](const SyncProfile& updated) {
            if (!updated.profileId.isEmpty() && m_profilesByVault.contains(key)) {
                m_profilesByVault.insert(key, updated);
                saveProfiles();
            }
        });
        connect(engine,
                &CloudSyncEngine::stateChanged,
                this,
                [this, vaultPath](SyncState state, const QString& detail) {
                    emit vaultSyncStateChanged(vaultPath, state, detail);
                });
        connect(engine, &CloudSyncEngine::mergeResolved, this, [this, vaultPath](int count) {
            emit vaultMergeResolved(vaultPath, count);
        });
        connect(engine,
                &CloudSyncEngine::conflictNeedsUser,
                this,
                [this, vaultPath](const QString& copyPath, const QString& reason) {
                    emit vaultConflictNeedsUser(vaultPath, copyPath, reason);
                });

        m_enginesByVault.insert(key, engine);
        return engine;
    }

    void CloudSyncManager::detachDatabase(const QString& vaultFilePath)
    {
        const QString key = normalizedVaultKey(vaultFilePath);
        const auto profile = profileForVault(vaultFilePath);
        bool syncInFlightOrQueued = false;
        if (auto engine = m_enginesByVault.take(key)) {
            const SyncState st = engine->state();
            syncInFlightOrQueued = (st == SyncState::Checking || st == SyncState::Downloading
                                    || st == SyncState::Merging || st == SyncState::Uploading
                                    || st == SyncState::OfflineQueued);
            engine->notifyVaultLocked();
            engine->deleteLater();
        }
        // Only purge a CloudOnly cache if the exact ciphertext on disk is confirmed synced remotely
        // (and no upload/sync is still in flight or queued), so newly created or edited vaults are never lost.
        if (profile.has_value() && profile->storageMode == StorageMode::CloudOnly && isCloudCachePath(vaultFilePath)
            && !syncInFlightOrQueued && !profile->lastSyncedRev.trimmed().isEmpty()
            && !profile->lastSyncedHash.isEmpty() && QFileInfo::exists(vaultFilePath)) {
            const QByteArray currentSha = computeFileSha256(vaultFilePath);
            if (!currentSha.isEmpty() && currentSha.toLower() == profile->lastSyncedHash.toLower()) {
                scrubAndRemoveFile(vaultFilePath);
            }
        }
    }

    CloudSyncEngine* CloudSyncManager::engineForVault(const QString& vaultFilePath) const
    {
        return m_enginesByVault.value(normalizedVaultKey(vaultFilePath));
    }

    QList<DetectedSyncFolder> CloudSyncManager::detectCloudFolders()
    {
        return SyncedFolderProvider::detectSyncFolders();
    }
} // namespace Qafl::Cloud
