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

#include "OneDriveProvider.h"

#include <QCryptographicHash>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>

#ifndef QAFL_ONEDRIVE_CLIENT_ID
#define QAFL_ONEDRIVE_CLIENT_ID ""
#endif

namespace Qafl::Cloud
{
    OneDriveProvider::OneDriveProvider(QNetworkAccessManager* netMgr, QObject* parent)
        : ICloudProvider(parent)
        , m_netMgr(netMgr)
    {
    }

    ProviderType OneDriveProvider::type() const
    {
        return ProviderType::OneDrive;
    }

    QString OneDriveProvider::providerName() const
    {
        return tr("OneDrive");
    }

    bool OneDriveProvider::requiresAuth() const
    {
        return true;
    }

    QString OneDriveProvider::effectiveClientId(const QString& customClientId)
    {
        if (!customClientId.trimmed().isEmpty()) {
            return customClientId.trimmed();
        }
        return QString::fromLatin1(QAFL_ONEDRIVE_CLIENT_ID);
    }

    OAuthEndpointConfig OneDriveProvider::oauthConfig(const QString& customClientId,
                                                      const QByteArray& customClientSecret)
    {
        OAuthEndpointConfig cfg;
        cfg.authorizeUrl = QUrl(QStringLiteral("https://login.microsoftonline.com/common/oauth2/v2.0/authorize"));
        cfg.tokenUrl = QUrl(QStringLiteral("https://login.microsoftonline.com/common/oauth2/v2.0/token"));
        cfg.clientId = effectiveClientId(customClientId);
        cfg.clientSecret = customClientSecret;
        cfg.scope = QStringLiteral("Files.ReadWrite offline_access");
        return cfg;
    }

    QUrl OneDriveProvider::graphBase(const SyncProfile& profile)
    {
        if (!profile.remoteUrl.trimmed().isEmpty()) {
            const QUrl custom(profile.remoteUrl.trimmed());
            if (isSafeHttpsEndpoint(custom, false, true)) {
                return custom;
            }
        }
        return QUrl(QStringLiteral("https://graph.microsoft.com"));
    }

    QString OneDriveProvider::normalizedItemPath(const SyncProfile& profile)
    {
        QString rel = profile.remotePath.trimmed();
        if (rel.isEmpty()) {
            const QString fileName = !profile.localFilePath.isEmpty()
                                         ? QFileInfo(profile.localFilePath).fileName()
                                         : QStringLiteral("Vault.kdbx");
            rel = QStringLiteral("Apps/Qafl/") + fileName;
        }
        while (rel.startsWith(QLatin1Char('/'))) {
            rel.remove(0, 1);
        }
        return rel;
    }

    void OneDriveProvider::applyBearerAuth(QNetworkRequest& req, const OAuthTokenSet& tokens)
    {
        if (!tokens.accessToken.isEmpty()) {
            QByteArray header = QByteArrayLiteral("Bearer ") + tokens.accessToken;
            req.setRawHeader(QByteArrayLiteral("Authorization"), header);
            scrubBytes(header);
        }
    }

    RemoteFileMeta OneDriveProvider::parseDriveItem(const QJsonObject& obj, const QString& fallbackPath)
    {
        RemoteFileMeta meta;
        meta.fileId = obj.value(QStringLiteral("id")).toString();
        meta.etagOrRev = obj.value(QStringLiteral("eTag")).toString();
        if (meta.etagOrRev.isEmpty()) {
            meta.etagOrRev = obj.value(QStringLiteral("@odata.etag")).toString();
        }
        if (meta.etagOrRev.isEmpty()) {
            meta.etagOrRev = obj.value(QStringLiteral("cTag")).toString();
        }
        meta.exists = !meta.fileId.isEmpty() || !meta.etagOrRev.isEmpty();
        meta.remotePath = fallbackPath;
        meta.sizeBytes = obj.value(QStringLiteral("size")).toInteger(0);
        const QJsonObject hashes =
            obj.value(QStringLiteral("file")).toObject().value(QStringLiteral("hashes")).toObject();
        const QString sha256 = hashes.value(QStringLiteral("sha256Hash")).toString();
        meta.contentHash = !sha256.isEmpty() ? sha256.toLower().toLatin1()
                                             : hashes.value(QStringLiteral("quickXorHash")).toString().toLatin1();
        const QString mod = obj.value(QStringLiteral("lastModifiedDateTime")).toString();
        if (!mod.isEmpty()) {
            meta.modifiedAtUtc = QDateTime::fromString(mod, Qt::ISODate).toUTC();
        }
        return meta;
    }

