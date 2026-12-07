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

#include "GoogleDriveProvider.h"

#include <QCryptographicHash>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrlQuery>
#include <QUuid>

#ifndef QAFL_GDRIVE_CLIENT_ID
#define QAFL_GDRIVE_CLIENT_ID ""
#endif

#ifndef QAFL_GDRIVE_CLIENT_SECRET
#define QAFL_GDRIVE_CLIENT_SECRET ""
#endif

namespace Qafl::Cloud
{
    namespace
    {
        QString escapeDriveQuery(QString value)
        {
            value.replace(QLatin1Char('\\'), QStringLiteral("\\\\"));
            value.replace(QLatin1Char('\''), QStringLiteral("\\'"));
            return value;
        }

        QString extractGoogleApiError(const QByteArray& payload, const QString& fallback)
        {
            const QJsonDocument doc = QJsonDocument::fromJson(payload);
            if (doc.isObject()) {
                const QJsonObject root = doc.object();
                const QJsonValue errVal = root.value(QStringLiteral("error"));
                if (errVal.isObject()) {
                    const QJsonObject errObj = errVal.toObject();
                    const QString message = errObj.value(QStringLiteral("message")).toString().trimmed();
                    const QJsonArray errors = errObj.value(QStringLiteral("errors")).toArray();
                    QString reason;
                    if (!errors.isEmpty() && errors.first().isObject()) {
                        reason = errors.first().toObject().value(QStringLiteral("reason")).toString().trimmed();
                    }
                    if (!message.isEmpty() && !reason.isEmpty() && !message.contains(reason, Qt::CaseInsensitive)) {
                        return QStringLiteral("%1 (%2)").arg(message, reason);
                    }
                    if (!message.isEmpty()) {
                        return message;
                    }
                    if (!reason.isEmpty()) {
                        return reason;
                    }
                } else if (errVal.isString()) {
                    const QString desc = root.value(QStringLiteral("error_description")).toString().trimmed();
                    const QString code = errVal.toString().trimmed();
                    if (!desc.isEmpty()) {
                        return QStringLiteral("%1: %2").arg(code, desc);
                    }
                    if (!code.isEmpty()) {
                        return code;
                    }
                }
            }
            return fallback;
        }
    } // namespace

    GoogleDriveProvider::GoogleDriveProvider(QNetworkAccessManager* netMgr, QObject* parent)
        : ICloudProvider(parent)
        , m_netMgr(netMgr)
    {
    }

    ProviderType GoogleDriveProvider::type() const
    {
        return ProviderType::GoogleDrive;
    }

    QString GoogleDriveProvider::providerName() const
    {
        return tr("Google Drive");
    }

    bool GoogleDriveProvider::requiresAuth() const
    {
        return true;
    }

    QString GoogleDriveProvider::effectiveClientId(const QString& customClientId)
    {
        if (!customClientId.trimmed().isEmpty()) {
            return customClientId.trimmed();
        }
        return QString::fromLatin1(QAFL_GDRIVE_CLIENT_ID);
    }

    OAuthEndpointConfig GoogleDriveProvider::oauthConfig(const QString& customClientId,
                                                         const QByteArray& customClientSecret)
    {
        OAuthEndpointConfig cfg;
        cfg.authorizeUrl = QUrl(QStringLiteral("https://accounts.google.com/o/oauth2/v2/auth"));
        cfg.tokenUrl = QUrl(QStringLiteral("https://oauth2.googleapis.com/token"));
        cfg.clientId = effectiveClientId(customClientId);
        cfg.clientSecret = customClientSecret.isEmpty() ? QByteArray(QAFL_GDRIVE_CLIENT_SECRET) : customClientSecret;
        // Visible `drive.file` scope lets mobile KeePass apps (KeePassDX / Strongbox) access the Qafl/ folder.
        cfg.scope = QStringLiteral("https://www.googleapis.com/auth/drive.file");
        cfg.extraAuthorizeParams = QStringLiteral("access_type=offline&prompt=consent");
        return cfg;
    }

    QUrl GoogleDriveProvider::apiBase(const SyncProfile& profile)
    {
        if (!profile.remoteUrl.trimmed().isEmpty()) {
            const QUrl custom(profile.remoteUrl.trimmed());
            if (isSafeHttpsEndpoint(custom, false, true)) {
                return custom;
            }
        }
        return QUrl(QStringLiteral("https://www.googleapis.com"));
    }

