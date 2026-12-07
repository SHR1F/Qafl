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

#include "WebDavProvider.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QScopeGuard>
#include <QXmlStreamReader>

#include <algorithm>

namespace Qafl::Cloud
{
    namespace
    {
        const QByteArray kPropfindBody = QByteArrayLiteral(
            "<?xml version=\"1.0\" encoding=\"utf-8\"?>"
            "<d:propfind xmlns:d=\"DAV:\">"
            "<d:prop><d:getetag/><d:getlastmodified/><d:getcontentlength/></d:prop>"
            "</d:propfind>");

        QString normalizeEtag(QString etag)
        {
            etag = etag.trimmed();
            if (etag.startsWith(QLatin1String("W/"))) {
                etag = etag.mid(2).trimmed();
            }
            return etag;
        }
    } // namespace

    WebDavProvider::WebDavProvider(QNetworkAccessManager* netMgr, QObject* parent)
        : ICloudProvider(parent)
        , m_netMgr(netMgr)
    {
    }

    ProviderType WebDavProvider::type() const
    {
        return ProviderType::WebDav;
    }

    QString WebDavProvider::providerName() const
    {
        return tr("WebDAV");
    }

    bool WebDavProvider::requiresAuth() const
    {
        return true;
    }

    QUrl WebDavProvider::buildFileUrl(const SyncProfile& profile)
    {
        const QUrl base(profile.remoteUrl.trimmed());
        if (!base.isValid()) {
            return {};
        }
        if (profile.remotePath.trimmed().isEmpty()) {
            return base;
        }
        QUrl full = base;
        QString basePath = full.path();
        QString relPath = profile.remotePath.trimmed();
        while (basePath.endsWith(QLatin1Char('/'))) {
            basePath.chop(1);
        }
        while (relPath.startsWith(QLatin1Char('/'))) {
            relPath.remove(0, 1);
        }
        full.setPath(basePath + QLatin1Char('/') + relPath);
        return full;
    }

    QUrl WebDavProvider::buildParentCollectionUrl(const QUrl& fileUrl)
    {
        QUrl parent = fileUrl;
        QString path = parent.path();
        const qsizetype slash = path.lastIndexOf(QLatin1Char('/'));
        if (slash > 0) {
            parent.setPath(path.left(slash + 1));
        } else {
            parent.setPath(QStringLiteral("/"));
        }
        return parent;
    }

    void WebDavProvider::applyAuthHeader(QNetworkRequest& req, const SyncProfile& profile, const OAuthTokenSet& tokens)
    {
        if (!tokens.accessToken.isEmpty()) {
            QByteArray header = QByteArrayLiteral("Bearer ") + tokens.accessToken;
            req.setRawHeader(QByteArrayLiteral("Authorization"), header);
            scrubBytes(header);
            return;
        }
        if (!profile.username.isEmpty() || !tokens.password.isEmpty()) {
            QByteArray raw = profile.username.toUtf8() + QByteArrayLiteral(":") + tokens.password;
            QByteArray encoded = raw.toBase64();
            QByteArray header = QByteArrayLiteral("Basic ") + encoded;
            req.setRawHeader(QByteArrayLiteral("Authorization"), header);
            scrubBytes(raw);
            scrubBytes(encoded);
            scrubBytes(header);
        }
    }

    bool WebDavProvider::parsePropfindXml(const QByteArray& xml, RemoteFileMeta& metaOut)
    {
        QXmlStreamReader reader(xml);
        bool sawPropstat = false;
        bool inOkPropstat = false;
        while (!reader.atEnd()) {
            reader.readNext();
            if (reader.isStartElement()) {
                const QString local = reader.name().toString().toLower();
                if (local == QLatin1String("propstat")) {
                    sawPropstat = true;
                    inOkPropstat = true;
                } else if (local == QLatin1String("status") && sawPropstat) {
                    const QString statusText = reader.readElementText();
                    if (!statusText.contains(QLatin1String(" 200 "))) {
                        inOkPropstat = false;
                    }
                } else if (inOkPropstat && local == QLatin1String("getetag")) {
                    metaOut.etagOrRev = normalizeEtag(reader.readElementText());
                } else if (inOkPropstat && local == QLatin1String("getcontentlength")) {
                    metaOut.sizeBytes = reader.readElementText().trimmed().toLongLong();
                } else if (inOkPropstat && local == QLatin1String("getlastmodified")) {
                    const QString text = reader.readElementText().trimmed();
                    QDateTime dt = QDateTime::fromString(text, Qt::RFC2822Date);
                    if (!dt.isValid()) {
                        dt = QDateTime::fromString(text, Qt::ISODate);
                    }
                    metaOut.modifiedAtUtc = dt.toUTC();
                }
            } else if (reader.isEndElement()) {
                if (reader.name().toString().compare(QLatin1String("propstat"), Qt::CaseInsensitive) == 0) {
                    sawPropstat = false;
                    inOkPropstat = false;
                }
            }
        }
        return !reader.hasError();
    }