    void OneDriveProvider::testConnection(const SyncProfile& profile, const OAuthTokenSet& tokens, SyncCallback cb)
    {
        if (!m_netMgr) {
            if (cb) {
                SyncResult res;
                res.error = tr("Network manager is unavailable.");
                cb(res);
            }
            return;
        }
        QUrl url = graphBase(profile);
        url.setPath(QStringLiteral("/v1.0/me/drive"));

        QNetworkRequest req(url);
        req.setTransferTimeout(20000);
        applyBearerAuth(req, tokens);

        QNetworkReply* reply = m_netMgr->get(req);
        connect(reply, &QNetworkReply::finished, this, [reply, cb = std::move(cb)]() {
            reply->deleteLater();
            SyncResult res;
            res.httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            if (res.httpStatus == 401) {
                res.authExpired = true;
                res.error = tr("OneDrive authorization expired. Please sign in again.");
            } else if (reply->error() == QNetworkReply::NoError && res.httpStatus >= 200 && res.httpStatus < 300) {
                res.ok = true;
            } else {
                res.networkOffline = isNetworkOfflineError(reply->error());
                res.error = tr("OneDrive connection check failed (HTTP %1): %2")
                                .arg(res.httpStatus)
                                .arg(reply->errorString());
            }
            if (cb) {
                cb(res);
            }
        });
    }

    void OneDriveProvider::fetchMetadata(const SyncProfile& profile, const OAuthTokenSet& tokens, SyncCallback cb)
    {
        if (!m_netMgr) {
            if (cb) {
                SyncResult res;
                res.error = tr("Network manager is unavailable.");
                cb(res);
            }
            return;
        }
        const QString itemPath = normalizedItemPath(profile);
        QUrl url = graphBase(profile);
        url.setPath(QStringLiteral("/v1.0/me/drive/root:/%1").arg(itemPath));

        QNetworkRequest req(url);
        req.setTransferTimeout(25000);
        applyBearerAuth(req, tokens);

        QNetworkReply* reply = m_netMgr->get(req);
        connect(reply, &QNetworkReply::finished, this, [reply, itemPath, cb = std::move(cb)]() {
            reply->deleteLater();
            SyncResult res;
            res.httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const QByteArray body = reply->readAll();
            if (res.httpStatus == 404) {
                res.ok = true;
                res.notFound = true;
                res.meta.remotePath = itemPath;
            } else if (res.httpStatus == 401) {
                res.authExpired = true;
                res.error = tr("OneDrive authorization expired.");
            } else if (reply->error() == QNetworkReply::NoError && res.httpStatus >= 200 && res.httpStatus < 300) {
                res.ok = true;
                res.meta = parseDriveItem(QJsonDocument::fromJson(body).object(), itemPath);
            } else {
                res.networkOffline = isNetworkOfflineError(reply->error());
                res.error = tr("OneDrive metadata check failed (HTTP %1): %2")
                                .arg(res.httpStatus)
                                .arg(reply->errorString());
            }
            if (cb) {
                cb(res);
            }
        });
    }