    QUrl GoogleDriveProvider::uploadBase(const SyncProfile& profile)
    {
        return apiBase(profile);
    }

    QString GoogleDriveProvider::targetFileName(const SyncProfile& profile)
    {
        if (!profile.remotePath.trimmed().isEmpty()) {
            return QFileInfo(profile.remotePath.trimmed()).fileName();
        }
        if (!profile.localFilePath.trimmed().isEmpty()) {
            return QFileInfo(profile.localFilePath.trimmed()).fileName();
        }
        return QStringLiteral("Vault.kdbx");
    }

    void GoogleDriveProvider::applyBearerAuth(QNetworkRequest& req, const OAuthTokenSet& tokens)
    {
        if (!tokens.accessToken.isEmpty()) {
            QByteArray header = QByteArrayLiteral("Bearer ") + tokens.accessToken;
            req.setRawHeader(QByteArrayLiteral("Authorization"), header);
            scrubBytes(header);
        }
    }

    RemoteFileMeta GoogleDriveProvider::parseFileObject(const QJsonObject& obj, const QString& fallbackPath)
    {
        RemoteFileMeta meta;
        meta.fileId = obj.value(QStringLiteral("id")).toString();
        meta.exists = !meta.fileId.isEmpty();
        const QString name = obj.value(QStringLiteral("name")).toString();
        meta.remotePath = !name.isEmpty() ? (QStringLiteral("/Qafl/") + name) : fallbackPath;
        meta.etagOrRev = obj.value(QStringLiteral("headRevisionId")).toString();
        if (meta.etagOrRev.isEmpty()) {
            meta.etagOrRev = obj.value(QStringLiteral("version")).toString();
        }
        if (meta.etagOrRev.isEmpty()) {
            meta.etagOrRev = obj.value(QStringLiteral("md5Checksum")).toString();
        }
        const QString sha256 = obj.value(QStringLiteral("sha256Checksum")).toString();
        meta.contentHash = !sha256.isEmpty() ? sha256.toLatin1()
                                             : obj.value(QStringLiteral("md5Checksum")).toString().toLatin1();
        meta.sizeBytes = obj.value(QStringLiteral("size")).toString().toLongLong();
        const QString mod = obj.value(QStringLiteral("modifiedTime")).toString();
        if (!mod.isEmpty()) {
            meta.modifiedAtUtc = QDateTime::fromString(mod, Qt::ISODate).toUTC();
        }
        return meta;
    }

    void GoogleDriveProvider::testConnection(const SyncProfile& profile, const OAuthTokenSet& tokens, SyncCallback cb)
    {
        if (!m_netMgr) {
            if (cb) {
                SyncResult res;
                res.error = tr("Network manager is unavailable.");
                cb(res);
            }
            return;
        }
        QUrl url = apiBase(profile);
        url.setPath(QStringLiteral("/drive/v3/about"));
        QUrlQuery q;
        q.addQueryItem(QStringLiteral("fields"), QStringLiteral("user(displayName,emailAddress)"));
        url.setQuery(q);

        QNetworkRequest req(url);
        req.setTransferTimeout(20000);
        applyBearerAuth(req, tokens);

        QNetworkReply* reply = m_netMgr->get(req);
        connect(reply, &QNetworkReply::finished, this, [reply, cb = std::move(cb)]() {
            reply->deleteLater();
            SyncResult res;
            res.httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const QByteArray payload = reply->readAll();
            if (res.httpStatus == 401) {
                res.authExpired = true;
                res.error = tr("Google Drive session expired. Please sign in again.");
            } else if (reply->error() == QNetworkReply::NoError && res.httpStatus >= 200 && res.httpStatus < 300) {
                res.ok = true;
            } else {
                res.networkOffline = isNetworkOfflineError(reply->error());
                res.error = tr("Google Drive check failed (HTTP %1): %2")
                                .arg(res.httpStatus)
                                .arg(extractGoogleApiError(payload, reply->errorString()));
            }
            if (cb) {
                cb(res);
            }
        });
    }

