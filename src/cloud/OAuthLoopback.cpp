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

#include "OAuthLoopback.h"

#include "ICloudProvider.h"

#include <QCryptographicHash>
#include <QDesktopServices>
#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QRandomGenerator>
#include <QScopeGuard>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrlQuery>

#include <memory>

namespace Qafl::Cloud
{
    namespace
    {
        QByteArray makeHttpHtmlResponse(int statusCode, const QByteArray& statusText, const QByteArray& bodyHtml)
        {
            QByteArray resp;
            resp.append("HTTP/1.1 ");
            resp.append(QByteArray::number(statusCode));
            resp.append(' ');
            resp.append(statusText);
            resp.append("\r\n"
                        "Content-Type: text/html; charset=utf-8\r\n"
                        "Cache-Control: no-store\r\n"
                        "Pragma: no-cache\r\n"
                        "X-Content-Type-Options: nosniff\r\n"
                        "Connection: close\r\n"
                        "Content-Length: ");
            resp.append(QByteArray::number(bodyHtml.size()));
            resp.append("\r\n\r\n");
            resp.append(bodyHtml);
            return resp;
        }

        void sendHttpAndClose(QTcpSocket* socket, const QByteArray& response)
        {
            if (!socket) {
                return;
            }
            socket->write(response);
            socket->flush();
            const auto finishClose = [sock = QPointer<QTcpSocket>(socket)]() {
                if (!sock) {
                    return;
                }
                if (sock->state() != QAbstractSocket::UnconnectedState) {
                    sock->disconnectFromHost();
                }
            };
            if (socket->bytesToWrite() == 0) {
                QTimer::singleShot(120, socket, finishClose);
            } else {
                QObject::connect(socket, &QTcpSocket::bytesWritten, socket, [socket, finishClose](qint64) {
                    if (socket->bytesToWrite() == 0) {
                        QTimer::singleShot(80, socket, finishClose);
                    }
                });
                QTimer::singleShot(2000, socket, finishClose);
            }
        }

        QString extractOAuthErrorDetail(const QByteArray& payload)
        {
            const QJsonDocument doc = QJsonDocument::fromJson(payload);
            if (!doc.isObject()) {
                return {};
            }
            const QJsonObject obj = doc.object();
            const QString code = obj.value(QStringLiteral("error")).toString().trimmed();
            const QString desc = obj.value(QStringLiteral("error_description")).toString().trimmed();
            if (!code.isEmpty() && !desc.isEmpty()) {
                return QStringLiteral("%1: %2").arg(code, desc);
            }
            return !desc.isEmpty() ? desc : code;
        }
    } // namespace

    OAuthLoopback::OAuthLoopback(QNetworkAccessManager* netMgr, QObject* parent)
        : QObject(parent)
        , m_netMgr(netMgr)
    {
        m_timeoutTimer.setSingleShot(true);
        connect(&m_timeoutTimer, &QTimer::timeout, this, &OAuthLoopback::onTimeout);
    }

    OAuthLoopback::~OAuthLoopback()
    {
        cancel();
    }

    void OAuthLoopback::setTimeoutMs(int timeoutMs)
    {
        m_timeoutMs = qMax(1000, timeoutMs);
    }

    void OAuthLoopback::setAutoOpenBrowser(bool enabled)
    {
        m_autoOpenBrowser = enabled;
    }

    QByteArray OAuthLoopback::generateBase64UrlRandom(int byteCount)
    {
        const int clamped = qBound(16, byteCount, 128);
        QByteArray raw(clamped, '\0');
        auto* rng = QRandomGenerator::system();
        for (int i = 0; i < clamped; i += 4) {
            const quint32 word = rng->generate();
            const int take = qMin(4, clamped - i);
            for (int b = 0; b < take; ++b) {
                raw[i + b] = static_cast<char>((word >> (b * 8)) & 0xFFU);
            }
        }
        const QByteArray encoded = raw.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
        scrubBytes(raw);
        return encoded;
    }

    QByteArray OAuthLoopback::computeS256Challenge(const QByteArray& verifier)
    {
        const QByteArray digest = QCryptographicHash::hash(verifier, QCryptographicHash::Sha256);
        return digest.toBase64(QByteArray::Base64UrlEncoding | QByteArray::OmitTrailingEquals);
    }