    void WebDavProvider::testConnection(const SyncProfile& profile, const OAuthTokenSet& tokens, SyncCallback cb)
    {
        if (!m_netMgr) {
            if (cb) {
                SyncResult res;
                res.error = tr("Network manager is unavailable.");
                cb(res);
            }
            return;
        }
        const QUrl fileUrl = buildFileUrl(profile);
        if (!isSafeHttpsEndpoint(fileUrl, profile.allowInsecureLanHttp, false)) {
            if (cb) {
                SyncResult res;
                res.error = tr("WebDAV requires HTTPS (or explicit LAN HTTP opt-in for private networks).");
                cb(res);
            }
            return;
        }

        const QUrl parentUrl = buildParentCollectionUrl(fileUrl);
        QNetworkRequest req(parentUrl);
        req.setRawHeader(QByteArrayLiteral("Depth"), QByteArrayLiteral("0"));
        req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/xml; charset=utf-8"));
        req.setTransferTimeout(20000);
        applyAuthHeader(req, profile, tokens);

        auto* body = new QBuffer();
        body->setData(kPropfindBody);
        body->open(QIODevice::ReadOnly);

        QNetworkReply* reply = m_netMgr->sendCustomRequest(req, QByteArrayLiteral("PROPFIND"), body);
        body->setParent(reply);

        connect(reply, &QNetworkReply::finished, this, [reply, cb = std::move(cb)]() {
            reply->deleteLater();
            SyncResult res;
            res.httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            if (res.httpStatus == 401 || res.httpStatus == 403) {
                res.authExpired = true;
                res.error = tr("WebDAV authentication failed (HTTP %1).").arg(res.httpStatus);
            } else if (res.httpStatus == 200 || res.httpStatus == 207) {
                res.ok = true;
            } else {
                res.networkOffline = isNetworkOfflineError(reply->error());
                res.error = tr("WebDAV connection failed (HTTP %1): %2").arg(res.httpStatus).arg(reply->errorString());
            }
            if (cb) {
                cb(res);
            }
        });
    }

    void WebDavProvider::ensureDirectory(const SyncProfile& profile, const OAuthTokenSet& tokens, SyncCallback cb)
    {
        if (!m_netMgr) {
            if (cb) {
                SyncResult res;
                res.error = tr("Network manager is unavailable.");
                cb(res);
            }
            return;
        }
        const QUrl fileUrl = buildFileUrl(profile);
        if (!isSafeHttpsEndpoint(fileUrl, profile.allowInsecureLanHttp, false)) {
            if (cb) {
                SyncResult res;
                res.error = tr("WebDAV requires HTTPS.");
                cb(res);
            }
            return;
        }

        const QUrl dirUrl = buildParentCollectionUrl(fileUrl);
        QNetworkRequest req(dirUrl);
        req.setTransferTimeout(20000);
        applyAuthHeader(req, profile, tokens);

        QNetworkReply* reply = m_netMgr->sendCustomRequest(req, QByteArrayLiteral("MKCOL"));
        connect(reply, &QNetworkReply::finished, this, [reply, cb = std::move(cb)]() {
            reply->deleteLater();
            SyncResult res;
            res.httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            // 201 Created or 405 Method Not Allowed (already exists) are both OK.
            if (res.httpStatus == 201 || res.httpStatus == 200 || res.httpStatus == 405) {
                res.ok = true;
            } else if (res.httpStatus == 401 || res.httpStatus == 403) {
                res.authExpired = true;
                res.error = tr("WebDAV authentication failed (HTTP %1).").arg(res.httpStatus);
            } else {
                res.networkOffline = isNetworkOfflineError(reply->error());
                res.error = tr("WebDAV MKCOL failed (HTTP %1): %2").arg(res.httpStatus).arg(reply->errorString());
            }
            if (cb) {
                cb(res);
            }
        });
    }