    void GoogleDriveProvider::resolveFileId(const SyncProfile& profile,
                                            const OAuthTokenSet& tokens,
                                            std::function<void(const SyncResult&)> cb)
    {
        if (!profile.remoteFileId.trimmed().isEmpty()) {
            QUrl url = apiBase(profile);
            url.setPath(QStringLiteral("/drive/v3/files/%1").arg(profile.remoteFileId.trimmed()));
            QUrlQuery q;
            q.addQueryItem(QStringLiteral("fields"),
                           QStringLiteral("id,name,modifiedTime,size,sha256Checksum,md5Checksum,headRevisionId,version,trashed"));
            url.setQuery(q);

            QNetworkRequest req(url);
            req.setTransferTimeout(25000);
            applyBearerAuth(req, tokens);

            QNetworkReply* reply = m_netMgr->get(req);
            connect(reply, &QNetworkReply::finished, this, [reply, remotePath = profile.remotePath, cb = std::move(cb)]() {
                reply->deleteLater();
                SyncResult res;
                res.httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                const QByteArray payload = reply->readAll();
                if (res.httpStatus == 404) {
                    res.ok = true;
                    res.notFound = true;
                } else if (res.httpStatus == 401) {
                    res.authExpired = true;
                    res.error = tr("Google Drive authorization expired.");
                } else if (reply->error() == QNetworkReply::NoError && res.httpStatus >= 200 && res.httpStatus < 300) {
                    const QJsonObject obj = QJsonDocument::fromJson(payload).object();
                    if (obj.value(QStringLiteral("trashed")).toBool(false)) {
                        res.ok = true;
                        res.notFound = true;
                    } else {
                        res.ok = true;
                        res.meta = parseFileObject(obj, remotePath);
                    }
                } else {
                    res.networkOffline = isNetworkOfflineError(reply->error());
                    res.error = tr("Google Drive metadata request failed (HTTP %1): %2")
                                    .arg(res.httpStatus)
                                    .arg(extractGoogleApiError(payload, reply->errorString()));
                }
                if (cb) {
                    cb(res);
                }
            });
            return;
        }

        // Lookup by filename inside visible drive.file scope.
        const QString fileName = escapeDriveQuery(targetFileName(profile));
        QUrl url = apiBase(profile);
        url.setPath(QStringLiteral("/drive/v3/files"));
        QUrlQuery q;
        q.addQueryItem(QStringLiteral("q"),
                       QStringLiteral("name = '%1' and mimeType != 'application/vnd.google-apps.folder' and trashed = false")
                           .arg(fileName));
        q.addQueryItem(QStringLiteral("spaces"), QStringLiteral("drive"));
        q.addQueryItem(QStringLiteral("fields"),
                       QStringLiteral("files(id,name,modifiedTime,size,sha256Checksum,md5Checksum,headRevisionId,version)"));
        q.addQueryItem(QStringLiteral("pageSize"), QStringLiteral("1"));
        url.setQuery(q);

        QNetworkRequest req(url);
        req.setTransferTimeout(25000);
        applyBearerAuth(req, tokens);

        QNetworkReply* reply = m_netMgr->get(req);
        connect(reply, &QNetworkReply::finished, this, [reply, remotePath = profile.remotePath, cb = std::move(cb)]() {
            reply->deleteLater();
            SyncResult res;
            res.httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const QByteArray payload = reply->readAll();
            if (res.httpStatus == 401) {
                res.authExpired = true;
                res.error = tr("Google Drive authorization expired.");
            } else if (reply->error() == QNetworkReply::NoError && res.httpStatus >= 200 && res.httpStatus < 300) {
                const QJsonArray files = QJsonDocument::fromJson(payload).object().value(QStringLiteral("files")).toArray();
                res.ok = true;
                if (files.isEmpty()) {
                    res.notFound = true;
                } else {
                    res.meta = parseFileObject(files.first().toObject(), remotePath);
                }
            } else {
                res.networkOffline = isNetworkOfflineError(reply->error());
                res.error = tr("Google Drive file lookup failed (HTTP %1): %2")
                                .arg(res.httpStatus)
                                .arg(extractGoogleApiError(payload, reply->errorString()));
            }
            if (cb) {
                cb(res);
            }
        });
    }