    bool OAuthLoopback::startAuthorization(const OAuthEndpointConfig& config, QString* errorOut)
    {
        cancel();

        if (!m_netMgr) {
            if (errorOut) {
                *errorOut = tr("Network manager is unavailable.");
            }
            return false;
        }
        if (config.clientId.trimmed().isEmpty()) {
            if (errorOut) {
                *errorOut = tr("OAuth Client ID is not configured for this provider.");
            }
            return false;
        }
        if (!isSafeHttpsEndpoint(config.authorizeUrl, false, true)
            || !isSafeHttpsEndpoint(config.tokenUrl, false, true)) {
            if (errorOut) {
                *errorOut = tr("OAuth endpoints must use HTTPS.");
            }
            return false;
        }

        m_server = new QTcpServer(this);
        bool listening = false;
        if (config.preferredLoopbackPort != 0) {
            listening = m_server->listen(QHostAddress::LocalHost, config.preferredLoopbackPort);
        }
        if (!listening) {
            listening = m_server->listen(QHostAddress::LocalHost, 0);
        }
        if (!listening) {
            if (errorOut) {
                *errorOut = tr("Could not start local OAuth listener: %1").arg(m_server->errorString());
            }
            shutdownServer();
            return false;
        }
        connect(m_server, &QTcpServer::newConnection, this, &OAuthLoopback::onNewConnection);

        m_config.authorizeUrl = config.authorizeUrl;
        m_config.tokenUrl = config.tokenUrl;
        m_config.clientId = config.clientId.trimmed();
        m_config.clientSecret = config.clientSecret;
        m_config.scope = config.scope;
        m_config.extraAuthorizeParams = config.extraAuthorizeParams;
        m_config.preferredLoopbackPort = config.preferredLoopbackPort;

        m_handledCallback = false;
        m_state = generateBase64UrlRandom(32);
        m_codeVerifier = generateBase64UrlRandom(32);
        m_codeChallenge = computeS256Challenge(m_codeVerifier);

        m_redirectUri = QUrl(QStringLiteral("http://127.0.0.1:%1/callback").arg(m_server->serverPort()));

        QUrl authUrl = m_config.authorizeUrl;
        QUrlQuery query(authUrl);
        query.addQueryItem(QStringLiteral("response_type"), QStringLiteral("code"));
        query.addQueryItem(QStringLiteral("client_id"), m_config.clientId);
        query.addQueryItem(QStringLiteral("redirect_uri"), m_redirectUri.toString());
        if (!m_config.scope.isEmpty()) {
            query.addQueryItem(QStringLiteral("scope"), m_config.scope);
        }
        query.addQueryItem(QStringLiteral("state"), QString::fromLatin1(m_state));
        query.addQueryItem(QStringLiteral("code_challenge"), QString::fromLatin1(m_codeChallenge));
        query.addQueryItem(QStringLiteral("code_challenge_method"), QStringLiteral("S256"));
        if (!m_config.extraAuthorizeParams.isEmpty()) {
            const QUrlQuery extra(m_config.extraAuthorizeParams);
            const auto items = extra.queryItems(QUrl::FullyDecoded);
            for (const auto& pair : items) {
                query.addQueryItem(pair.first, pair.second);
            }
        }
        authUrl.setQuery(query);
        m_authUrl = authUrl;

        m_timeoutTimer.start(m_timeoutMs);
        emit authorizationReady(m_authUrl);

        if (m_autoOpenBrowser) {
            if (!QDesktopServices::openUrl(m_authUrl)) {
                if (errorOut) {
                    *errorOut = tr("Could not open your web browser to sign in.");
                }
                cancel();
                return false;
            }
        }
        return true;
    }

    void OAuthLoopback::cancel()
    {
        m_timeoutTimer.stop();
        shutdownServer();
        wipeEphemeralSecrets();
    }

    QUrl OAuthLoopback::authorizationUrl() const
    {
        return m_authUrl;
    }

    QUrl OAuthLoopback::redirectUri() const
    {
        return m_redirectUri;
    }

    quint16 OAuthLoopback::listenPort() const
    {
        return m_server ? m_server->serverPort() : 0;
    }

    QByteArray OAuthLoopback::stateToken() const
    {
        return m_state;
    }

    QByteArray OAuthLoopback::codeVerifier() const
    {
        return m_codeVerifier;
    }

    QByteArray OAuthLoopback::codeChallenge() const
    {
        return m_codeChallenge;
    }

    void OAuthLoopback::shutdownServer()
    {
        if (m_server) {
            m_server->close();
            m_server->deleteLater();
            m_server = nullptr;
        }
    }

    void OAuthLoopback::wipeEphemeralSecrets()
    {
        scrubBytes(m_state);
        scrubBytes(m_codeVerifier);
        scrubBytes(m_codeChallenge);
        scrubBytes(m_config.clientSecret);
    }

