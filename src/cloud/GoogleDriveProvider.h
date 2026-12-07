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

#ifndef QAFL_CLOUD_GOOGLEDRIVEPROVIDER_H
#define QAFL_CLOUD_GOOGLEDRIVEPROVIDER_H

#include "ICloudProvider.h"
#include "OAuthLoopback.h"

#include <QPointer>

class QNetworkAccessManager;
class QNetworkRequest;

namespace Qafl::Cloud
{
    /**
     * Google Drive v3 REST API zero-knowledge sync provider.
     * Uses the visible `drive.file` scope and a `Qafl/` folder so mobile apps
     * (KeePassDX on Android, Strongbox on iOS) can open the exact same .kdbx vault.
     */
    class GoogleDriveProvider final : public ICloudProvider
    {
        Q_OBJECT

    public:
        explicit GoogleDriveProvider(QNetworkAccessManager* netMgr, QObject* parent = nullptr);
        ~GoogleDriveProvider() override = default;

        ProviderType type() const override;
        QString providerName() const override;
        bool requiresAuth() const override;

        void testConnection(const SyncProfile& profile, const OAuthTokenSet& tokens, SyncCallback cb) override;
        void fetchMetadata(const SyncProfile& profile, const OAuthTokenSet& tokens, SyncCallback cb) override;
        void downloadFile(const SyncProfile& profile, const OAuthTokenSet& tokens, SyncCallback cb) override;
        void uploadFile(const SyncProfile& profile,
                        const OAuthTokenSet& tokens,
                        const QByteArray& ciphertext,
                        const QString& expectedRev,
                        SyncCallback cb) override;
        void listVaults(const SyncProfile& profile, const OAuthTokenSet& tokens, ListVaultsCallback cb) override;

        static OAuthEndpointConfig oauthConfig(const QString& customClientId = {},
                                               const QByteArray& customClientSecret = {});
        static QString effectiveClientId(const QString& customClientId = {});

    private:
        static QUrl apiBase(const SyncProfile& profile);
        static QUrl uploadBase(const SyncProfile& profile);
        static QString targetFileName(const SyncProfile& profile);
        static void applyBearerAuth(QNetworkRequest& req, const OAuthTokenSet& tokens);
        static RemoteFileMeta parseFileObject(const QJsonObject& obj, const QString& fallbackPath);

        void resolveFileId(const SyncProfile& profile,
                           const OAuthTokenSet& tokens,
                           std::function<void(const SyncResult&)> cb);
        void ensureQaflFolder(const SyncProfile& profile,
                              const OAuthTokenSet& tokens,
                              std::function<void(bool ok, const QString& folderId, const SyncResult& errRes)> cb);
        void uploadMultipartNew(const SyncProfile& profile,
                                const OAuthTokenSet& tokens,
                                const QString& folderId,
                                const QByteArray& ciphertext,
                                SyncCallback cb);
        void uploadUpdateExisting(const SyncProfile& profile,
                                  const OAuthTokenSet& tokens,
                                  const QString& fileId,
                                  const QByteArray& ciphertext,
                                  const QString& expectedRev,
                                  SyncCallback cb);

        QPointer<QNetworkAccessManager> m_netMgr;
    };
} // namespace Qafl::Cloud

#endif // QAFL_CLOUD_GOOGLEDRIVEPROVIDER_H