    void GoogleDriveProvider::fetchMetadata(const SyncProfile& profile, const OAuthTokenSet& tokens, SyncCallback cb)
    {
        if (!m_netMgr) {
            if (cb) {
                SyncResult res;
                res.error = tr("Network manager is unavailable.");
                cb(res);
            }
            return;
        }
        resolveFileId(profile, tokens, std::move(cb));
    }

    void GoogleDriveProvider::downloadFile(const SyncProfile& profile, const OAuthTokenSet& tokens, SyncCallback cb)
    {
        if (!m_netMgr) {
            if (cb) {
                SyncResult res;
                res.error = tr("Network manager is unavailable.");
                cb(res);
            }
            return;
        }

        resolveFileId(profile, tokens, [this, profile, tokens, cb = std::move(cb)](const SyncResult& metaRes) {
            if (!metaRes.ok || metaRes.notFound || metaRes.meta.fileId.isEmpty()) {
                SyncResult err = metaRes;
                err.ok = false;
                if (err.error.isEmpty()) {
                    err.error = tr("Vault file not found on Google Drive.");
                }
                if (cb) {
                    cb(err);
                }
                return;
            }

            QUrl url = apiBase(profile);
            url.setPath(QStringLiteral("/drive/v3/files/%1").arg(metaRes.meta.fileId));
            QUrlQuery q;
            q.addQueryItem(QStringLiteral("alt"), QStringLiteral("media"));
            url.setQuery(q);

            QNetworkRequest req(url);
            req.setTransferTimeout(60000);
            applyBearerAuth(req, tokens);

            QNetworkReply* reply = m_netMgr->get(req);
            connect(reply, &QNetworkReply::finished, this, [reply, meta = metaRes.meta, cb]() {
                reply->deleteLater();
                SyncResult res;
                res.httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                res.meta = meta;
                if (res.httpStatus == 401) {
                    res.authExpired = true;
                    res.error = tr("Google Drive authorization expired.");
                } else if (reply->error() == QNetworkReply::NoError && res.httpStatus >= 200 && res.httpStatus < 300) {
                    res.ok = true;
                    res.data = reply->readAll();
                    res.meta.sizeBytes = res.data.size();
                    res.meta.contentHash = QCryptographicHash::hash(res.data, QCryptographicHash::Sha256).toHex();
                } else {
                    res.networkOffline = isNetworkOfflineError(reply->error());
                    res.error = tr("Google Drive download failed (HTTP %1): %2")
                                    .arg(res.httpStatus)
                                    .arg(extractGoogleApiError(reply->readAll(), reply->errorString()));
                }
                if (cb) {
                    cb(res);
                }
            });
        });
    }

