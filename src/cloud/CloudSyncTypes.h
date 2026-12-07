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

#ifndef QAFL_CLOUDSYNCTYPES_H
#define QAFL_CLOUDSYNCTYPES_H

#include <QByteArray>
#include <QCryptographicHash>
#include <QDateTime>
#include <QFile>
#include <QJsonObject>
#include <QMetaType>
#include <QString>
#include <QUrl>

#include <botan/mem_ops.h>

#include <functional>

namespace Qafl::Cloud
{
    enum class ProviderType
    {
        None = 0,
        SyncedFolder,
        WebDav,
        GoogleDrive,
        Dropbox,
        OneDrive
    };

    enum class StorageMode
    {
        LocalOnly = 0,
        CloudAndLocal,
        CloudOnly
    };

    enum class SyncState
    {
        Disconnected = 0,
        Synced,
        Checking,
        Downloading,
        Merging,
        Uploading,
        OfflineQueued,
        AuthExpired,
        ConflictNeedsUser,
        Error
    };

    inline void scrubBytes(QByteArray& buffer)
    {
        if (!buffer.isEmpty()) {
            Botan::secure_scrub_memory(buffer.data(), static_cast<size_t>(buffer.size()));
            buffer.clear();
        }
    }

    inline void scrubString(QString& value)
    {
        if (!value.isEmpty()) {
            Botan::secure_scrub_memory(value.data(), static_cast<size_t>(value.size()) * sizeof(QChar));
            value.clear();
        }
    }

    inline bool constantTimeEqual(const QByteArray& lhs, const QByteArray& rhs)
    {
        if (lhs.size() != rhs.size()) {
            return false;
        }
        unsigned char diff = 0;
        for (qsizetype i = 0; i < lhs.size(); ++i) {
            diff |= static_cast<unsigned char>(lhs.at(i) ^ rhs.at(i));
        }
        return diff == 0;
    }

    inline QByteArray computeFileSha256(const QString& filePath, QString* errorOut = nullptr)
    {
        QFile file(filePath);
        if (!file.open(QIODevice::ReadOnly)) {
            if (errorOut) {
                *errorOut = file.errorString();
            }
            return {};
        }
        QCryptographicHash hasher(QCryptographicHash::Sha256);
        if (!hasher.addData(&file)) {
            if (errorOut) {
                *errorOut = file.errorString();
            }
            return {};
        }
        return hasher.result().toHex();
    }

    inline QString providerKey(ProviderType type)
    {
        switch (type) {
        case ProviderType::None:
            return QStringLiteral("none");
        case ProviderType::SyncedFolder:
            return QStringLiteral("synced-folder");
        case ProviderType::WebDav:
            return QStringLiteral("webdav");
        case ProviderType::GoogleDrive:
            return QStringLiteral("google-drive");
        case ProviderType::Dropbox:
            return QStringLiteral("dropbox");
        case ProviderType::OneDrive:
            return QStringLiteral("onedrive");
        }
        return QStringLiteral("none");
    }

    inline ProviderType providerFromKey(const QString& key)
    {
        const QString lower = key.trimmed().toLower();
        if (lower == QLatin1String("synced-folder")) {
            return ProviderType::SyncedFolder;
        }
        if (lower == QLatin1String("webdav")) {
            return ProviderType::WebDav;
        }
        if (lower == QLatin1String("google-drive")) {
            return ProviderType::GoogleDrive;
        }
        if (lower == QLatin1String("dropbox")) {
            return ProviderType::Dropbox;
        }
        if (lower == QLatin1String("onedrive")) {
            return ProviderType::OneDrive;
        }
        return ProviderType::None;
    }

    inline QString providerDisplayName(ProviderType type)
    {
        switch (type) {
        case ProviderType::None:
            return QStringLiteral("Local");
        case ProviderType::SyncedFolder:
            return QStringLiteral("Synced Folder");
        case ProviderType::WebDav:
            return QStringLiteral("WebDAV");
        case ProviderType::GoogleDrive:
            return QStringLiteral("Google Drive");
        case ProviderType::Dropbox:
            return QStringLiteral("Dropbox");
        case ProviderType::OneDrive:
            return QStringLiteral("OneDrive");
        }
        return QStringLiteral("Local");
    }

    inline QString storageModeKey(StorageMode mode)
    {
        switch (mode) {
        case StorageMode::LocalOnly:
            return QStringLiteral("local-only");
        case StorageMode::CloudAndLocal:
            return QStringLiteral("cloud-and-local");
        case StorageMode::CloudOnly:
            return QStringLiteral("cloud-only");
        }
        return QStringLiteral("local-only");
    }

