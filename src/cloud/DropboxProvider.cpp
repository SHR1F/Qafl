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

#include "DropboxProvider.h"

#include <QCryptographicHash>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>

#include <algorithm>

#ifndef QAFL_DROPBOX_CLIENT_ID
#define QAFL_DROPBOX_CLIENT_ID ""
#endif

namespace Qafl::Cloud
{
    namespace
    {
        // Dropbox reads the Dropbox-API-Arg header as ASCII only: 0x7F and everything beyond ASCII has to
        // be a backslash-uXXXX escape, or a vault with an Arabic name is refused.
        QByteArray asciiHeaderJson(const QJsonObject& arg)
        {
            const QString json = QString::fromUtf8(QJsonDocument(arg).toJson(QJsonDocument::Compact));
            QByteArray out;
            out.reserve(json.size());
            for (const QChar ch : json) {
                const ushort unit = ch.unicode();
                if (unit < 0x7F) {
                    out.append(static_cast<char>(unit));
                } else {
                    out.append("\\u").append(QByteArray::number(unit, 16).rightJustified(4, '0'));
                }
            }
            return out;
        }
    } // namespace

    DropboxProvider::DropboxProvider(QNetworkAccessManager* netMgr, QObject* parent)
        : ICloudProvider(parent)
        , m_netMgr(netMgr)
    {
    }

    ProviderType DropboxProvider::type() const
    {
        return ProviderType::Dropbox;
    }

    QString DropboxProvider::providerName() const
    {
        return tr("Dropbox");
    }

    bool DropboxProvider::requiresAuth() const
    {
        return true;
    }

    QString DropboxProvider::effectiveClientId(const QString& customClientId)
    {
        if (!customClientId.trimmed().isEmpty()) {
            return customClientId.trimmed();
        }
        return QString::fromLatin1(QAFL_DROPBOX_CLIENT_ID);
    }

    OAuthEndpointConfig DropboxProvider::oauthConfig(const QString& customClientId,
                                                     const QByteArray& customClientSecret)
    {
        OAuthEndpointConfig cfg;
        cfg.authorizeUrl = QUrl(QStringLiteral("https://www.dropbox.com/oauth2/authorize"));
        cfg.tokenUrl = QUrl(QStringLiteral("https://api.dropboxapi.com/oauth2/token"));
        cfg.clientId = effectiveClientId(customClientId);
        cfg.clientSecret = customClientSecret;
        cfg.scope = QStringLiteral("files.metadata.read files.content.read files.content.write");
        cfg.extraAuthorizeParams = QStringLiteral("token_access_type=offline");
        cfg.preferredLoopbackPort = 53682;
        return cfg;
    }

    QUrl DropboxProvider::rpcBase(const SyncProfile& profile)
    {
        if (!profile.remoteUrl.trimmed().isEmpty()) {
            const QUrl custom(profile.remoteUrl.trimmed());
            if (isSafeHttpsEndpoint(custom, false, true)) {
                return custom;
            }
        }
        return QUrl(QStringLiteral("https://api.dropboxapi.com"));
    }

    QUrl DropboxProvider::contentBase(const SyncProfile& profile)
    {
        if (!profile.remoteUrl.trimmed().isEmpty()) {
            const QUrl custom(profile.remoteUrl.trimmed());
            if (isSafeHttpsEndpoint(custom, false, true)) {
                return custom;
            }
        }
        return QUrl(QStringLiteral("https://content.dropboxapi.com"));
    }

    QString DropboxProvider::normalizedDropboxPath(const SyncProfile& profile)
    {
        QString p = profile.remotePath.trimmed();
        if (p.isEmpty()) {
            const QString fileName = !profile.localFilePath.isEmpty()
                                         ? QFileInfo(profile.localFilePath).fileName()
                                         : QStringLiteral("Vault.kdbx");
            p = QStringLiteral("/Qafl/") + fileName;
        }
        if (!p.startsWith(QLatin1Char('/'))) {
            p.prepend(QLatin1Char('/'));
        }
        return p;
    }

    void DropboxProvider::applyBearerAuth(QNetworkRequest& req, const OAuthTokenSet& tokens)
    {
        if (!tokens.accessToken.isEmpty()) {
            QByteArray header = QByteArrayLiteral("Bearer ") + tokens.accessToken;
            req.setRawHeader(QByteArrayLiteral("Authorization"), header);
            scrubBytes(header);
        }
    }