    void OAuthLoopback::onTimeout()
    {
        if (m_handledCallback) {
            return;
        }
        shutdownServer();
        wipeEphemeralSecrets();
        emit failed(tr("Sign-in timed out before the browser completed authorization."));
    }

    void OAuthLoopback::onNewConnection()
    {
        while (m_server && m_server->hasPendingConnections()) {
            QTcpSocket* socket = m_server->nextPendingConnection();
            if (!socket) {
                continue;
            }

            // Detach socket from m_server so closing/deleting m_server never aborts the active HTTP response.
            socket->setParent(this);

            // Reject non-loopback peers defensively.
            if (!socket->peerAddress().isLoopback()) {
                socket->abort();
                socket->deleteLater();
                continue;
            }

            auto buffer = std::make_shared<QByteArray>();
            auto responded = std::make_shared<bool>(false);
            connect(socket, &QTcpSocket::readyRead, this, [this, socket, buffer, responded]() {
                if (*responded) {
                    return;
                }
                if (m_handledCallback) {
                    *responded = true;
                    sendHttpAndClose(socket,
                                     makeHttpHtmlResponse(
                                         200,
                                         QByteArrayLiteral("OK"),
                                         QByteArrayLiteral("<!doctype html><html><body style=\"font-family:system-ui,sans-serif;padding:24px\">"
                                                           "<h2>Connected to Qafl</h2>"
                                                           "<p>You can close this tab and return to Qafl.</p></body></html>")));
                    return;
                }
                buffer->append(socket->read(16384));
                if (buffer->size() > 16384) {
                    *responded = true;
                    sendHttpAndClose(socket,
                                     makeHttpHtmlResponse(
                                         413,
                                         QByteArrayLiteral("Payload Too Large"),
                                         QByteArrayLiteral("<html><body>Request too large.</body></html>")));
                    return;
                }
                // Wait for the full HTTP header block (\r\n\r\n) so chunked browser requests never cause TCP RST.
                const qsizetype headerEnd = buffer->indexOf("\r\n\r\n");
                if (headerEnd < 0) {
                    return;
                }
                const qsizetype lineEnd = buffer->indexOf("\r\n");
                if (lineEnd < 0) {
                    return;
                }

                const QByteArray requestLine = buffer->left(lineEnd);
                const QList<QByteArray> parts = requestLine.split(' ');
                if (parts.size() < 2 || parts.at(0) != "GET") {
                    *responded = true;
                    sendHttpAndClose(socket,
                                     makeHttpHtmlResponse(
                                         405,
                                         QByteArrayLiteral("Method Not Allowed"),
                                         QByteArrayLiteral("<html><body>Method not allowed.</body></html>")));
                    return;
                }

                const QUrl targetUrl(QStringLiteral("http://127.0.0.1") + QString::fromLatin1(parts.at(1)));
                const QString reqPath = targetUrl.path();
                if (reqPath == QLatin1String("/favicon.ico")) {
                    *responded = true;
                    sendHttpAndClose(socket,
                                     QByteArrayLiteral("HTTP/1.1 204 No Content\r\nConnection: close\r\nContent-Length: 0\r\n\r\n"));
                    return;
                }
                if (reqPath != QLatin1String("/callback") && reqPath != QLatin1String("/")) {
                    // Ignore extraneous browser probes without tearing down the callback listener.
                    *responded = true;
                    sendHttpAndClose(socket,
                                     makeHttpHtmlResponse(
                                         404,
                                         QByteArrayLiteral("Not Found"),
                                         QByteArrayLiteral("<html><body>Not found.</body></html>")));
                    return;
                }

                // Single-request teardown on the actual /callback route (socket stays alive detached from m_server).
                *responded = true;
                m_handledCallback = true;
                m_timeoutTimer.stop();
                shutdownServer();

                const QUrlQuery query(targetUrl);
                const QString oauthErr = query.queryItemValue(QStringLiteral("error"), QUrl::FullyDecoded);
                const QByteArray returnedState =
                    query.queryItemValue(QStringLiteral("state"), QUrl::FullyDecoded).toLatin1();
                QByteArray code = query.queryItemValue(QStringLiteral("code"), QUrl::FullyDecoded).toLatin1();
                const auto wipeCode = qScopeGuard([&code] { scrubBytes(code); });

                if (!oauthErr.isEmpty()) {
                    sendHttpAndClose(socket,
                                     makeHttpHtmlResponse(
                                         200,
                                         QByteArrayLiteral("OK"),
                                         QByteArrayLiteral("<!doctype html><html><body style=\"font-family:system-ui,sans-serif;padding:24px\">"
                                                           "<h2>Authorization canceled</h2>"
                                                           "<p>You can close this tab and return to Qafl.</p></body></html>")));
                    wipeEphemeralSecrets();
                    emit failed(tr("Cloud sign-in was declined: %1").arg(oauthErr));
                    return;
                }

                if (m_state.isEmpty() || !constantTimeEqual(returnedState, m_state)) {
                    sendHttpAndClose(socket,
                                     makeHttpHtmlResponse(
                                         400,
                                         QByteArrayLiteral("Bad Request"),
                                         QByteArrayLiteral("<!doctype html><html><body style=\"font-family:system-ui,sans-serif;padding:24px\">"
                                                           "<h2>Invalid sign-in state</h2>"
                                                           "<p>Please restart sign-in from Qafl.</p></body></html>")));
                    wipeEphemeralSecrets();
                    emit failed(tr("OAuth state verification failed."));
                    return;
                }

                if (code.isEmpty()) {
                    sendHttpAndClose(socket,
                                     makeHttpHtmlResponse(
                                         400,
                                         QByteArrayLiteral("Bad Request"),
                                         QByteArrayLiteral("<!doctype html><html><body style=\"font-family:system-ui,sans-serif;padding:24px\">"
                                                           "<h2>Missing authorization code</h2></body></html>")));
                    wipeEphemeralSecrets();
                    emit failed(tr("OAuth provider did not return an authorization code."));
                    return;
                }

                sendHttpAndClose(socket,
                                 makeHttpHtmlResponse(
                                     200,
                                     QByteArrayLiteral("OK"),
                                     QByteArrayLiteral("<!doctype html><html><body style=\"font-family:system-ui,sans-serif;padding:32px;max-width:480px;margin:auto\">"
                                                       "<h2>Connected to Qafl</h2>"
                                                       "<p>Sign-in succeeded. You can close this tab and return to Qafl.</p></body></html>")));

                exchangeCodeForTokens(code);
            });
            connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
        }
    }