    inline StorageMode storageModeFromKey(const QString& key, bool fallbackEnabled = false)
    {
        const QString lower = key.trimmed().toLower();
        if (lower == QLatin1String("cloud-only")) {
            return StorageMode::CloudOnly;
        }
        if (lower == QLatin1String("cloud-and-local")) {
            return StorageMode::CloudAndLocal;
        }
        if (lower == QLatin1String("local-only")) {
            return StorageMode::LocalOnly;
        }
        return fallbackEnabled ? StorageMode::CloudAndLocal : StorageMode::LocalOnly;
    }

    // Secrets are stored exclusively in TokenStore (OS DPAPI/Keychain), never in SyncProfile or qafl.ini.
    struct OAuthTokenSet
    {
        QByteArray accessToken;
        QByteArray refreshToken;
        QByteArray password; // WebDAV app password / basic auth secret
        QByteArray clientSecret; // Optional user-supplied Desktop OAuth client_secret (e.g. Google Drive)
        QString tokenType = QStringLiteral("Bearer");
        QString scope;
        QDateTime expiresAtUtc;

        OAuthTokenSet() = default;
        OAuthTokenSet(const OAuthTokenSet&) = default;
        OAuthTokenSet& operator=(const OAuthTokenSet&) = default;
        OAuthTokenSet(OAuthTokenSet&&) noexcept = default;
        OAuthTokenSet& operator=(OAuthTokenSet&&) noexcept = default;

        ~OAuthTokenSet()
        {
            clear();
        }

        void clear()
        {
            scrubBytes(accessToken);
            scrubBytes(refreshToken);
            scrubBytes(password);
            scrubBytes(clientSecret);
            tokenType.clear();
            scope.clear();
            expiresAtUtc = {};
        }

        bool isAccessTokenExpired(const QDateTime& nowUtc = QDateTime::currentDateTimeUtc(),
                                  int safetyWindowSecs = 60) const
        {
            if (accessToken.isEmpty()) {
                return true;
            }
            if (!expiresAtUtc.isValid()) {
                return false;
            }
            return nowUtc.secsTo(expiresAtUtc) <= safetyWindowSecs;
        }
    };

    // Non-secret per-vault sync profile persisted in %LOCALAPPDATA%/Qafl/cloud-sync.json.
    struct SyncProfile
    {
        QString profileId; // Stable UUID per vault-provider binding (also TokenStore key)
        QString vaultUuid;
        QString vaultDisplayName; // Friendly vault name (hides UUID cache filenames in UI)
        QString localFilePath;
        QString previousLocalPath; // Prior local path before storage-mode migration (for stale-link redirect)
        ProviderType provider = ProviderType::None;
        StorageMode storageMode = StorageMode::CloudAndLocal;
        QString displayProvider; // e.g., "OneDrive" for SyncedFolder or "Nextcloud" for WebDAV
        QString remotePath; // e.g., "/Qafl/Personal.kdbx" or "/Apps/Qafl/Personal.kdbx"
        QString remoteFileId; // Google Drive fileId / OneDrive itemId
        QString remoteUrl; // WebDAV base or full URL (or custom API base for testing)
        QString username; // WebDAV username (non-secret)
        QString customClientId; // Optional user-supplied OAuth desktop Client ID
        bool allowInsecureLanHttp = false; // Explicit opt-in for RFC1918 LAN WebDAV only
        QString lastSyncedRev; // Provider ETag / rev / headRevisionId
        QByteArray lastSyncedHash; // Hex SHA-256 of last synced ciphertext
        QDateTime lastSyncedAtUtc;
        bool enabled = false;