    void GoogleDriveProvider::ensureQaflFolder(
        const SyncProfile& profile,
        const OAuthTokenSet& tokens,
        std::function<void(bool ok, const QString& folderId, const SyncResult& errRes)> cb)
    {
        QUrl url = apiBase(profile);
        url.setPath(QStringLiteral("/drive/v3/files"));
        QUrlQuery q;
        q.addQueryItem(QStringLiteral("q"),
                       QStringLiteral("name = 'Qafl' and mimeType = 'application/vnd.google-apps.folder' and trashed = false"));
        q.addQueryItem(QStringLiteral("spaces"), QStringLiteral("drive"));
        q.addQueryItem(QStringLiteral("fields"), QStringLiteral("files(id)"));
        q.addQueryItem(QStringLiteral("pageSize"), QStringLiteral("1"));
        url.setQuery(q);

        QNetworkRequest req(url);
        req.setTransferTimeout(20000);
        applyBearerAuth(req, tokens);

        QNetworkReply* reply = m_netMgr->get(req);
        connect(reply, &QNetworkReply::finished, this, [this, reply, profile, tokens, cb = std::move(cb)]() {
            reply->deleteLater();
            SyncResult errRes;
            errRes.httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const QByteArray payload = reply->readAll();
            if (errRes.httpStatus == 401) {
                errRes.authExpired = true;
                errRes.error = tr("Google Drive authorization expired.");
                cb(false, {}, errRes);
                return;
            }
            if (reply->error() != QNetworkReply::NoError || errRes.httpStatus < 200 || errRes.httpStatus >= 300) {
                errRes.networkOffline = isNetworkOfflineError(reply->error());
                errRes.error = tr("Could not inspect Google Drive Qafl folder (HTTP %1): %2")
                                   .arg(errRes.httpStatus)
                                   .arg(extractGoogleApiError(payload, reply->errorString()));
                cb(false, {}, errRes);
                return;
            }
            const QJsonArray files =
                QJsonDocument::fromJson(payload).object().value(QStringLiteral("files")).toArray();
            if (!files.isEmpty()) {
                cb(true, files.first().toObject().value(QStringLiteral("id")).toString(), {});
                return;
            }

            // Create visible `Qafl/` folder.
            QUrl createUrl = apiBase(profile);
            createUrl.setPath(QStringLiteral("/drive/v3/files"));
            QUrlQuery cq;
            cq.addQueryItem(QStringLiteral("fields"), QStringLiteral("id"));
            createUrl.setQuery(cq);

            QNetworkRequest creq(createUrl);
            creq.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json; charset=utf-8"));
            creq.setTransferTimeout(20000);
            applyBearerAuth(creq, tokens);

            const QJsonObject folderMeta{
                {QStringLiteral("name"), QStringLiteral("Qafl")},
                {QStringLiteral("mimeType"), QStringLiteral("application/vnd.google-apps.folder")},
            };
            QNetworkReply* createReply = m_netMgr->post(creq, QJsonDocument(folderMeta).toJson(QJsonDocument::Compact));
            connect(createReply, &QNetworkReply::finished, this, [createReply, cb]() {
                createReply->deleteLater();
                SyncResult res;
                res.httpStatus = createReply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                const QByteArray createPayload = createReply->readAll();
                if (createReply->error() == QNetworkReply::NoError && res.httpStatus >= 200 && res.httpStatus < 300) {
                    const QString folderId =
                        QJsonDocument::fromJson(createPayload).object().value(QStringLiteral("id")).toString();
                    cb(!folderId.isEmpty(), folderId, res);
                } else {
                    res.authExpired = (res.httpStatus == 401);
                    res.networkOffline = isNetworkOfflineError(createReply->error());
                    res.error = tr("Could not create Qafl folder on Google Drive (HTTP %1): %2")
                                    .arg(res.httpStatus)
                                    .arg(extractGoogleApiError(createPayload, createReply->errorString()));
                    cb(false, {}, res);
                }
            });
        });
    }

    void GoogleDriveProvider::uploadMultipartNew(const SyncProfile& profile,
                                                 const OAuthTokenSet& tokens,
                                                 const QString& folderId,
                                                 const QByteArray& ciphertext,
                                                 SyncCallback cb)
    {
        QUrl url = uploadBase(profile);
        url.setPath(QStringLiteral("/upload/drive/v3/files"));
        QUrlQuery q;
        q.addQueryItem(QStringLiteral("uploadType"), QStringLiteral("multipart"));
        q.addQueryItem(QStringLiteral("fields"),
                       QStringLiteral("id,name,modifiedTime,size,sha256Checksum,md5Checksum,headRevisionId,version"));
        url.setQuery(q);

        const QByteArray boundary =
            QByteArrayLiteral("qafl_boundary_") + QUuid::createUuid().toString(QUuid::Id128).toLatin1();
        QJsonObject meta{{QStringLiteral("name"), targetFileName(profile)}};
        if (!folderId.isEmpty()) {
            meta.insert(QStringLiteral("parents"), QJsonArray{folderId});
        }

        QByteArray body;
        body.append("--").append(boundary).append("\r\n");
        body.append("Content-Type: application/json; charset=UTF-8\r\n\r\n");
        body.append(QJsonDocument(meta).toJson(QJsonDocument::Compact)).append("\r\n");
        body.append("--").append(boundary).append("\r\n");
        body.append("Content-Type: application/octet-stream\r\n\r\n");
        body.append(ciphertext).append("\r\n");
        body.append("--").append(boundary).append("--\r\n");

        QNetworkRequest req(url);
        req.setHeader(QNetworkRequest::ContentTypeHeader,
                      QStringLiteral("multipart/related; boundary=%1").arg(QString::fromLatin1(boundary)));
        req.setTransferTimeout(60000);
        applyBearerAuth(req, tokens);

        const QByteArray sha = QCryptographicHash::hash(ciphertext, QCryptographicHash::Sha256).toHex();
        QNetworkReply* reply = m_netMgr->post(req, body);
        connect(reply,
                &QNetworkReply::finished,
                this,
                [reply, sha, remotePath = profile.remotePath, cb = std::move(cb)]() {
                    reply->deleteLater();
                    SyncResult res;
                    res.httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                    const QByteArray payload = reply->readAll();
                    if (res.httpStatus == 401) {
                        res.authExpired = true;
                        res.error = tr("Google Drive authorization expired.");
                    } else if (reply->error() == QNetworkReply::NoError && res.httpStatus >= 200
                               && res.httpStatus < 300) {
                        res.ok = true;
                        res.meta = parseFileObject(QJsonDocument::fromJson(payload).object(), remotePath);
                        if (res.meta.contentHash.isEmpty()) {
                            res.meta.contentHash = sha;
                        }
                    } else {
                        res.networkOffline = isNetworkOfflineError(reply->error());
                        res.error = tr("Google Drive upload failed (HTTP %1): %2")
                                        .arg(res.httpStatus)
                                        .arg(extractGoogleApiError(payload, reply->errorString()));
                    }
                    if (cb) {
                        cb(res);
                    }
                });
    }