    RemoteFileMeta DropboxProvider::parseMetadataObject(const QJsonObject& obj, const QString& fallbackPath)
    {
        RemoteFileMeta meta;
        meta.fileId = obj.value(QStringLiteral("id")).toString();
        meta.etagOrRev = obj.value(QStringLiteral("rev")).toString();
        meta.exists = !meta.etagOrRev.isEmpty() || !meta.fileId.isEmpty();
        meta.remotePath = obj.value(QStringLiteral("path_display")).toString(fallbackPath);
        meta.contentHash = obj.value(QStringLiteral("content_hash")).toString().toLatin1();
        meta.sizeBytes = obj.value(QStringLiteral("size")).toInteger(0);
        const QString mod = obj.value(QStringLiteral("server_modified")).toString();
        if (!mod.isEmpty()) {
            meta.modifiedAtUtc = QDateTime::fromString(mod, Qt::ISODate).toUTC();
        }
        return meta;
    }

    void DropboxProvider::testConnection(const SyncProfile& profile, const OAuthTokenSet& tokens, SyncCallback cb)
    {
        if (!m_netMgr) {
            if (cb) {
                SyncResult res;
                res.error = tr("Network manager is unavailable.");
                cb(res);
            }
            return;
        }
        QUrl url = rpcBase(profile);
        url.setPath(QStringLiteral("/2/users/get_current_account"));

        QNetworkRequest req(url);
        req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
        req.setTransferTimeout(20000);
        applyBearerAuth(req, tokens);

        QNetworkReply* reply = m_netMgr->post(req, QByteArrayLiteral("null"));
        connect(reply, &QNetworkReply::finished, this, [reply, cb = std::move(cb)]() {
            reply->deleteLater();
            SyncResult res;
            res.httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            if (res.httpStatus == 401) {
                res.authExpired = true;
                res.error = tr("Dropbox authorization expired. Please sign in again.");
            } else if (reply->error() == QNetworkReply::NoError && res.httpStatus >= 200 && res.httpStatus < 300) {
                res.ok = true;
            } else {
                res.networkOffline = isNetworkOfflineError(reply->error());
                res.error = tr("Dropbox connection check failed (HTTP %1): %2")
                                .arg(res.httpStatus)
                                .arg(reply->errorString());
            }
            if (cb) {
                cb(res);
            }
        });
    }

    void DropboxProvider::fetchMetadata(const SyncProfile& profile, const OAuthTokenSet& tokens, SyncCallback cb)
    {
        if (!m_netMgr) {
            if (cb) {
                SyncResult res;
                res.error = tr("Network manager is unavailable.");
                cb(res);
            }
            return;
        }
        const QString remotePath = normalizedDropboxPath(profile);
        QUrl url = rpcBase(profile);
        url.setPath(QStringLiteral("/2/files/get_metadata"));

        QNetworkRequest req(url);
        req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
        req.setTransferTimeout(25000);
        applyBearerAuth(req, tokens);

        const QJsonObject payload{{QStringLiteral("path"), remotePath}};
        QNetworkReply* reply = m_netMgr->post(req, QJsonDocument(payload).toJson(QJsonDocument::Compact));
        connect(reply, &QNetworkReply::finished, this, [reply, remotePath, cb = std::move(cb)]() {
            reply->deleteLater();
            SyncResult res;
            res.httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const QByteArray body = reply->readAll();
            if (res.httpStatus == 401) {
                res.authExpired = true;
                res.error = tr("Dropbox authorization expired.");
            } else if (res.httpStatus == 409 && body.contains("not_found")) {
                res.ok = true;
                res.notFound = true;
                res.meta.remotePath = remotePath;
            } else if (reply->error() == QNetworkReply::NoError && res.httpStatus >= 200 && res.httpStatus < 300) {
                res.ok = true;
                res.meta = parseMetadataObject(QJsonDocument::fromJson(body).object(), remotePath);
            } else {
                res.networkOffline = isNetworkOfflineError(reply->error());
                res.error = tr("Dropbox metadata check failed (HTTP %1): %2")
                                .arg(res.httpStatus)
                                .arg(reply->errorString());
            }
            if (cb) {
                cb(res);
            }
        });
    }