    void OneDriveProvider::downloadFile(const SyncProfile& profile, const OAuthTokenSet& tokens, SyncCallback cb)
    {
        if (!m_netMgr) {
            if (cb) {
                SyncResult res;
                res.error = tr("Network manager is unavailable.");
                cb(res);
            }
            return;
        }
        const QString itemPath = normalizedItemPath(profile);
        QUrl url = graphBase(profile);
        url.setPath(QStringLiteral("/v1.0/me/drive/root:/%1:/content").arg(itemPath));

        QNetworkRequest req(url);
        req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
        req.setTransferTimeout(60000);
        applyBearerAuth(req, tokens);

        QNetworkReply* reply = m_netMgr->get(req);
        connect(reply, &QNetworkReply::finished, this, [reply, itemPath, cb = std::move(cb)]() {
            reply->deleteLater();
            SyncResult res;
            res.httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            if (res.httpStatus == 404) {
                res.notFound = true;
                res.error = tr("Vault file not found on OneDrive.");
            } else if (res.httpStatus == 401) {
                res.authExpired = true;
                res.error = tr("OneDrive authorization expired.");
            } else if (reply->error() == QNetworkReply::NoError && res.httpStatus >= 200 && res.httpStatus < 300) {
                res.ok = true;
                res.data = reply->readAll();
                res.meta.exists = true;
                res.meta.remotePath = itemPath;
                res.meta.sizeBytes = res.data.size();
                res.meta.contentHash = QCryptographicHash::hash(res.data, QCryptographicHash::Sha256).toHex();
                res.meta.etagOrRev = QString::fromLatin1(reply->rawHeader("ETag")).trimmed();
            } else {
                res.networkOffline = isNetworkOfflineError(reply->error());
                res.error = tr("OneDrive download failed (HTTP %1): %2").arg(res.httpStatus).arg(reply->errorString());
            }
            if (cb) {
                cb(res);
            }
        });
    }

    void OneDriveProvider::uploadSimple(const SyncProfile& profile,
                                        const OAuthTokenSet& tokens,
                                        const QByteArray& ciphertext,
                                        const QString& expectedRev,
                                        SyncCallback cb)
    {
        const QString itemPath = normalizedItemPath(profile);
        QUrl url = graphBase(profile);
        url.setPath(QStringLiteral("/v1.0/me/drive/root:/%1:/content").arg(itemPath));

        QNetworkRequest req(url);
        req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/octet-stream"));
        req.setTransferTimeout(60000);
        applyBearerAuth(req, tokens);
        if (!expectedRev.trimmed().isEmpty()) {
            req.setRawHeader(QByteArrayLiteral("If-Match"), expectedRev.trimmed().toUtf8());
        }

        const QByteArray sha = QCryptographicHash::hash(ciphertext, QCryptographicHash::Sha256).toHex();
        QNetworkReply* reply = m_netMgr->put(req, ciphertext);
        connect(reply, &QNetworkReply::finished, this, [reply, itemPath, sha, cb = std::move(cb)]() {
            reply->deleteLater();
            SyncResult res;
            res.httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const QByteArray body = reply->readAll();
            if (res.httpStatus == 412 || res.httpStatus == 409) {
                res.conflict = true;
                res.error = tr("OneDrive vault changed on another device.");
            } else if (res.httpStatus == 401) {
                res.authExpired = true;
                res.error = tr("OneDrive authorization expired.");
            } else if (reply->error() == QNetworkReply::NoError && res.httpStatus >= 200 && res.httpStatus < 300) {
                res.ok = true;
                res.meta = parseDriveItem(QJsonDocument::fromJson(body).object(), itemPath);
                if (res.meta.contentHash.isEmpty()) {
                    res.meta.contentHash = sha;
                }
            } else {
                res.networkOffline = isNetworkOfflineError(reply->error());
                res.error = tr("OneDrive upload failed (HTTP %1): %2").arg(res.httpStatus).arg(reply->errorString());
            }
            if (cb) {
                cb(res);
            }
        });
    }

    void OneDriveProvider::uploadChunked(const SyncProfile& profile,
                                         const OAuthTokenSet& tokens,
                                         const QByteArray& ciphertext,
                                         const QString& expectedRev,
                                         SyncCallback cb)
    {
        const QString itemPath = normalizedItemPath(profile);
        QUrl url = graphBase(profile);
        url.setPath(QStringLiteral("/v1.0/me/drive/root:/%1:/createUploadSession").arg(itemPath));

        QNetworkRequest req(url);
        req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
        req.setTransferTimeout(25000);
        applyBearerAuth(req, tokens);
        if (!expectedRev.trimmed().isEmpty()) {
            req.setRawHeader(QByteArrayLiteral("If-Match"), expectedRev.trimmed().toUtf8());
        }

        const QJsonObject sessionReq{
            {QStringLiteral("item"),
             QJsonObject{{QStringLiteral("@microsoft.graph.conflictBehavior"), QStringLiteral("replace")}}},
        };
        QNetworkReply* reply = m_netMgr->post(req, QJsonDocument(sessionReq).toJson(QJsonDocument::Compact));
        connect(reply, &QNetworkReply::finished, this, [this, reply, ciphertext, itemPath, cb = std::move(cb)]() {
            reply->deleteLater();
            SyncResult res;
            res.httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const QByteArray body = reply->readAll();
            if (res.httpStatus == 412 || res.httpStatus == 409) {
                res.conflict = true;
                res.error = tr("OneDrive vault changed on another device.");
                if (cb) {
                    cb(res);
                }
                return;
            }
            if (res.httpStatus == 401) {
                res.authExpired = true;
                res.error = tr("OneDrive authorization expired.");
                if (cb) {
                    cb(res);
                }
                return;
            }
            const QUrl uploadUrl(QJsonDocument::fromJson(body).object().value(QStringLiteral("uploadUrl")).toString());
            if (!isSafeHttpsEndpoint(uploadUrl, false, true)) {
                res.error = tr("OneDrive did not return a valid upload session URL.");
                if (cb) {
                    cb(res);
                }
                return;
            }
            sendNextChunk(uploadUrl, ciphertext, 0, itemPath, cb);
        });
    }

