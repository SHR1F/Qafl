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

#ifndef QAFL_CLOUD_ICLOUDPROVIDER_H
#define QAFL_CLOUD_ICLOUDPROVIDER_H

#include "CloudSyncTypes.h"

#include <QHostAddress>
#include <QNetworkReply>
#include <QObject>
#include <QUrl>

namespace Qafl::Cloud
{
    inline bool isRfc1918OrLoopbackHost(const QString& host)
    {
        const QString lower = host.trimmed().toLower();
        if (lower == QLatin1String("localhost") || lower.endsWith(QLatin1String(".local"))
            || lower.endsWith(QLatin1String(".lan"))) {
            return true;
        }
        QHostAddress addr;
        if (!addr.setAddress(lower)) {
            return false;
        }
        if (addr.isLoopback()) {
            return true;
        }
        bool ok = false;
        const quint32 ipv4 = addr.toIPv4Address(&ok);
        if (ok) {
            const quint8 a = static_cast<quint8>((ipv4 >> 24) & 0xFFU);
            const quint8 b = static_cast<quint8>((ipv4 >> 16) & 0xFFU);
            if (a == 10 || (a == 172 && b >= 16 && b <= 31) || (a == 192 && b == 168)) {
                return true;
            }
        }
        return false;
    }

    /**
     * Enforces strict HTTPS for all remote endpoints.
     * Plain HTTP is rejected unless:
     * - allowLoopbackTest is true AND host is strictly loopback (127.0.0.1 / ::1 / localhost), OR
     * - allowRfc1918Http is explicitly opted-in by the user AND host is RFC1918/LAN.
     */
    inline bool isSafeHttpsEndpoint(const QUrl& url, bool allowRfc1918Http, bool allowLoopbackTest = false)
    {
        if (!url.isValid() || url.host().isEmpty()) {
            return false;
        }
        const QString scheme = url.scheme().toLower();
        if (scheme == QLatin1String("https")) {
            return true;
        }
        if (scheme == QLatin1String("http")) {
            QHostAddress addr;
            if (allowLoopbackTest
                && (url.host().compare(QLatin1String("localhost"), Qt::CaseInsensitive) == 0
                    || (addr.setAddress(url.host()) && addr.isLoopback()))) {
                return true;
            }
            if (allowRfc1918Http && isRfc1918OrLoopbackHost(url.host())) {
                return true;
            }
        }
        return false;
    }

    inline bool isNetworkOfflineError(QNetworkReply::NetworkError err)
    {
        switch (err) {
        case QNetworkReply::HostNotFoundError:
        case QNetworkReply::ConnectionRefusedError:
        case QNetworkReply::TimeoutError:
        case QNetworkReply::TemporaryNetworkFailureError:
        case QNetworkReply::NetworkSessionFailedError:
        case QNetworkReply::UnknownNetworkError:
            return true;
        default:
            return false;
        }
    }

    /**
     * Async zero-knowledge cloud storage provider interface.
     * Providers only transport already-encrypted KDBX ciphertext blobs.
     * Never call reply->ignoreSslErrors(); never log Authorization headers or tokens.
     */
    class ICloudProvider : public QObject
    {
        Q_OBJECT

    public:
        explicit ICloudProvider(QObject* parent = nullptr)
            : QObject(parent)
        {
        }
        ~ICloudProvider() override = default;

        virtual ProviderType type() const = 0;
        virtual QString providerName() const = 0;
        virtual bool requiresAuth() const = 0;

        virtual void testConnection(const SyncProfile& profile, const OAuthTokenSet& tokens, SyncCallback cb) = 0;
        virtual void fetchMetadata(const SyncProfile& profile, const OAuthTokenSet& tokens, SyncCallback cb) = 0;
        virtual void downloadFile(const SyncProfile& profile, const OAuthTokenSet& tokens, SyncCallback cb) = 0;
        virtual void uploadFile(const SyncProfile& profile,
                                const OAuthTokenSet& tokens,
                                const QByteArray& ciphertext,
                                const QString& expectedRev,
                                SyncCallback cb) = 0;
        virtual void listVaults(const SyncProfile& profile, const OAuthTokenSet& tokens, ListVaultsCallback cb)
        {
            Q_UNUSED(profile);
            Q_UNUSED(tokens);
            if (cb) {
                ListVaultsResult res;
                res.error = tr("Listing remote vaults is not supported by this provider.");
                cb(res);
            }
        }
    };
} // namespace Qafl::Cloud

#endif // QAFL_CLOUD_ICLOUDPROVIDER_H