        QJsonObject toJson() const
        {
            QJsonObject obj;
            obj.insert(QStringLiteral("profileId"), profileId);
            obj.insert(QStringLiteral("vaultUuid"), vaultUuid);
            if (!vaultDisplayName.isEmpty()) {
                obj.insert(QStringLiteral("vaultDisplayName"), vaultDisplayName);
            }
            obj.insert(QStringLiteral("localFilePath"), localFilePath);
            if (!previousLocalPath.isEmpty()) {
                obj.insert(QStringLiteral("previousLocalPath"), previousLocalPath);
            }
            obj.insert(QStringLiteral("provider"), providerKey(provider));
            obj.insert(QStringLiteral("storageMode"), storageModeKey(storageMode));
            obj.insert(QStringLiteral("displayProvider"), displayProvider);
            obj.insert(QStringLiteral("remotePath"), remotePath);
            obj.insert(QStringLiteral("remoteFileId"), remoteFileId);
            obj.insert(QStringLiteral("remoteUrl"), remoteUrl);
            obj.insert(QStringLiteral("username"), username);
            obj.insert(QStringLiteral("customClientId"), customClientId);
            obj.insert(QStringLiteral("allowInsecureLanHttp"), allowInsecureLanHttp);
            obj.insert(QStringLiteral("lastSyncedRev"), lastSyncedRev);
            obj.insert(QStringLiteral("lastSyncedHash"), QString::fromLatin1(lastSyncedHash));
            if (lastSyncedAtUtc.isValid()) {
                obj.insert(QStringLiteral("lastSyncedAtUtc"), lastSyncedAtUtc.toString(Qt::ISODate));
            }
            obj.insert(QStringLiteral("enabled"), enabled);
            return obj;
        }

        static SyncProfile fromJson(const QJsonObject& obj)
        {
            SyncProfile p;
            p.profileId = obj.value(QStringLiteral("profileId")).toString();
            p.vaultUuid = obj.value(QStringLiteral("vaultUuid")).toString();
            p.vaultDisplayName = obj.value(QStringLiteral("vaultDisplayName")).toString();
            p.localFilePath = obj.value(QStringLiteral("localFilePath")).toString();
            p.previousLocalPath = obj.value(QStringLiteral("previousLocalPath")).toString();
            p.provider = providerFromKey(obj.value(QStringLiteral("provider")).toString());
            p.displayProvider = obj.value(QStringLiteral("displayProvider")).toString();
            p.remotePath = obj.value(QStringLiteral("remotePath")).toString();
            p.remoteFileId = obj.value(QStringLiteral("remoteFileId")).toString();
            p.remoteUrl = obj.value(QStringLiteral("remoteUrl")).toString();
            p.username = obj.value(QStringLiteral("username")).toString();
            p.customClientId = obj.value(QStringLiteral("customClientId")).toString();
            p.allowInsecureLanHttp = obj.value(QStringLiteral("allowInsecureLanHttp")).toBool(false);
            p.lastSyncedRev = obj.value(QStringLiteral("lastSyncedRev")).toString();
            p.lastSyncedHash = obj.value(QStringLiteral("lastSyncedHash")).toString().toLatin1();
            const QString ts = obj.value(QStringLiteral("lastSyncedAtUtc")).toString();
            if (!ts.isEmpty()) {
                p.lastSyncedAtUtc = QDateTime::fromString(ts, Qt::ISODate);
            }
            p.enabled = obj.value(QStringLiteral("enabled")).toBool(false);
            p.storageMode =
                storageModeFromKey(obj.value(QStringLiteral("storageMode")).toString(), p.enabled && p.provider != ProviderType::None);
            return p;
        }
    };

    struct RemoteFileMeta
    {
        bool exists = false;
        QString fileId;
        QString remotePath;
        QString etagOrRev;
        QByteArray contentHash;
        qint64 sizeBytes = 0;
        QDateTime modifiedAtUtc;
    };

    struct SyncResult
    {
        bool ok = false;
        bool conflict = false;
        bool authExpired = false;
        bool networkOffline = false;
        bool notFound = false;
        int httpStatus = 0;
        QString error;
        RemoteFileMeta meta;
        QByteArray data;
    };

    struct RemoteVaultInfo
    {
        QString fileId;
        QString fileName;
        QString remotePath;
        qint64 sizeBytes = 0;
        QDateTime modifiedAtUtc;
        QString etagOrRev;
    };

    struct ListVaultsResult
    {
        bool ok = false;
        bool authExpired = false;
        bool networkOffline = false;
        int httpStatus = 0;
        QString error;
        QList<RemoteVaultInfo> vaults;
    };

    using SyncCallback = std::function<void(const SyncResult&)>;
    using ListVaultsCallback = std::function<void(const ListVaultsResult&)>;
} // namespace Qafl::Cloud

Q_DECLARE_METATYPE(Qafl::Cloud::ProviderType)
Q_DECLARE_METATYPE(Qafl::Cloud::StorageMode)
Q_DECLARE_METATYPE(Qafl::Cloud::SyncState)
Q_DECLARE_METATYPE(Qafl::Cloud::OAuthTokenSet)

#endif // QAFL_CLOUDSYNCTYPES_H