    void WebDavProvider::fetchMetadata(const SyncProfile& profile, const OAuthTokenSet& tokens, SyncCallback cb)
    {
        if (!m_netMgr) {
            if (cb) {
                SyncResult res;
                res.error = tr("Network manager is unavailable.");
                cb(res);
            }
            return;
        }
        const QUrl fileUrl = buildFileUrl(profile);
        if (!isSafeHttpsEndpoint(fileUrl, profile.allowInsecureLanHttp, false)) {
            if (cb) {
                SyncResult res;
                res.error = tr("WebDAV requires HTTPS (or explicit LAN HTTP opt-in).");
                cb(res);
            }
            return;
        }

        QNetworkRequest req(fileUrl);
        req.setRawHeader(QByteArrayLiteral("Depth"), QByteArrayLiteral("0"));
        req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/xml; charset=utf-8"));
        req.setTransferTimeout(25000);
        applyAuthHeader(req, profile, tokens);

        auto* body = new QBuffer();
        body->setData(kPropfindBody);
        body->open(QIODevice::ReadOnly);

        QNetworkReply* reply = m_netMgr->sendCustomRequest(req, QByteArrayLiteral("PROPFIND"), body);
        body->setParent(reply);

        connect(reply, &QNetworkReply::finished, this, [reply, remotePath = profile.remotePath, cb = std::move(cb)]() {
            reply->deleteLater();
            SyncResult res;
            res.httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            res.meta.remotePath = remotePath;
            const QByteArray payload = reply->readAll();

            if (res.httpStatus == 404) {
                res.ok = true;
                res.notFound = true;
                res.meta.exists = false;
            } else if (res.httpStatus == 401 || res.httpStatus == 403) {
                res.authExpired = true;
                res.error = tr("WebDAV authentication failed (HTTP %1).").arg(res.httpStatus);
            } else if (res.httpStatus == 207 || res.httpStatus == 200) {
                res.ok = true;
                res.meta.exists = true;
                parsePropfindXml(payload, res.meta);
                if (res.meta.etagOrRev.isEmpty()) {
                    res.meta.etagOrRev = normalizeEtag(QString::fromLatin1(reply->rawHeader("ETag")));
                }
            } else {
                res.networkOffline = isNetworkOfflineError(reply->error());
                res.error = tr("WebDAV metadata check failed (HTTP %1): %2").arg(res.httpStatus).arg(reply->errorString());
            }
            if (cb) {
                cb(res);
            }
        });
    }

    void WebDavProvider::downloadFile(const SyncProfile& profile, const OAuthTokenSet& tokens, SyncCallback cb)
    {
        if (!m_netMgr) {
            if (cb) {
                SyncResult res;
                res.error = tr("Network manager is unavailable.");
                cb(res);
            }
            return;
        }
        const QUrl fileUrl = buildFileUrl(profile);
        if (!isSafeHttpsEndpoint(fileUrl, profile.allowInsecureLanHttp, false)) {
            if (cb) {
                SyncResult res;
                res.error = tr("WebDAV requires HTTPS (or explicit LAN HTTP opt-in).");
                cb(res);
            }
            return;
        }

        QNetworkRequest req(fileUrl);
        req.setTransferTimeout(60000);
        applyAuthHeader(req, profile, tokens);

        QNetworkReply* reply = m_netMgr->get(req);
        connect(reply, &QNetworkReply::finished, this, [reply, remotePath = profile.remotePath, cb = std::move(cb)]() {
            reply->deleteLater();
            SyncResult res;
            res.httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            res.meta.remotePath = remotePath;
            if (res.httpStatus == 404) {
                res.notFound = true;
                res.error = tr("Remote vault file not found on WebDAV server.");
            } else if (res.httpStatus == 401 || res.httpStatus == 403) {
                res.authExpired = true;
                res.error = tr("WebDAV authentication failed (HTTP %1).").arg(res.httpStatus);
            } else if (reply->error() == QNetworkReply::NoError && res.httpStatus >= 200 && res.httpStatus < 300) {
                res.ok = true;
                res.data = reply->readAll();
                res.meta.exists = true;
                res.meta.sizeBytes = res.data.size();
                res.meta.contentHash = QCryptographicHash::hash(res.data, QCryptographicHash::Sha256).toHex();
                res.meta.etagOrRev = normalizeEtag(QString::fromLatin1(reply->rawHeader("ETag")));
                if (res.meta.etagOrRev.isEmpty()) {
                    res.meta.etagOrRev = QString::fromLatin1(res.meta.contentHash);
                }
            } else {
                res.networkOffline = isNetworkOfflineError(reply->error());
                res.error = tr("WebDAV download failed (HTTP %1): %2").arg(res.httpStatus).arg(reply->errorString());
            }
            if (cb) {
                cb(res);
            }
        });
    }