    void DropboxProvider::downloadFile(const SyncProfile& profile, const OAuthTokenSet& tokens, SyncCallback cb)
    {
        if (!m_netMgr) {
            if (cb) {
                SyncResult res;
                res.error = tr("Network manager is unavailable.");
                cb(res);
            }
            return;
        }
        const QString remotePath = normalizedDropboxPath(profile);
        QUrl url = contentBase(profile);
        url.setPath(QStringLiteral("/2/files/download"));

        QNetworkRequest req(url);
        req.setRawHeader(QByteArrayLiteral("Dropbox-API-Arg"),
                         asciiHeaderJson(QJsonObject{{QStringLiteral("path"), remotePath}}));
        req.setTransferTimeout(60000);
        applyBearerAuth(req, tokens);

        QNetworkReply* reply = m_netMgr->post(req, QByteArray());
        connect(reply, &QNetworkReply::finished, this, [reply, remotePath, cb = std::move(cb)]() {
            reply->deleteLater();
            SyncResult res;
            res.httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const QByteArray body = reply->readAll();
            if (res.httpStatus == 401) {
                res.authExpired = true;
                res.error = tr("Dropbox authorization expired.");
            } else if (res.httpStatus == 409 && body.contains("not_found")) {
                res.notFound = true;
                res.error = tr("Vault file not found on Dropbox.");
            } else if (reply->error() == QNetworkReply::NoError && res.httpStatus >= 200 && res.httpStatus < 300) {
                res.ok = true;
                res.data = body;
                const QByteArray apiResult = reply->rawHeader("Dropbox-API-Result");
                if (!apiResult.isEmpty()) {
                    res.meta = parseMetadataObject(QJsonDocument::fromJson(apiResult).object(), remotePath);
                } else {
                    res.meta.exists = true;
                    res.meta.remotePath = remotePath;
                }
                res.meta.sizeBytes = res.data.size();
                if (res.meta.contentHash.isEmpty()) {
                    res.meta.contentHash = QCryptographicHash::hash(res.data, QCryptographicHash::Sha256).toHex();
                }
            } else {
                res.networkOffline = isNetworkOfflineError(reply->error());
                res.error = tr("Dropbox download failed (HTTP %1): %2").arg(res.httpStatus).arg(reply->errorString());
            }
            if (cb) {
                cb(res);
            }
        });
    }

    void DropboxProvider::uploadFile(const SyncProfile& profile,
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
        const QString remotePath = normalizedDropboxPath(profile);
        QUrl url = contentBase(profile);
        url.setPath(QStringLiteral("/2/files/upload"));

        QJsonObject arg{
            {QStringLiteral("path"), remotePath},
            {QStringLiteral("autorename"), false},
            {QStringLiteral("mute"), true},
            {QStringLiteral("strict_conflict"), true},
        };
        if (!expectedRev.trimmed().isEmpty()) {
            arg.insert(QStringLiteral("mode"),
                       QJsonObject{{QStringLiteral(".tag"), QStringLiteral("update")},
                                   {QStringLiteral("update"), expectedRev.trimmed()}});
        } else {
            arg.insert(QStringLiteral("mode"), QStringLiteral("add"));
        }

        QNetworkRequest req(url);
        req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/octet-stream"));
        req.setRawHeader(QByteArrayLiteral("Dropbox-API-Arg"), asciiHeaderJson(arg));
        req.setTransferTimeout(60000);
        applyBearerAuth(req, tokens);

        QNetworkReply* reply = m_netMgr->post(req, ciphertext);
        connect(reply, &QNetworkReply::finished, this, [reply, remotePath, cb = std::move(cb)]() {
            reply->deleteLater();
            SyncResult res;
            res.httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const QByteArray body = reply->readAll();
            if (res.httpStatus == 401) {
                res.authExpired = true;
                res.error = tr("Dropbox authorization expired.");
            } else if (res.httpStatus == 409 && body.contains("conflict")) {
                res.conflict = true;
                res.error = tr("Dropbox vault revision changed on another device.");
            } else if (reply->error() == QNetworkReply::NoError && res.httpStatus >= 200 && res.httpStatus < 300) {
                res.ok = true;
                res.meta = parseMetadataObject(QJsonDocument::fromJson(body).object(), remotePath);
            } else {
                res.networkOffline = isNetworkOfflineError(reply->error());
                res.error = tr("Dropbox upload failed (HTTP %1): %2").arg(res.httpStatus).arg(reply->errorString());
            }
            if (cb) {
                cb(res);
            }
        });
    }