    void OneDriveProvider::sendNextChunk(const QUrl& uploadUrl,
                                         const QByteArray& ciphertext,
                                         qsizetype offset,
                                         const QString& fallbackPath,
                                         SyncCallback cb)
    {
        const qsizetype total = ciphertext.size();
        const qsizetype len = qMin(kUploadChunkSizeBytes, total - offset);
        const qsizetype end = offset + len - 1;
        const QByteArray chunk = ciphertext.mid(offset, len);

        QNetworkRequest req(uploadUrl);
        req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/octet-stream"));
        req.setRawHeader(QByteArrayLiteral("Content-Range"),
                         QStringLiteral("bytes %1-%2/%3").arg(offset).arg(end).arg(total).toLatin1());
        req.setTransferTimeout(60000);

        QNetworkReply* reply = m_netMgr->put(req, chunk);
        connect(reply,
                &QNetworkReply::finished,
                this,
                [this, reply, uploadUrl, ciphertext, offset, len, total, fallbackPath, cb = std::move(cb)]() {
                    reply->deleteLater();
                    SyncResult res;
                    res.httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                    const QByteArray body = reply->readAll();
                    if (res.httpStatus == 412 || res.httpStatus == 409) {
                        res.conflict = true;
                        res.error = tr("OneDrive upload conflict during chunked transfer.");
                        if (cb) {
                            cb(res);
                        }
                        return;
                    }
                    if (reply->error() != QNetworkReply::NoError || res.httpStatus < 200 || res.httpStatus >= 300) {
                        res.authExpired = (res.httpStatus == 401);
                        res.networkOffline = isNetworkOfflineError(reply->error());
                        res.error = tr("OneDrive chunk upload failed (HTTP %1): %2")
                                        .arg(res.httpStatus)
                                        .arg(reply->errorString());
                        if (cb) {
                            cb(res);
                        }
                        return;
                    }
                    const qsizetype nextOffset = offset + len;
                    if (nextOffset < total) {
                        sendNextChunk(uploadUrl, ciphertext, nextOffset, fallbackPath, cb);
                        return;
                    }
                    res.ok = true;
                    res.meta = parseDriveItem(QJsonDocument::fromJson(body).object(), fallbackPath);
                    if (res.meta.contentHash.isEmpty()) {
                        res.meta.contentHash = QCryptographicHash::hash(ciphertext, QCryptographicHash::Sha256).toHex();
                    }
                    if (cb) {
                        cb(res);
                    }
                });
    }

    void OneDriveProvider::uploadFile(const SyncProfile& profile,
                                      const OAuthTokenSet& tokens,
                                      const QByteArray& ciphertext,
                                      const QString& expectedRev,
                                      SyncCallback cb)
    {
        if (!m_netMgr) {
            if (cb) {
                SyncResult res;
                res.error = tr("Network manager is unavailable.");
                cb(res);
            }
            return;
        }
        if (ciphertext.size() > kSimpleUploadLimitBytes) {
            uploadChunked(profile, tokens, ciphertext, expectedRev, std::move(cb));
        } else {
            uploadSimple(profile, tokens, ciphertext, expectedRev, std::move(cb));
        }
    }
} // namespace Qafl::Cloud