    void GoogleDriveProvider::uploadUpdateExisting(const SyncProfile& profile,
                                                   const OAuthTokenSet& tokens,
                                                   const QString& fileId,
                                                   const QByteArray& ciphertext,
                                                   const QString& expectedRev,
                                                   SyncCallback cb)
    {
        QUrl url = uploadBase(profile);
        url.setPath(QStringLiteral("/upload/drive/v3/files/%1").arg(fileId));
        QUrlQuery q;
        q.addQueryItem(QStringLiteral("uploadType"), QStringLiteral("media"));
        q.addQueryItem(QStringLiteral("fields"),
                       QStringLiteral("id,name,modifiedTime,size,sha256Checksum,md5Checksum,headRevisionId,version"));
        url.setQuery(q);

        QNetworkRequest req(url);
        req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/octet-stream"));
        req.setTransferTimeout(60000);
        applyBearerAuth(req, tokens);
        // Note: Google Drive v3 does not accept HTTP If-Match headers on PATCH uploadType=media
        // (headRevisionId is not an HTTP ETag; sending If-Match causes HTTP 400/412). Optimistic
        // concurrency is enforced explicitly in uploadFile() via resolveFileId() right before PATCH.
        Q_UNUSED(expectedRev)

        const QByteArray sha = QCryptographicHash::hash(ciphertext, QCryptographicHash::Sha256).toHex();
        QNetworkReply* reply = m_netMgr->sendCustomRequest(req, QByteArrayLiteral("PATCH"), ciphertext);
        connect(reply,
                &QNetworkReply::finished,
                this,
                [reply, sha, remotePath = profile.remotePath, cb = std::move(cb)]() {
                    reply->deleteLater();
                    SyncResult res;
                    res.httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                    const QByteArray payload = reply->readAll();
                    if (res.httpStatus == 412 || res.httpStatus == 409) {
                        res.conflict = true;
                        res.error = tr("Google Drive vault changed on another device.");
                    } else if (res.httpStatus == 401) {
                        res.authExpired = true;
                        res.error = tr("Google Drive authorization expired.");
                    } else if (reply->error() == QNetworkReply::NoError && res.httpStatus >= 200
                               && res.httpStatus < 300) {
                        res.ok = true;
                        res.meta = parseFileObject(QJsonDocument::fromJson(payload).object(), remotePath);
                        if (res.meta.contentHash.isEmpty()) {
                            res.meta.contentHash = sha;
                        }
                    } else {
                        res.networkOffline = isNetworkOfflineError(reply->error());
                        res.error = tr("Google Drive update failed (HTTP %1): %2")
                                        .arg(res.httpStatus)
                                        .arg(extractGoogleApiError(payload, reply->errorString()));
                    }
                    if (cb) {
                        cb(res);
                    }
                });
    }

