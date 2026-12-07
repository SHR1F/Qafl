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

#ifndef QAFL_CLOUD_ONEDRIVEPROVIDER_H
#define QAFL_CLOUD_ONEDRIVEPROVIDER_H

#include "ICloudProvider.h"
#include "OAuthLoopback.h"

#include <QPointer>

class QNetworkAccessManager;
class QNetworkRequest;

namespace Qafl::Cloud
{
    /**
     * Microsoft Graph v1.0 OneDrive zero-knowledge sync provider.
     * Targets `/me/drive/root:/Apps/Qafl/<file>` with `If-Match` optimistic concurrency
     * and automatic chunked upload sessions for vaults larger than 4 MiB.
     */
    class OneDriveProvider final : public ICloudProvider
    {
        Q_OBJECT

    public:
        explicit OneDriveProvider(QNetworkAccessManager* netMgr, QObject* parent = nullptr);
        ~OneDriveProvider() override = default;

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

        static OAuthEndpointConfig oauthConfig(const QString& customClientId = {},
                                               const QByteArray& customClientSecret = {});
        static QString effectiveClientId(const QString& customClientId = {});

    private:
        static constexpr qsizetype kSimpleUploadLimitBytes = 4 * 1024 * 1024;
        static constexpr qsizetype kUploadChunkSizeBytes = 320 * 1024 * 4; // 1.25 MiB (multiple of 320 KiB)

        static QUrl graphBase(const SyncProfile& profile);
        static QString normalizedItemPath(const SyncProfile& profile);
        static void applyBearerAuth(QNetworkRequest& req, const OAuthTokenSet& tokens);
        static RemoteFileMeta parseDriveItem(const QJsonObject& obj, const QString& fallbackPath);

        void uploadSimple(const SyncProfile& profile,
                          const OAuthTokenSet& tokens,
                          const QByteArray& ciphertext,
                          const QString& expectedRev,
                          SyncCallback cb);
        void uploadChunked(const SyncProfile& profile,
                           const OAuthTokenSet& tokens,
                           const QByteArray& ciphertext,
                           const QString& expectedRev,
                           SyncCallback cb);
        void sendNextChunk(const QUrl& uploadUrl,
                           const QByteArray& ciphertext,
                           qsizetype offset,
                           const QString& fallbackPath,
                           SyncCallback cb);

        QPointer<QNetworkAccessManager> m_netMgr;
    };
} // namespace Qafl::Cloud

#endif // QAFL_CLOUD_ONEDRIVEPROVIDER_H