    void OAuthLoopback::exchangeCodeForTokens(const QByteArray& code)
    {
        if (!m_netMgr) {
            wipeEphemeralSecrets();
            emit failed(tr("Network manager is unavailable."));
            return;
        }

        QUrlQuery form;
        form.addQueryItem(QStringLiteral("grant_type"), QStringLiteral("authorization_code"));
        form.addQueryItem(QStringLiteral("code"), QString::fromLatin1(code));
        form.addQueryItem(QStringLiteral("redirect_uri"), m_redirectUri.toString());
        form.addQueryItem(QStringLiteral("client_id"), m_config.clientId);
        form.addQueryItem(QStringLiteral("code_verifier"), QString::fromLatin1(m_codeVerifier));
        if (!m_config.clientSecret.isEmpty()) {
            form.addQueryItem(QStringLiteral("client_secret"), QString::fromLatin1(m_config.clientSecret));
        }

        QByteArray body = form.toString(QUrl::FullyEncoded).toUtf8();
        const auto wipeBody = qScopeGuard([&body] { scrubBytes(body); });

        QNetworkRequest req(m_config.tokenUrl);
        req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
        req.setRawHeader(QByteArrayLiteral("Accept"), QByteArrayLiteral("application/json"));
        req.setTransferTimeout(30000);

        QNetworkReply* reply = m_netMgr->post(req, body);
        connect(reply, &QNetworkReply::finished, this, [this, reply]() {
            reply->deleteLater();
            QByteArray payload = reply->readAll();
            const auto wipePayload = qScopeGuard([&payload] { scrubBytes(payload); });
            const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            QByteArray savedSecret = m_config.clientSecret;
            const auto wipeSavedSecret = qScopeGuard([&savedSecret] { scrubBytes(savedSecret); });

            wipeEphemeralSecrets();

            if (reply->error() != QNetworkReply::NoError || status < 200 || status >= 300) {
                const QString oauthDetail = extractOAuthErrorDetail(payload);
                const QString msg = oauthDetail.isEmpty() ? reply->errorString() : oauthDetail;
                emit failed(tr("Token exchange failed (HTTP %1): %2").arg(status).arg(msg));
                return;
            }

            OAuthTokenSet tokens;
            QString parseErr;
            if (!parseTokenResponse(payload, {}, tokens, parseErr)) {
                emit failed(parseErr);
                return;
            }
            tokens.clientSecret = savedSecret;
            emit completed(tokens);
        });
    }