    void GoogleDriveProvider::uploadFile(const SyncProfile& profile,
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

        resolveFileId(
            profile,
            tokens,
            [this, profile, tokens, ciphertext, expectedRev, cb = std::move(cb)](const SyncResult& metaRes) {
                if (!metaRes.ok) {
                    if (cb) {
                        cb(metaRes);
                    }
                    return;
                }
                if (!metaRes.notFound && !metaRes.meta.fileId.isEmpty()) {
                    if (!expectedRev.isEmpty() && !metaRes.meta.etagOrRev.isEmpty()
                        && metaRes.meta.etagOrRev != expectedRev) {
                        SyncResult conflictRes;
                        conflictRes.conflict = true;
                        conflictRes.meta = metaRes.meta;
                        conflictRes.error = tr("Google Drive vault revision changed before upload.");
                        if (cb) {
                            cb(conflictRes);
                        }
                        return;
                    }
                    uploadUpdateExisting(profile, tokens, metaRes.meta.fileId, ciphertext, expectedRev, cb);
                    return;
                }

                ensureQaflFolder(
                    profile,
                    tokens,
                    [this, profile, tokens, ciphertext, cb](bool ok, const QString& folderId, const SyncResult& errRes) {
                        if (!ok) {
                            if (cb) {
                                cb(errRes);
                            }
                            return;
                        }
                        uploadMultipartNew(profile, tokens, folderId, ciphertext, cb);
                    });
            });
    }

    void GoogleDriveProvider::listVaults(const SyncProfile& profile, const OAuthTokenSet& tokens, ListVaultsCallback cb)
    {
        if (!m_netMgr) {
            if (cb) {
                ListVaultsResult res;
                res.error = tr("Network manager is unavailable.");
                cb(res);
            }
            return;
        }

        QUrl url = apiBase(profile);
        url.setPath(QStringLiteral("/drive/v3/files"));
        QUrlQuery q;
        q.addQueryItem(QStringLiteral("q"),
                       QStringLiteral("name contains '.kdbx' and mimeType != 'application/vnd.google-apps.folder' "
                                      "and trashed = false"));
        q.addQueryItem(QStringLiteral("spaces"), QStringLiteral("drive"));
        q.addQueryItem(QStringLiteral("fields"),
                       QStringLiteral("files(id,name,modifiedTime,size,headRevisionId,version,md5Checksum)"));
        q.addQueryItem(QStringLiteral("orderBy"), QStringLiteral("modifiedTime desc"));
        q.addQueryItem(QStringLiteral("pageSize"), QStringLiteral("50"));
        url.setQuery(q);

        QNetworkRequest req(url);
        req.setTransferTimeout(25000);
        applyBearerAuth(req, tokens);

        QNetworkReply* reply = m_netMgr->get(req);
        connect(reply, &QNetworkReply::finished, this, [reply, cb = std::move(cb)]() {
            reply->deleteLater();
            ListVaultsResult res;
            res.httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const QByteArray payload = reply->readAll();
            if (res.httpStatus == 401) {
                res.authExpired = true;
                res.error = tr("Google Drive authorization expired. Please sign in again.");
            } else if (reply->error() == QNetworkReply::NoError && res.httpStatus >= 200 && res.httpStatus < 300) {
                res.ok = true;
                const QJsonArray files = QJsonDocument::fromJson(payload).object().value(QStringLiteral("files")).toArray();
                for (const QJsonValue& val : files) {
                    const QJsonObject obj = val.toObject();
                    const QString name = obj.value(QStringLiteral("name")).toString().trimmed();
                    if (!name.endsWith(QLatin1String(".kdbx"), Qt::CaseInsensitive)) {
                        continue;
                    }
                    const RemoteFileMeta meta = parseFileObject(obj, QStringLiteral("/Qafl/") + name);
                    RemoteVaultInfo info;
                    info.fileId = meta.fileId;
                    info.fileName = name;
                    info.remotePath = meta.remotePath;
                    info.sizeBytes = meta.sizeBytes;
                    info.modifiedAtUtc = meta.modifiedAtUtc;
                    info.etagOrRev = meta.etagOrRev;
                    res.vaults.append(info);
                }
            } else {
                res.networkOffline = isNetworkOfflineError(reply->error());
                res.error = tr("Could not list Google Drive vaults (HTTP %1): %2")
                                .arg(res.httpStatus)
                                .arg(extractGoogleApiError(payload, reply->errorString()));
            }
            if (cb) {
                cb(res);
            }
        });
    }
} // namespace Qafl::Cloud
