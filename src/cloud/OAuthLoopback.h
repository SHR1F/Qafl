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

#ifndef QAFL_CLOUD_OAUTHLOOPBACK_H
#define QAFL_CLOUD_OAUTHLOOPBACK_H

#include "CloudSyncTypes.h"

#include <QByteArray>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <QUrl>

class QNetworkAccessManager;
class QTcpServer;

namespace Qafl::Cloud
{
    struct OAuthEndpointConfig
    {
        QUrl authorizeUrl;
        QUrl tokenUrl;
        QString clientId;
        QByteArray clientSecret; // Optional for desktop providers that require a public-app secret
        QString scope;
        QString extraAuthorizeParams; // Optional e.g. "access_type=offline&prompt=consent"
        quint16 preferredLoopbackPort = 0; // Optional fixed 127.0.0.1 port (e.g. 53682 for Dropbox exact redirect URI)

        ~OAuthEndpointConfig()
        {
            scrubBytes(clientSecret);
        }
    };

    /**
     * RFC 8252 + RFC 7636 OAuth 2.0 Authorization Code + PKCE (S256) loopback flow.
     *
     * Security properties:
     * - Binds QTcpServer strictly to 127.0.0.1 (QHostAddress::LocalHost) on an ephemeral port.
     * - Uses 256-bit CSPRNG PKCE verifier and state token.
     * - Constant-time state verification.
     * - Single-request listener teardown + 180s inactivity timeout.
     * - Opens the system browser via QDesktopServices (never an embedded WebView).
     * - Scrubs code_verifier and state in memory upon completion or destruction.
     */
    class OAuthLoopback : public QObject
    {
        Q_OBJECT

    public:
        explicit OAuthLoopback(QNetworkAccessManager* netMgr, QObject* parent = nullptr);
        ~OAuthLoopback() override;

        void setTimeoutMs(int timeoutMs);
        void setAutoOpenBrowser(bool enabled);

        bool startAuthorization(const OAuthEndpointConfig& config, QString* errorOut = nullptr);
        void cancel();

        QUrl authorizationUrl() const;
        QUrl redirectUri() const;
        quint16 listenPort() const;
        QByteArray stateToken() const;
        QByteArray codeVerifier() const;
        QByteArray codeChallenge() const;

        static QByteArray generateBase64UrlRandom(int byteCount = 32);
        static QByteArray computeS256Challenge(const QByteArray& verifier);

        // retryLater is true when the sign-in itself was not refused: the server could not be reached
        // or is having trouble, so the saved refresh token is still good and a later try can work.
        static void refreshAccessToken(
            QNetworkAccessManager* netMgr,
            const OAuthEndpointConfig& config,
            const QByteArray& refreshToken,
            std::function<void(bool ok, const OAuthTokenSet& tokens, const QString& error, bool retryLater)> cb);

    signals:
        void authorizationReady(const QUrl& authUrl);
        void completed(const Qafl::Cloud::OAuthTokenSet& tokens);
        void failed(const QString& error);

    private slots:
        void onNewConnection();
        void onTimeout();

    private:
        void shutdownServer();
        void exchangeCodeForTokens(const QByteArray& code);
        void wipeEphemeralSecrets();
        static bool parseTokenResponse(const QByteArray& body,
                                       const QByteArray& fallbackRefreshToken,
                                       OAuthTokenSet& outTokens,
                                       QString& errorOut);

        QPointer<QNetworkAccessManager> m_netMgr;
        QPointer<QTcpServer> m_server;
        QTimer m_timeoutTimer;
        OAuthEndpointConfig m_config;
        QUrl m_authUrl;
        QUrl m_redirectUri;
        QByteArray m_state;
        QByteArray m_codeVerifier;
        QByteArray m_codeChallenge;
        int m_timeoutMs = 180000;
        bool m_autoOpenBrowser = true;
        bool m_handledCallback = false;
    };
} // namespace Qafl::Cloud

#endif // QAFL_CLOUD_OAUTHLOOPBACK_H
