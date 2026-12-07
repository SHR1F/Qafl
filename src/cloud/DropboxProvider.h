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

#ifndef QAFL_CLOUD_DROPBOXPROVIDER_H
#define QAFL_CLOUD_DROPBOXPROVIDER_H

#include "ICloudProvider.h"
#include "OAuthLoopback.h"

#include <QPointer>

class QNetworkAccessManager;
class QNetworkRequest;

namespace Qafl::Cloud
{
    /**
     * Dropbox API v2 zero-knowledge sync provider.
     * Uses files/get_metadata, files/download, and files/upload with atomic
     * `mode: {".tag": "update", "update": "<rev>"}` optimistic concurrency.
     */
    class DropboxProvider final : public ICloudProvider
    {
        Q_OBJECT

    public:
        explicit DropboxProvider(QNetworkAccessManager* netMgr, QObject* parent = nullptr);
        ~DropboxProvider() override = default;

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
        void listFolder(const SyncProfile& profile,
                        const OAuthTokenSet& tokens,
                        const QString& folderPath,
                        bool recursive,
                        bool allowRootFallback,
                        ListVaultsCallback cb);
        static QUrl rpcBase(const SyncProfile& profile);
        static QUrl contentBase(const SyncProfile& profile);
        static QString normalizedDropboxPath(const SyncProfile& profile);
        static void applyBearerAuth(QNetworkRequest& req, const OAuthTokenSet& tokens);
        static RemoteFileMeta parseMetadataObject(const QJsonObject& obj, const QString& fallbackPath);

        QPointer<QNetworkAccessManager> m_netMgr;
    };
} // namespace Qafl::Cloud

#endif // QAFL_CLOUD_DROPBOXPROVIDER_H