    void WebDavProvider::uploadFile(const SyncProfile& profile,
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
        const QUrl fileUrl = buildFileUrl(profile);
        if (!isSafeHttpsEndpoint(fileUrl, profile.allowInsecureLanHttp, false)) {
            if (cb) {
                SyncResult res;
                res.error = tr("WebDAV requires HTTPS (or explicit LAN HTTP opt-in).");
                cb(res);
            }
            return;
        }

        QNetworkRequest req(fileUrl);
        req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/octet-stream"));
        req.setTransferTimeout(60000);
        applyAuthHeader(req, profile, tokens);
        if (!expectedRev.trimmed().isEmpty()) {
            req.setRawHeader(QByteArrayLiteral("If-Match"), expectedRev.trimmed().toUtf8());
        }

        const QByteArray sha = QCryptographicHash::hash(ciphertext, QCryptographicHash::Sha256).toHex();
        QNetworkReply* reply = m_netMgr->put(req, ciphertext);
        connect(reply,
                &QNetworkReply::finished,
                this,
                [reply, sha, size = ciphertext.size(), remotePath = profile.remotePath, cb = std::move(cb)]() {
                    reply->deleteLater();
                    SyncResult res;
                    res.httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                    res.meta.remotePath = remotePath;
                    if (res.httpStatus == 412 || res.httpStatus == 409) {
                        res.conflict = true;
                        res.error = tr("Remote WebDAV file changed before upload (HTTP %1).").arg(res.httpStatus);
                    } else if (res.httpStatus == 401 || res.httpStatus == 403) {
                        res.authExpired = true;
                        res.error = tr("WebDAV authentication failed (HTTP %1).").arg(res.httpStatus);
                    } else if (reply->error() == QNetworkReply::NoError && res.httpStatus >= 200
                               && res.httpStatus < 300) {
                        res.ok = true;
                        res.meta.exists = true;
                        res.meta.sizeBytes = size;
                        res.meta.contentHash = sha;
                        res.meta.etagOrRev = normalizeEtag(QString::fromLatin1(reply->rawHeader("ETag")));
                        if (res.meta.etagOrRev.isEmpty()) {
                            res.meta.etagOrRev = QString::fromLatin1(sha);
                        }
                        res.meta.modifiedAtUtc = QDateTime::currentDateTimeUtc();
                    } else {
                        res.networkOffline = isNetworkOfflineError(reply->error());
                        res.error =
                            tr("WebDAV upload failed (HTTP %1): %2").arg(res.httpStatus).arg(reply->errorString());
                    }
                    if (cb) {
                        cb(res);
                    }
                });
    }

