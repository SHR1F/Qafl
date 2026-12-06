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

#include "DropboxProvider.h"
#include "GoogleDriveProvider.h"
#include "OAuthLoopback.h"
#include "OneDriveProvider.h"
#include "SyncedFolderProvider.h"
#include "WebDavProvider.h"

#include "core/Database.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkInformation>
#include <QSaveFile>
#include <QStandardPaths>
#include <QUuid>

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
        if (it == m_profilesByVault.cend()) {
            return std::nullopt;
        }
        return it.value();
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
        QString removedKey;
        QString removedVaultPath;
        for (auto it = m_profilesByVault.cbegin(); it != m_profilesByVault.cend(); ++it) {
            if (it.value().profileId == profileId) {
                removedKey = it.key();
                removedVaultPath = it.value().localFilePath;
                break;
            }
        }
        if (removedKey.isEmpty()) {
            return true;
        }
        m_profilesByVault.remove(removedKey);
        if (deleteTokens) {
            m_tokenStore.removeTokens(profileId);
        }
        if (auto engine = m_enginesByVault.value(removedKey)) {
            SyncProfile empty;
            empty.localFilePath = removedVaultPath;
            engine->setProfile(empty);
        }
        const bool saved = saveProfiles(errorOut);
        emit profileChanged(removedVaultPath);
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
            return new OneDriveProvider(m_netMgr, owner);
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
            existing->setDatabase(db);
            return existing;
        }

        SyncProfile profile;
        if (auto found = profileForVault(vaultPath)) {
            profile = *found;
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

        auto* engine = new CloudSyncEngine(db, nullptr, &m_tokenStore, this);
        engine->setProvider(createProvider(profile.provider, engine));
        engine->setEditGuard(std::move(editGuard));
        engine->setMergeHook(std::move(mergeHook));
        engine->setTokenRefreshCallback(
            [this](const SyncProfile& prof,
                   const OAuthTokenSet& cur,
                   std::function<void(bool, const OAuthTokenSet&, const QString&)> cb) {
                OAuthEndpointConfig cfg;
                if (prof.provider == ProviderType::GoogleDrive) {
                    cfg = GoogleDriveProvider::oauthConfig(prof.customClientId);
                } else if (prof.provider == ProviderType::Dropbox) {
                    cfg = DropboxProvider::oauthConfig(prof.customClientId);
                } else if (prof.provider == ProviderType::OneDrive) {
                    cfg = OneDriveProvider::oauthConfig(prof.customClientId);
                }
                OAuthLoopback::refreshAccessToken(m_netMgr, cfg, cur.refreshToken, std::move(cb));
            });
        engine->setProfile(profile);

        connect(db.data(), &Database::databaseSaved, engine, &CloudSyncEngine::notifyLocalSaved);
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
        if (auto engine = m_enginesByVault.take(key)) {
            engine->notifyVaultLocked();
            engine->deleteLater();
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