    void OAuthLoopback::refreshAccessToken(
        QNetworkAccessManager* netMgr,
        const OAuthEndpointConfig& config,
        const QByteArray& refreshToken,
        std::function<void(bool ok, const OAuthTokenSet& tokens, const QString& error, bool retryLater)> cb)
    {
        if (!netMgr || refreshToken.isEmpty() || !isSafeHttpsEndpoint(config.tokenUrl, false, true)) {
            if (cb) {
                cb(false, {}, QObject::tr("Cannot refresh token: invalid endpoint or missing refresh token."), false);
            }
            return;
        }

        QUrlQuery form;
        form.addQueryItem(QStringLiteral("grant_type"), QStringLiteral("refresh_token"));
        form.addQueryItem(QStringLiteral("refresh_token"), QString::fromLatin1(refreshToken));
        form.addQueryItem(QStringLiteral("client_id"), config.clientId.trimmed());
        if (!config.clientSecret.isEmpty()) {
            form.addQueryItem(QStringLiteral("client_secret"), QString::fromLatin1(config.clientSecret));
        }

        QByteArray body = form.toString(QUrl::FullyEncoded).toUtf8();
        const auto wipeBody = qScopeGuard([&body] { scrubBytes(body); });

        QNetworkRequest req(config.tokenUrl);
        req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/x-www-form-urlencoded"));
        req.setRawHeader(QByteArrayLiteral("Accept"), QByteArrayLiteral("application/json"));
        req.setTransferTimeout(30000);

        QNetworkReply* reply = netMgr->post(req, body);
        QByteArray savedSecret = config.clientSecret;
        QObject::connect(
            reply, &QNetworkReply::finished, reply, [reply, refreshToken, savedSecret, cb = std::move(cb)]() mutable {
                reply->deleteLater();
                const auto wipeSavedSecret = qScopeGuard([&savedSecret] { scrubBytes(savedSecret); });
                QByteArray payload = reply->readAll();
                const auto wipePayload = qScopeGuard([&payload] { scrubBytes(payload); });
                const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();

                if (reply->error() != QNetworkReply::NoError || status < 200 || status >= 300) {
                    const QString oauthDetail = extractOAuthErrorDetail(payload);
                    const QString msg = oauthDetail.isEmpty() ? reply->errorString() : oauthDetail;
                    // No HTTP status means no answer at all (offline, DNS, timeout, TLS).
                    const bool retryLater = status == 0 || status == 429 || status >= 500;
                    if (cb) {
                        cb(false,
                           {},
                           QObject::tr("Token refresh failed (HTTP %1): %2").arg(status).arg(msg),
                           retryLater);
                    }
                    return;
                }

                OAuthTokenSet tokens;
                QString parseErr;
                if (!parseTokenResponse(payload, refreshToken, tokens, parseErr)) {
                    if (cb) {
                        cb(false, {}, parseErr, false);
                    }
                    return;
                }
                tokens.clientSecret = savedSecret;
                if (cb) {
                    cb(true, tokens, {}, false);
                }
            });
    }

    bool OAuthLoopback::parseTokenResponse(const QByteArray& body,
                                           const QByteArray& fallbackRefreshToken,
                                           OAuthTokenSet& outTokens,
                                           QString& errorOut)
    {
        QJsonParseError err{};
        const QJsonDocument doc = QJsonDocument::fromJson(body, &err);
        if (err.error != QJsonParseError::NoError || !doc.isObject()) {
            errorOut = QObject::tr("Invalid JSON in OAuth token response.");
            return false;
        }

        const QJsonObject obj = doc.object();
        const QByteArray access = obj.value(QStringLiteral("access_token")).toString().toUtf8();
        if (access.isEmpty()) {
            errorOut = QObject::tr("OAuth response did not include an access token.");
            return false;
        }

        outTokens.accessToken = access;
        const QByteArray refresh = obj.value(QStringLiteral("refresh_token")).toString().toUtf8();
        outTokens.refreshToken = refresh.isEmpty() ? fallbackRefreshToken : refresh;
        outTokens.tokenType = obj.value(QStringLiteral("token_type")).toString(QStringLiteral("Bearer"));
        outTokens.scope = obj.value(QStringLiteral("scope")).toString();

        const qint64 expiresIn = obj.value(QStringLiteral("expires_in")).toInteger(0);
        if (expiresIn > 0) {
            outTokens.expiresAtUtc = QDateTime::currentDateTimeUtc().addSecs(expiresIn);
        }
        return true;
    }
} // namespace Qafl::Cloud