    void DropboxProvider::listVaults(const SyncProfile& profile, const OAuthTokenSet& tokens, ListVaultsCallback cb)
    {
        listFolder(profile, tokens, QStringLiteral("/Qafl"), false, true, std::move(cb));
    }

    void DropboxProvider::listFolder(const SyncProfile& profile,
                                     const OAuthTokenSet& tokens,
                                     const QString& folderPath,
                                     bool recursive,
                                     bool allowRootFallback,
                                     ListVaultsCallback cb)
    {
        if (!m_netMgr) {
            if (cb) {
                ListVaultsResult res;
                res.error = tr("Network manager is unavailable.");
                cb(res);
            }
            return;
        }

        QUrl url = rpcBase(profile);
        url.setPath(QStringLiteral("/2/files/list_folder"));

        QNetworkRequest req(url);
        req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
        req.setTransferTimeout(25000);
        applyBearerAuth(req, tokens);

        const QJsonObject payload{
            {QStringLiteral("path"), folderPath},
            {QStringLiteral("recursive"), recursive},
            {QStringLiteral("include_deleted"), false},
        };
        QNetworkReply* reply = m_netMgr->post(req, QJsonDocument(payload).toJson(QJsonDocument::Compact));
        connect(reply,
                &QNetworkReply::finished,
                this,
                [this, reply, profile, tokens, allowRootFallback, cb = std::move(cb)]() mutable {
                    reply->deleteLater();
                    ListVaultsResult res;
                    res.httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                    const QByteArray body = reply->readAll();
                    if (res.httpStatus == 401) {
                        res.authExpired = true;
                        res.error = tr("Dropbox authorization expired. Please sign in again.");
                        if (cb) {
                            cb(res);
                        }
                        return;
                    }
                    if (res.httpStatus == 409 && body.contains("not_found")) {
                        if (allowRootFallback) {
                            listFolder(profile, tokens, QString(), true, false, std::move(cb));
                            return;
                        }
                        res.ok = true;
                        if (cb) {
                            cb(res);
                        }
                        return;
                    }
                    if (reply->error() == QNetworkReply::NoError && res.httpStatus >= 200 && res.httpStatus < 300) {
                        const QJsonArray entries =
                            QJsonDocument::fromJson(body).object().value(QStringLiteral("entries")).toArray();
                        for (const QJsonValue& val : entries) {
                            const QJsonObject obj = val.toObject();
                            if (obj.value(QStringLiteral(".tag")).toString() != QLatin1String("file")) {
                                continue;
                            }
                            const QString name = obj.value(QStringLiteral("name")).toString().trimmed();
                            if (!name.endsWith(QLatin1String(".kdbx"), Qt::CaseInsensitive)) {
                                continue;
                            }
                            const RemoteFileMeta meta = parseMetadataObject(obj, QStringLiteral("/Qafl/") + name);
                            RemoteVaultInfo info;
                            info.fileId = meta.fileId;
                            info.fileName = name;
                            info.remotePath = meta.remotePath;
                            info.sizeBytes = meta.sizeBytes;
                            info.modifiedAtUtc = meta.modifiedAtUtc;
                            info.etagOrRev = meta.etagOrRev;
                            res.vaults.append(info);
                        }
                        if (res.vaults.isEmpty() && allowRootFallback) {
                            listFolder(profile, tokens, QString(), true, false, std::move(cb));
                            return;
                        }
                        std::sort(res.vaults.begin(),
                                  res.vaults.end(),
                                  [](const RemoteVaultInfo& a, const RemoteVaultInfo& b) {
                                      return a.modifiedAtUtc > b.modifiedAtUtc;
                                  });
                        res.ok = true;
                    } else {
                        res.networkOffline = isNetworkOfflineError(reply->error());
                        res.error = tr("Could not list Dropbox vaults (HTTP %1): %2")
                                        .arg(res.httpStatus)
                                        .arg(reply->errorString());
                    }
                    if (cb) {
                        cb(res);
                    }
                });
    }
} // namespace Qafl::Cloud