    void WebDavProvider::listVaults(const SyncProfile& profile, const OAuthTokenSet& tokens, ListVaultsCallback cb)
    {
        if (!m_netMgr) {
            if (cb) {
                ListVaultsResult res;
                res.error = tr("Network manager is unavailable.");
                cb(res);
            }
            return;
        }
        const QUrl dirUrl(profile.remoteUrl.trimmed());
        if (!isSafeHttpsEndpoint(dirUrl, profile.allowInsecureLanHttp, false)) {
            if (cb) {
                ListVaultsResult res;
                res.error = tr("WebDAV requires HTTPS (or explicit LAN HTTP opt-in for private networks).");
                cb(res);
            }
            return;
        }

        QNetworkRequest req(dirUrl);
        req.setRawHeader(QByteArrayLiteral("Depth"), QByteArrayLiteral("1"));
        req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/xml; charset=utf-8"));
        req.setTransferTimeout(25000);
        applyAuthHeader(req, profile, tokens);

        auto* body = new QBuffer();
        body->setData(kPropfindBody);
        body->open(QIODevice::ReadOnly);

        QNetworkReply* reply = m_netMgr->sendCustomRequest(req, QByteArrayLiteral("PROPFIND"), body);
        body->setParent(reply);

        connect(reply, &QNetworkReply::finished, this, [reply, dirUrl, cb = std::move(cb)]() {
            reply->deleteLater();
            ListVaultsResult res;
            res.httpStatus = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            const QByteArray payload = reply->readAll();
            if (res.httpStatus == 401 || res.httpStatus == 403) {
                res.authExpired = true;
                res.error = tr("WebDAV authentication failed (HTTP %1).").arg(res.httpStatus);
            } else if (res.httpStatus == 207 || res.httpStatus == 200) {
                res.ok = true;
                QXmlStreamReader reader(payload);
                bool inResponse = false;
                bool inPropstat = false;
                bool okPropstat = false;
                QString curHref;
                QString curEtag;
                qint64 curSize = 0;
                QDateTime curModified;
                while (!reader.atEnd()) {
                    reader.readNext();
                    if (reader.isStartElement()) {
                        const QString local = reader.name().toString().toLower();
                        if (local == QLatin1String("response")) {
                            inResponse = true;
                            inPropstat = false;
                            okPropstat = false;
                            curHref.clear();
                            curEtag.clear();
                            curSize = 0;
                            curModified = {};
                        } else if (inResponse && local == QLatin1String("href")) {
                            curHref = reader.readElementText().trimmed();
                        } else if (inResponse && local == QLatin1String("propstat")) {
                            inPropstat = true;
                            okPropstat = true;
                        } else if (inPropstat && local == QLatin1String("status")) {
                            if (!reader.readElementText().contains(QLatin1String(" 200 "))) {
                                okPropstat = false;
                            }
                        } else if (okPropstat && local == QLatin1String("getetag")) {
                            curEtag = normalizeEtag(reader.readElementText());
                        } else if (okPropstat && local == QLatin1String("getcontentlength")) {
                            curSize = reader.readElementText().trimmed().toLongLong();
                        } else if (okPropstat && local == QLatin1String("getlastmodified")) {
                            const QString text = reader.readElementText().trimmed();
                            QDateTime dt = QDateTime::fromString(text, Qt::RFC2822Date);
                            if (!dt.isValid()) {
                                dt = QDateTime::fromString(text, Qt::ISODate);
                            }
                            curModified = dt.toUTC();
                        }
                    } else if (reader.isEndElement()) {
                        const QString local = reader.name().toString().toLower();
                        if (local == QLatin1String("propstat")) {
                            inPropstat = false;
                            okPropstat = false;
                        } else if (local == QLatin1String("response") && inResponse) {
                            inResponse = false;
                            const QUrl hrefUrl = dirUrl.resolved(QUrl(curHref));
                            const QString decodedPath = QUrl::fromPercentEncoding(hrefUrl.path().toUtf8());
                            const QString fileName = QFileInfo(decodedPath).fileName();
                            if (fileName.endsWith(QLatin1String(".kdbx"), Qt::CaseInsensitive)) {
                                RemoteVaultInfo info;
                                info.fileName = fileName;
                                info.remotePath = fileName;
                                info.sizeBytes = curSize;
                                info.modifiedAtUtc = curModified;
                                info.etagOrRev = curEtag;
                                res.vaults.append(info);
                            }
                        }
                    }
                }
                std::sort(res.vaults.begin(),
                          res.vaults.end(),
                          [](const RemoteVaultInfo& a, const RemoteVaultInfo& b) {
                              return a.modifiedAtUtc > b.modifiedAtUtc;
                          });
            } else {
                res.networkOffline = isNetworkOfflineError(reply->error());
                res.error = tr("Could not list WebDAV vaults (HTTP %1): %2")
                                .arg(res.httpStatus)
                                .arg(reply->errorString());
            }
            if (cb) {
                cb(res);
            }
        });
    }
} // namespace Qafl::Cloud
