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

#ifndef QAFL_CLOUD_WEBDAVPROVIDER_H
#define QAFL_CLOUD_WEBDAVPROVIDER_H

#include "ICloudProvider.h"

#include <QPointer>

class QNetworkAccessManager;
class QNetworkRequest;

namespace Qafl::Cloud
{
    /**
     * Universal WebDAV / Nextcloud / OwnCloud zero-knowledge sync provider.
     * Supports PROPFIND (Depth: 0), GET, PUT (with If-Match optimistic concurrency), and MKCOL.
     * Enforces strict HTTPS unless allowInsecureLanHttp is explicitly enabled for an RFC1918 LAN host.
     */
    class WebDavProvider final : public ICloudProvider
    {
        Q_OBJECT

    public:
        explicit WebDavProvider(QNetworkAccessManager* netMgr, QObject* parent = nullptr);
        ~WebDavProvider() override = default;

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

        void ensureDirectory(const SyncProfile& profile, const OAuthTokenSet& tokens, SyncCallback cb);

    private:
        static QUrl buildFileUrl(const SyncProfile& profile);
        static QUrl buildParentCollectionUrl(const QUrl& fileUrl);
        static void applyAuthHeader(QNetworkRequest& req, const SyncProfile& profile, const OAuthTokenSet& tokens);
        static bool parsePropfindXml(const QByteArray& xml, RemoteFileMeta& metaOut);

        QPointer<QNetworkAccessManager> m_netMgr;
    };
} // namespace Qafl::Cloud

#endif // QAFL_CLOUD_WEBDAVPROVIDER_H
