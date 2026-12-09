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

#include "gui/qafl/updater/QaflUpdater.h"
#include "gui/qafl/updater/QaflReleaseKey.h"
#include "gui/qafl/updater/QaflReleaseSignature.h"

#include <botan/auto_rng.h>
#include <botan/ed25519.h>
#include <botan/pubkey.h>

#include <QCryptographicHash>
#include <QFile>
#include <QLabel>
#include <QPushButton>
#include <QHash>
#include <QHostAddress>
#include <QPointer>
#include <QRegularExpression>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

#include <algorithm>

namespace
{
    // One Ed25519 key pair for the whole run; its public key is installed as the
    // trusted release key in initTestCase, and the local server signs with it.
    struct TestReleaseKey
    {
        Botan::AutoSeeded_RNG rng;
        Botan::Ed25519_PrivateKey privateKey{rng};

        QByteArray publicKeyBase64()
        {
            const auto raw = privateKey.raw_public_key_bits();
            return QByteArray(reinterpret_cast<const char*>(raw.data()), static_cast<qsizetype>(raw.size())).toBase64();
        }

        QByteArray signBase64(const QByteArray& data)
        {
            Botan::PK_Signer signer(privateKey, rng, "Pure");
            signer.update(reinterpret_cast<const uint8_t*>(data.constData()), static_cast<size_t>(data.size()));
            const std::vector<uint8_t> sig = signer.signature(rng);
            return QByteArray(reinterpret_cast<const char*>(sig.data()), static_cast<qsizetype>(sig.size())).toBase64();
        }
    };

    TestReleaseKey& testReleaseKey()
    {
        static TestReleaseKey key;
        return key;
    }

    class LocalHttpRangeServer final : public QTcpServer
    {
    public:
        enum class Mode
        {
            Parallel206,
            NoRangesFallback,
            IgnoreRangeReturn200,
            UnsafeRedirect,
            TamperedChunk,
            SlowDelayedChunks,
            SlowFirstRangeChunkForHedge,
        };

        explicit LocalHttpRangeServer(const QByteArray& payload, const QString& installerName, Mode mode)
            : m_payload(payload)
            , m_installerName(installerName)
            , m_mode(mode)
        {
            const QByteArray digest = QCryptographicHash::hash(payload, QCryptographicHash::Sha256).toHex();
            m_checksumsBody = digest + "  " + installerName.toUtf8() + "\n";
            m_signatureBody = testReleaseKey().signBase64(m_checksumsBody);

            connect(this, &QTcpServer::newConnection, this, [this] {
                while (QTcpSocket* sock = nextPendingConnection()) {
                    m_activeSockets.insert(sock);
                    m_maxConcurrentSockets = (std::max)(m_maxConcurrentSockets, static_cast<int>(m_activeSockets.size()));
                    connect(sock, &QTcpSocket::readyRead, this, [this, sock] {
                        handleSocketRead(sock);
                    });
                    connect(sock, &QTcpSocket::disconnected, this, [this, sock] {
                        m_activeSockets.remove(sock);
                        m_buffers.remove(sock);
                        sock->deleteLater();
                    });
                }
            });
        }

        ~LocalHttpRangeServer() override
        {
            for (QTcpSocket* sock : std::as_const(m_activeSockets)) {
                sock->disconnect(this);
                sock->close();
                sock->deleteLater();
            }
            m_activeSockets.clear();
            m_buffers.clear();
        }

        QUrl checksumsUrl() const
        {
            return QUrl(QStringLiteral("http://127.0.0.1:%1/SHA256SUMS.txt").arg(serverPort()));
        }

        QUrl checksumsSignatureUrl() const
        {
            return QUrl(QStringLiteral("http://127.0.0.1:%1/SHA256SUMS.txt.sig").arg(serverPort()));
        }

        // Empty body = respond 404 (signature missing from the release).
        void setSignatureBody(const QByteArray& body)
        {
            m_signatureBody = body;
        }

        QUrl installerUrl() const
        {
            return QUrl(QStringLiteral("http://127.0.0.1:%1/redirect-to-cdn/%2").arg(serverPort()).arg(m_installerName));
        }

        void setRetryFaultOffset(qint64 offset, int failures)
        {
            m_retryFaultOffset = offset;
            m_retryFailuresRemaining = failures;
        }

        void setDropFaultOffset(qint64 offset, int drops)
        {
            m_dropFaultOffset = offset;
            m_dropFailuresRemaining = drops;
        }

        void setTamperOffset(qint64 offset)
        {
            m_tamperOffset = offset;
        }

        int maxConcurrentSockets() const
        {
            return m_maxConcurrentSockets;
        }

        int rangeRequestsServed() const
        {
            return m_rangeRequestsServed;
        }

        int fullGetRequestsServed() const
        {
            return m_fullGetRequestsServed;
        }

    private:
        void handleSocketRead(QTcpSocket* sock)
        {
            QByteArray& buf = m_buffers[sock];
            buf.append(sock->readAll());

            while (sock->state() == QAbstractSocket::ConnectedState) {
                const int headerEnd = buf.indexOf("\r\n\r\n");
                if (headerEnd < 0) {
                    break;
                }
                const QByteArray rawHeaders = buf.left(headerEnd);
                buf.remove(0, headerEnd + 4);

                const QList<QByteArray> lines = rawHeaders.split('\n');
                if (lines.isEmpty()) {
                    sock->close();
                    break;
                }
                const QList<QByteArray> reqParts = lines.first().trimmed().split(' ');
                if (reqParts.size() < 2) {
                    sock->close();
                    break;
                }
                const QByteArray method = reqParts[0].trimmed().toUpper();
                const QByteArray path = reqParts[1].trimmed();

                qint64 rangeStart = -1;
                qint64 rangeEnd = -1;
                static const QRegularExpression rangeRe(QStringLiteral("^bytes=(\\d+)-(\\d+)$"),
                                                        QRegularExpression::CaseInsensitiveOption);
                for (int i = 1; i < lines.size(); ++i) {
                    const QByteArray line = lines[i].trimmed();
                    const int colon = line.indexOf(':');
                    if (colon <= 0) {
                        continue;
                    }
                    const QByteArray name = line.left(colon).trimmed().toLower();
                    const QByteArray value = line.mid(colon + 1).trimmed();
                    if (name == "range") {
                        const auto m = rangeRe.match(QString::fromLatin1(value));
                        if (m.hasMatch()) {
                            rangeStart = m.captured(1).toLongLong();
                            rangeEnd = m.captured(2).toLongLong();
                        }
                    }
                }

                dispatchRequest(sock, method, path, rangeStart, rangeEnd);
            }
        }

        void dispatchRequest(QTcpSocket* sock,
                             const QByteArray& method,
                             const QByteArray& path,
                             qint64 rangeStart,
                             qint64 rangeEnd)
        {
            if (path == "/SHA256SUMS.txt.sig") {
                const QByteArray resp = m_signatureBody.isEmpty()
                                            ? QByteArrayLiteral("HTTP/1.1 404 Not Found\r\n"
                                                                "Content-Length: 0\r\n"
                                                                "Connection: keep-alive\r\n\r\n")
                                            : "HTTP/1.1 200 OK\r\n"
                                              "Content-Type: text/plain\r\n"
                                              "Content-Length: "
                                                  + QByteArray::number(m_signatureBody.size())
                                                  + "\r\n"
                                                    "Connection: keep-alive\r\n\r\n"
                                                  + m_signatureBody;
                sock->write(resp);
                sock->flush();
                return;
            }

            if (path == "/SHA256SUMS.txt") {
                const QByteArray resp = "HTTP/1.1 200 OK\r\n"
                                        "Content-Type: text/plain\r\n"
                                        "Content-Length: "
                                        + QByteArray::number(m_checksumsBody.size())
                                        + "\r\n"
                                          "Connection: keep-alive\r\n\r\n"
                                        + m_checksumsBody;
                sock->write(resp);
                sock->flush();
                return;
            }

            if (path.startsWith("/redirect-to-cdn/")) {
                const QByteArray target =
                    (m_mode == Mode::UnsafeRedirect)
                        ? QByteArrayLiteral("https://evil.example/Qafl-Setup-1.2.1-x64.exe")
                        : QByteArray("http://127.0.0.1:") + QByteArray::number(serverPort()) + "/cdn/"
                              + m_installerName.toUtf8();
                const QByteArray resp = "HTTP/1.1 302 Found\r\n"
                                        "Location: "
                                        + target
                                        + "\r\n"
                                          "Content-Length: 0\r\n"
                                          "Connection: keep-alive\r\n\r\n";
                sock->write(resp);
                sock->flush();
                return;
            }

            if (path.startsWith("/cdn/")) {
                if (method == "HEAD") {
                    QByteArray resp = "HTTP/1.1 200 OK\r\n"
                                      "Content-Length: "
                                      + QByteArray::number(m_payload.size()) + "\r\n";
                    if (m_mode != Mode::NoRangesFallback) {
                        resp += "Accept-Ranges: bytes\r\n";
                    }
                    resp += "Connection: keep-alive\r\n\r\n";
                    sock->write(resp);
                    sock->flush();
                    return;
                }

                if (method == "GET" && rangeStart >= 0 && rangeEnd >= rangeStart && rangeEnd < m_payload.size()
                    && m_mode != Mode::IgnoreRangeReturn200 && m_mode != Mode::NoRangesFallback) {
                    if (m_retryFaultOffset >= 0 && rangeStart == m_retryFaultOffset && m_retryFailuresRemaining > 0) {
                        --m_retryFailuresRemaining;
                        const QByteArray err = "HTTP/1.1 503 Service Unavailable\r\n"
                                               "Content-Length: 0\r\n"
                                               "Connection: keep-alive\r\n\r\n";
                        sock->write(err);
                        sock->flush();
                        return;
                    }
                    if (m_dropFaultOffset >= 0 && rangeStart == m_dropFaultOffset && m_dropFailuresRemaining > 0) {
                        --m_dropFailuresRemaining;
                        const qint64 len = (rangeEnd - rangeStart) + 1;
                        const QByteArray partial = "HTTP/1.1 206 Partial Content\r\n"
                                                   "Content-Range: bytes "
                                                   + QByteArray::number(rangeStart) + "-" + QByteArray::number(rangeEnd)
                                                   + "/" + QByteArray::number(m_payload.size())
                                                   + "\r\n"
                                                     "Content-Length: "
                                                   + QByteArray::number(len)
                                                   + "\r\n"
                                                     "Connection: close\r\n\r\n"
                                                   + m_payload.mid(static_cast<int>(rangeStart), 8);
                        sock->write(partial);
                        sock->flush();
                        sock->disconnectFromHost();
                        return;
                    }

                    ++m_rangeRequestsServed;
                    QByteArray slice = m_payload.mid(static_cast<int>(rangeStart), static_cast<int>(rangeEnd - rangeStart + 1));
                    if (m_mode == Mode::TamperedChunk && rangeStart == m_tamperOffset && !slice.isEmpty()) {
                        slice[0] = static_cast<char>(slice[0] ^ 0xFF);
                    }
                    const QByteArray resp = "HTTP/1.1 206 Partial Content\r\n"
                                            "Content-Range: bytes "
                                            + QByteArray::number(rangeStart) + "-" + QByteArray::number(rangeEnd) + "/"
                                            + QByteArray::number(m_payload.size())
                                            + "\r\n"
                                              "Content-Length: "
                                            + QByteArray::number(slice.size())
                                            + "\r\n"
                                              "Connection: keep-alive\r\n\r\n"
                                            + slice;

                    const int delayMs = (m_mode == Mode::SlowDelayedChunks) ? 80 : 12;
                    QPointer<QTcpSocket> weakSock(sock);
                    if (m_mode == Mode::SlowFirstRangeChunkForHedge && rangeStart >= 0) {
                        const int attempt = ++m_offsetHits[rangeStart];
                        const int hedgedDelayMs = (attempt == 1) ? 9500 : 10;
                        QTimer::singleShot(hedgedDelayMs, sock, [weakSock, resp] {
                            if (weakSock && weakSock->state() == QAbstractSocket::ConnectedState) {
                                weakSock->write(resp);
                                weakSock->flush();
                            }
                        });
                        return;
                    }
                    QTimer::singleShot(delayMs, sock, [weakSock, resp] {
                        if (weakSock && weakSock->state() == QAbstractSocket::ConnectedState) {
                            weakSock->write(resp);
                            weakSock->flush();
                        }
                    });
                    return;
                }

                // Full 200 OK response
                ++m_fullGetRequestsServed;
                const QByteArray resp = "HTTP/1.1 200 OK\r\n"
                                        "Content-Length: "
                                        + QByteArray::number(m_payload.size())
                                        + "\r\n"
                                          "Connection: close\r\n\r\n"
                                        + m_payload;
                sock->write(resp);
                sock->flush();
                sock->disconnectFromHost();
                return;
            }

            sock->write("HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n");
            sock->flush();
            sock->disconnectFromHost();
        }

        QByteArray m_payload;
        QByteArray m_checksumsBody;
        QByteArray m_signatureBody;
        QString m_installerName;
        Mode m_mode;
        QSet<QTcpSocket*> m_activeSockets;
        QHash<QTcpSocket*, QByteArray> m_buffers;
        QHash<qint64, int> m_offsetHits;
        int m_maxConcurrentSockets = 0;
        int m_rangeRequestsServed = 0;
        int m_fullGetRequestsServed = 0;
        qint64 m_retryFaultOffset = -1;
        int m_retryFailuresRemaining = 0;
        qint64 m_dropFaultOffset = -1;
        int m_dropFailuresRemaining = 0;
        qint64 m_tamperOffset = -1;
    };

    QByteArray makeDeterministicPayload(qsizetype size)
    {
        QByteArray data(size, Qt::Uninitialized);
        for (qsizetype i = 0; i < size; ++i) {
            data[i] = static_cast<char>((i * 131 + 17) & 0xFF);
        }
        return data;
    }

    struct TestEd25519Vector
    {
        QByteArray sums;
        QByteArray signatureBase64;
        QByteArray publicKeyBase64;
    };

    TestEd25519Vector makeSignedSums(const QByteArray& sums)
    {
        Botan::AutoSeeded_RNG rng;
        Botan::Ed25519_PrivateKey privateKey(rng);
        const auto rawPublic = privateKey.raw_public_key_bits();
        Botan::PK_Signer signer(privateKey, rng, "Pure");
        signer.update(reinterpret_cast<const uint8_t*>(sums.constData()), static_cast<size_t>(sums.size()));
        const std::vector<uint8_t> signature = signer.signature(rng);
        TestEd25519Vector out;
        out.sums = sums;
        out.signatureBase64 =
            QByteArray::fromRawData(reinterpret_cast<const char*>(signature.data()), static_cast<qsizetype>(signature.size()))
                .toBase64();
        out.publicKeyBase64 =
            QByteArray::fromRawData(reinterpret_cast<const char*>(rawPublic.data()), static_cast<qsizetype>(rawPublic.size()))
                .toBase64();
        return out;
    }

    Qafl::Updater::ReleaseInfo makeLocalRelease(const LocalHttpRangeServer& server, const QString& name, qint64 size)
    {
        Qafl::Updater::ReleaseInfo info;
        info.version = QStringLiteral("1.2.1");
        info.tagName = QStringLiteral("v1.2.1");
        info.installerName = name;
        info.installerSize = size;
        info.installerUrl = server.installerUrl();
        info.checksumsUrl = server.checksumsUrl();
        info.checksumsSignatureUrl = server.checksumsSignatureUrl();
        info.htmlUrl = QUrl(QStringLiteral("https://github.com/SHR1F/Qafl/releases/tag/v1.2.1"));
        return info;
    }
} // namespace

class TestQaflUpdater : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        Qafl::Updater::setTrustedReleaseKeysForTesting({testReleaseKey().publicKeyBase64()});
    }

    void cleanup()
    {
        Qafl::Updater::setAllowLoopbackForTesting(false);
        Qafl::Updater::setChunkSizeForTesting(0);
        Qafl::Updater::setMaxParallelDownloadsForTesting(0);
    }

    void semverParsingAndComparison()
    {
        const auto v1 = Qafl::Updater::parseVersion(QStringLiteral("v1.2.3"));
        QVERIFY(v1.valid);
        QCOMPARE(v1.major, 1);
        QCOMPARE(v1.minor, 2);
        QCOMPARE(v1.patch, 3);
        QVERIFY(v1.prerelease.isEmpty());

        const auto beta1 = Qafl::Updater::parseVersion(QStringLiteral("0.1.0-beta.1"));
        QVERIFY(beta1.valid);
        QCOMPARE(beta1.prerelease, QStringLiteral("beta.1"));

        QVERIFY(!Qafl::Updater::parseVersion(QStringLiteral("not-a-version")).valid);
        QVERIFY(!Qafl::Updater::parseVersion(QStringLiteral("")).valid);

        QVERIFY(Qafl::Updater::isNewerVersion(QStringLiteral("0.1.0-beta.1"), QStringLiteral("0.1.0-beta.2")));
        QVERIFY(Qafl::Updater::isNewerVersion(QStringLiteral("0.1.0-beta.2"), QStringLiteral("0.1.0-beta.10")));
        QVERIFY(Qafl::Updater::isNewerVersion(QStringLiteral("0.1.0-beta.10"), QStringLiteral("0.1.0")));
        QVERIFY(Qafl::Updater::isNewerVersion(QStringLiteral("0.1.0"), QStringLiteral("v1.0.0")));
        QVERIFY(Qafl::Updater::isNewerVersion(QStringLiteral("2.8.0-qafl.1"), QStringLiteral("v2.8.0-qafl.2")));

        QVERIFY(!Qafl::Updater::isNewerVersion(QStringLiteral("1.0.0"), QStringLiteral("1.0.0")));
        QVERIFY(!Qafl::Updater::isNewerVersion(QStringLiteral("1.0.0"), QStringLiteral("1.0.0-beta.1")));
        QVERIFY(!Qafl::Updater::isNewerVersion(QStringLiteral("2.0.0"), QStringLiteral("1.9.9")));
        QVERIFY(!Qafl::Updater::isNewerVersion(QStringLiteral("1.0.0"), QStringLiteral("garbage")));
    }

    void httpsHostAllowlistEnforcement()
    {
        QVERIFY(Qafl::Updater::isAllowedDownloadUrl(QUrl(QStringLiteral("https://api.github.com/repos/SHR1F/Qafl/releases/latest"))));
        QVERIFY(Qafl::Updater::isAllowedDownloadUrl(QUrl(QStringLiteral("https://github.com/SHR1F/Qafl/releases/download/v1.0.0/Qafl-Setup-1.0.0-x64.exe"))));
        QVERIFY(Qafl::Updater::isAllowedDownloadUrl(QUrl(QStringLiteral("https://objects.githubusercontent.com/github-production-release-asset/123"))));
        QVERIFY(Qafl::Updater::isAllowedDownloadUrl(QUrl(QStringLiteral("https://release-assets.githubusercontent.com/abc"))));

        // Reject plaintext HTTP, spoofed subdomains, userinfo, non-443 ports, and arbitrary hosts.
        QVERIFY(!Qafl::Updater::isAllowedDownloadUrl(QUrl(QStringLiteral("http://github.com/SHR1F/Qafl/releases/download/v1.0.0/Qafl-Setup-1.0.0-x64.exe"))));
        QVERIFY(!Qafl::Updater::isAllowedDownloadUrl(QUrl(QStringLiteral("https://github.com.evil.example/Qafl-Setup-1.0.0-x64.exe"))));
        QVERIFY(!Qafl::Updater::isAllowedDownloadUrl(QUrl(QStringLiteral("https://evil.example/Qafl-Setup-1.0.0-x64.exe"))));
        QVERIFY(!Qafl::Updater::isAllowedDownloadUrl(QUrl(QStringLiteral("https://user@github.com/SHR1F/Qafl"))));
        QVERIFY(!Qafl::Updater::isAllowedDownloadUrl(QUrl(QStringLiteral("https://github.com:8443/SHR1F/Qafl"))));
        QVERIFY(!Qafl::Updater::isAllowedDownloadUrl(QUrl(QStringLiteral("file:///C:/Temp/Qafl-Setup-1.0.0-x64.exe"))));
    }

    void parseGitHubReleaseJsonValidAndRejectedCases()
    {
        const QByteArray validJson = QByteArrayLiteral(
            "{"
            "\"tag_name\": \"v1.2.0\","
            "\"draft\": false,"
            "\"prerelease\": false,"
            "\"html_url\": \"https://github.com/SHR1F/Qafl/releases/tag/v1.2.0\","
            "\"body\": \"## What's New\\n- Faster unlock\\n- Auto-updater\","
            "\"assets\": ["
            "{\"name\": \"Qafl-Setup-1.2.0-x64.exe\", \"size\": 42000000,"
            " \"browser_download_url\": \"https://github.com/SHR1F/Qafl/releases/download/v1.2.0/Qafl-Setup-1.2.0-x64.exe\"},"
            "{\"name\": \"Qafl-1.2.0-win64-portable.zip\", \"size\": 45000000,"
            " \"browser_download_url\": \"https://github.com/SHR1F/Qafl/releases/download/v1.2.0/Qafl-1.2.0-win64-portable.zip\"},"
            "{\"name\": \"SHA256SUMS.txt\", \"size\": 210,"
            " \"browser_download_url\": \"https://github.com/SHR1F/Qafl/releases/download/v1.2.0/SHA256SUMS.txt\"}"
            "]}");

        QString err;
        const auto info = Qafl::Updater::parseGitHubReleaseJson(validJson, false, &err);
        QVERIFY2(info.isValid(), qPrintable(err));
        QCOMPARE(info.tagName, QStringLiteral("v1.2.0"));
        QCOMPARE(info.version, QStringLiteral("1.2.0"));
        QCOMPARE(info.installerName, QStringLiteral("Qafl-Setup-1.2.0-x64.exe"));
        QCOMPARE(info.installerSize, qint64(42000000));
        QVERIFY(info.releaseNotes.contains(QStringLiteral("Faster unlock")));
        QVERIFY(Qafl::Updater::isAllowedDownloadUrl(info.installerUrl));
        QVERIFY(Qafl::Updater::isAllowedDownloadUrl(info.checksumsUrl));

        // Draft release must be rejected.
        QByteArray draftJson = validJson;
        draftJson.replace("\"draft\": false", "\"draft\": true");
        QVERIFY(!Qafl::Updater::parseGitHubReleaseJson(draftJson, true, &err).isValid());

        // Prerelease rejected when allowPrerelease == false, accepted when true.
        QByteArray preJson = validJson;
        preJson.replace("\"prerelease\": false", "\"prerelease\": true");
        QVERIFY(!Qafl::Updater::parseGitHubReleaseJson(preJson, false, &err).isValid());
        QVERIFY(Qafl::Updater::parseGitHubReleaseJson(preJson, true, &err).isValid());

        // Missing SHA256SUMS.txt must be rejected (mandatory verification).
        QByteArray noSumsJson = validJson;
        noSumsJson.replace("SHA256SUMS.txt", "README.txt");
        QVERIFY(!Qafl::Updater::parseGitHubReleaseJson(noSumsJson, false, &err).isValid());

        // Untrusted asset download host must be rejected.
        QByteArray evilHostJson = validJson;
        evilHostJson.replace("https://github.com/SHR1F/Qafl/releases/download/v1.2.0/Qafl-Setup-1.2.0-x64.exe",
                             "https://evil.example/Qafl-Setup-1.2.0-x64.exe");
        QVERIFY(!Qafl::Updater::parseGitHubReleaseJson(evilHostJson, false, &err).isValid());
    }

    void sha256SumsParserAndStreamingVerification()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString fileName = QStringLiteral("Qafl-Setup-1.2.0-x64.exe");
        const QString filePath = dir.filePath(fileName);

        const QByteArray payload = QByteArrayLiteral("Qafl verified installer payload bytes 0123456789")
                                       .repeated(2048);
        {
            QFile f(filePath);
            QVERIFY(f.open(QIODevice::WriteOnly));
            QCOMPARE(f.write(payload), payload.size());
        }

        const QString expectedHex =
            QString::fromLatin1(QCryptographicHash::hash(payload, QCryptographicHash::Sha256).toHex()).toLower();

        const QByteArray sums = QStringLiteral(
                                    "# Official Qafl checksums\n"
                                    "%1  ./%2\n"
                                    "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa *Qafl-1.2.0-win64-portable.zip\n")
                                    .arg(expectedHex.toUpper(), fileName)
                                    .toUtf8();

        const auto parsed = Qafl::Updater::parseSha256Sums(sums);
        QCOMPARE(parsed.size(), 2);
        QCOMPARE(parsed.value(fileName), expectedHex);
        QCOMPARE(Qafl::Updater::computeFileSha256(filePath), expectedHex);

        QString err;
        QVERIFY2(Qafl::Updater::verifyInstallerSha256(filePath, fileName, sums, &err), qPrintable(err));

        // Tamper 1 byte in installer -> MUST fail verification!
        {
            QFile f(filePath);
            QVERIFY(f.open(QIODevice::ReadWrite));
            QVERIFY(f.seek(128));
            QByteArray flipped = f.read(1);
            flipped[0] = static_cast<char>(flipped[0] ^ 0xFF);
            QVERIFY(f.seek(128));
            QCOMPARE(f.write(flipped), 1);
        }
        QVERIFY(!Qafl::Updater::verifyInstallerSha256(filePath, fileName, sums, &err));
        QVERIFY(!err.isEmpty());

        // Missing file entry in SHA256SUMS.txt -> MUST fail verification!
        QVERIFY(!Qafl::Updater::verifyInstallerSha256(filePath, QStringLiteral("Qafl-Setup-9.9.9-x64.exe"), sums, &err));
    }

    void updateDialogConstructsAndTransitionsCleanly()
    {
        Qafl::Updater::UpdateDialog dlg;
        dlg.showChecking();

        Qafl::Updater::ReleaseInfo info;
        info.version = QStringLiteral("1.1.1");
        info.tagName = QStringLiteral("v1.1.1");
        info.releaseNotes = QStringLiteral("### Notes\n- Fixed updater dialog crash");
        info.installerName = QStringLiteral("Qafl-Setup-1.1.1-x64.exe");
        info.installerUrl = QUrl(QStringLiteral("https://github.com/SHR1F/Qafl/releases/download/v1.1.1/Qafl-Setup-1.1.1-x64.exe"));
        info.checksumsUrl = QUrl(QStringLiteral("https://github.com/SHR1F/Qafl/releases/download/v1.1.1/SHA256SUMS.txt"));
        info.htmlUrl = QUrl(QStringLiteral("https://github.com/SHR1F/Qafl/releases/tag/v1.1.1"));

        dlg.showRelease(info);
        dlg.showUpToDate();
        dlg.showError(QStringLiteral("Network unreachable"));

        QEvent styleEvt(QEvent::StyleChange);
        QCoreApplication::sendEvent(&dlg, &styleEvt);
        QEvent palEvt(QEvent::PaletteChange);
        QCoreApplication::sendEvent(&dlg, &palEvt);
        QVERIFY(true);
    }

    void parallelRangeDownloadHandlesRetriesAndVerifiesSha256()
    {
        const QByteArray payload = makeDeterministicPayload(512 * 1024 + 137);
        const QString installerName = QStringLiteral("Qafl-Setup-1.2.1-x64.exe");

        LocalHttpRangeServer server(payload, installerName, LocalHttpRangeServer::Mode::Parallel206);
        server.setRetryFaultOffset(64 * 1024, 2);
        server.setDropFaultOffset(192 * 1024, 1);
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));

        Qafl::Updater::setAllowLoopbackForTesting(true);
        Qafl::Updater::setChunkSizeForTesting(32 * 1024);
        Qafl::Updater::setMaxParallelDownloadsForTesting(8);

        Qafl::Updater::Manager mgr;
        QSignalSpy readySpy(&mgr, &Qafl::Updater::Manager::installerReady);
        QSignalSpy failedSpy(&mgr, &Qafl::Updater::Manager::downloadFailed);
        QSignalSpy progressSpy(&mgr, &Qafl::Updater::Manager::downloadProgress);

        mgr.downloadAndVerify(makeLocalRelease(server, installerName, payload.size()));
        QVERIFY(mgr.isDownloading());

        QTRY_VERIFY_WITH_TIMEOUT(!readySpy.isEmpty() || !failedSpy.isEmpty(), 10000);
        QVERIFY2(failedSpy.isEmpty(), qPrintable(failedSpy.isEmpty() ? QString() : failedSpy.first().first().toString()));
        QCOMPARE(readySpy.size(), 1);
        QVERIFY(!mgr.isDownloading());
        QVERIFY(server.maxConcurrentSockets() >= 2);
        QVERIFY(server.rangeRequestsServed() >= 17);
        QCOMPARE(server.fullGetRequestsServed(), 0);
        QVERIFY(!progressSpy.isEmpty());

        const QString downloadedPath = readySpy.first().first().toString();
        QFile f(downloadedPath);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), payload);
        f.close();
        QFile::remove(downloadedPath);
    }

    void fallsBackToSingleStreamWhenRangesUnsupportedOrIgnored()
    {
        const QByteArray payload = makeDeterministicPayload(160 * 1024 + 77);
        const QString installerName = QStringLiteral("Qafl-Setup-1.2.1-x64.exe");

        for (auto mode :
             {LocalHttpRangeServer::Mode::NoRangesFallback, LocalHttpRangeServer::Mode::IgnoreRangeReturn200}) {
            LocalHttpRangeServer server(payload, installerName, mode);
            QVERIFY(server.listen(QHostAddress::LocalHost, 0));

            Qafl::Updater::setAllowLoopbackForTesting(true);
            Qafl::Updater::setChunkSizeForTesting(32 * 1024);
            Qafl::Updater::setMaxParallelDownloadsForTesting(4);

            Qafl::Updater::Manager mgr;
            QSignalSpy readySpy(&mgr, &Qafl::Updater::Manager::installerReady);
            QSignalSpy failedSpy(&mgr, &Qafl::Updater::Manager::downloadFailed);

            mgr.downloadAndVerify(makeLocalRelease(server, installerName, payload.size()));
            QTRY_VERIFY_WITH_TIMEOUT(!readySpy.isEmpty() || !failedSpy.isEmpty(), 10000);
            QCOMPARE(failedSpy.size(), 0);
            QCOMPARE(readySpy.size(), 1);
            QVERIFY(!mgr.isDownloading());
            QVERIFY(server.fullGetRequestsServed() >= 1);

            const QString downloadedPath = readySpy.first().first().toString();
            QFile f(downloadedPath);
            QVERIFY(f.open(QIODevice::ReadOnly));
            QCOMPARE(f.readAll(), payload);
            f.close();
            QFile::remove(downloadedPath);
        }
    }

    void tamperedChunkDeletesUnverifiedFileAndEmitsFailure()
    {
        const QByteArray payload = makeDeterministicPayload(192 * 1024);
        const QString installerName = QStringLiteral("Qafl-Setup-1.2.1-x64.exe");

        LocalHttpRangeServer server(payload, installerName, LocalHttpRangeServer::Mode::TamperedChunk);
        server.setTamperOffset(64 * 1024);
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));

        Qafl::Updater::setAllowLoopbackForTesting(true);
        Qafl::Updater::setChunkSizeForTesting(32 * 1024);
        Qafl::Updater::setMaxParallelDownloadsForTesting(4);

        Qafl::Updater::Manager mgr;
        QSignalSpy readySpy(&mgr, &Qafl::Updater::Manager::installerReady);
        QSignalSpy failedSpy(&mgr, &Qafl::Updater::Manager::downloadFailed);

        mgr.downloadAndVerify(makeLocalRelease(server, installerName, payload.size()));
        QTRY_VERIFY_WITH_TIMEOUT(!readySpy.isEmpty() || !failedSpy.isEmpty(), 10000);
        QCOMPARE(readySpy.size(), 0);
        QCOMPARE(failedSpy.size(), 1);
        QVERIFY(!mgr.isDownloading());

        const QString updatesDir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/updates";
        QVERIFY(!QFile::exists(updatesDir + "/" + installerName));
    }

    void unsafeRedirectAndCancellationCleanUpState()
    {
        const QByteArray payload = makeDeterministicPayload(256 * 1024);
        const QString installerName = QStringLiteral("Qafl-Setup-1.2.1-x64.exe");

        {
            LocalHttpRangeServer server(payload, installerName, LocalHttpRangeServer::Mode::UnsafeRedirect);
            QVERIFY(server.listen(QHostAddress::LocalHost, 0));

            Qafl::Updater::setAllowLoopbackForTesting(true);
            Qafl::Updater::setChunkSizeForTesting(32 * 1024);

            Qafl::Updater::Manager mgr;
            QSignalSpy failedSpy(&mgr, &Qafl::Updater::Manager::downloadFailed);
            mgr.downloadAndVerify(makeLocalRelease(server, installerName, payload.size()));
            QTRY_COMPARE_WITH_TIMEOUT(failedSpy.size(), 1, 5000);
            QVERIFY(!mgr.isDownloading());
        }

        {
            LocalHttpRangeServer server(payload, installerName, LocalHttpRangeServer::Mode::SlowDelayedChunks);
            QVERIFY(server.listen(QHostAddress::LocalHost, 0));

            Qafl::Updater::setAllowLoopbackForTesting(true);
            Qafl::Updater::setChunkSizeForTesting(32 * 1024);
            Qafl::Updater::setMaxParallelDownloadsForTesting(4);

            Qafl::Updater::Manager mgr;
            mgr.downloadAndVerify(makeLocalRelease(server, installerName, payload.size()));
            QVERIFY(mgr.isDownloading());
            QTRY_VERIFY_WITH_TIMEOUT(server.maxConcurrentSockets() >= 2, 3000);
            mgr.cancelDownload();
            QVERIFY(!mgr.isDownloading());
            QTest::qWait(120);
            const QString updatesDir = QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation) + "/updates";
            QVERIFY(!QFile::exists(updatesDir + "/" + installerName));
        }
    }

    void tailHedgedFinalChunkEmitsSignalsExactlyOnce()
    {
        // Only 2 chunks total with 4 workers -> hedging activates on the last chunk.
        const QByteArray payload = makeDeterministicPayload(64 * 1024);
        const QString installerName = QStringLiteral("Qafl-Setup-1.2.1-x64.exe");

        LocalHttpRangeServer server(payload, installerName, LocalHttpRangeServer::Mode::SlowFirstRangeChunkForHedge);
        QVERIFY(server.listen(QHostAddress::LocalHost, 0));

        Qafl::Updater::setAllowLoopbackForTesting(true);
        Qafl::Updater::setChunkSizeForTesting(32 * 1024);
        Qafl::Updater::setMaxParallelDownloadsForTesting(4);

        Qafl::Updater::Manager mgr;
        QSignalSpy verifySpy(&mgr, &Qafl::Updater::Manager::verifyingChecksum);
        QSignalSpy readySpy(&mgr, &Qafl::Updater::Manager::installerReady);
        QSignalSpy failedSpy(&mgr, &Qafl::Updater::Manager::downloadFailed);

        mgr.downloadAndVerify(makeLocalRelease(server, installerName, payload.size()));
        QTRY_VERIFY_WITH_TIMEOUT(!readySpy.isEmpty() || !failedSpy.isEmpty(), 12000);
        // Pump extra loop ticks to ensure no delayed secondary finish/failure arrives after installerReady.
        QTest::qWait(150);

        QCOMPARE(failedSpy.size(), 0);
        QCOMPARE(verifySpy.size(), 1);
        QCOMPARE(readySpy.size(), 1);
        QVERIFY(!mgr.isDownloading());

        const QString downloadedPath = readySpy.first().first().toString();
        QFile f(downloadedPath);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QCOMPARE(f.readAll(), payload);
        f.close();
        QFile::remove(downloadedPath);
    }

    void releaseSignatureValidAccepted()
    {
        const QByteArray sums = QByteArrayLiteral("abc123  Qafl-Setup-1.0.0-x64.exe\n");
        const TestEd25519Vector vec = makeSignedSums(sums);
        QString err;
        QVERIFY2(Qafl::Updater::verifySumsSignature(vec.sums, vec.signatureBase64, {vec.publicKeyBase64}, &err),
                 qPrintable(err));
        QVERIFY(err.isEmpty());
    }

    void releaseSignatureTamperedSumsRejected()
    {
        const QByteArray sums = QByteArrayLiteral("abc123  Qafl-Setup-1.0.0-x64.exe\n");
        const TestEd25519Vector vec = makeSignedSums(sums);
        QByteArray tampered = vec.sums;
        tampered[0] = static_cast<char>(tampered[0] ^ 0xFF);
        QString err;
        QVERIFY(!Qafl::Updater::verifySumsSignature(tampered, vec.signatureBase64, {vec.publicKeyBase64}, &err));
        QVERIFY(!err.isEmpty());
    }

    void releaseSignatureFlippedSignatureByteRejected()
    {
        const QByteArray sums = QByteArrayLiteral("abc123  Qafl-Setup-1.0.0-x64.exe\n");
        const TestEd25519Vector vec = makeSignedSums(sums);
        QByteArray rawSig = QByteArray::fromBase64(vec.signatureBase64);
        QCOMPARE(rawSig.size(), 64);
        rawSig[0] = static_cast<char>(rawSig[0] ^ 0xFF);
        const QByteArray flippedBase64 = rawSig.toBase64();
        QString err;
        QVERIFY(!Qafl::Updater::verifySumsSignature(vec.sums, flippedBase64, {vec.publicKeyBase64}, &err));
        QVERIFY(!err.isEmpty());
    }

    void releaseSignatureWrongKeyRejected()
    {
        const QByteArray sums = QByteArrayLiteral("abc123  Qafl-Setup-1.0.0-x64.exe\n");
        const TestEd25519Vector vec = makeSignedSums(sums);
        const TestEd25519Vector other = makeSignedSums(QByteArrayLiteral("different sums\n"));
        QString err;
        QVERIFY(!Qafl::Updater::verifySumsSignature(vec.sums, vec.signatureBase64, {other.publicKeyBase64}, &err));
        QVERIFY(!err.isEmpty());
    }

    void releaseSignatureMissingEmptyAndGarbageRejected()
    {
        const QByteArray sums = QByteArrayLiteral("abc123  Qafl-Setup-1.0.0-x64.exe\n");
        const TestEd25519Vector vec = makeSignedSums(sums);
        QString err;
        QVERIFY(!Qafl::Updater::verifySumsSignature(vec.sums, {}, {vec.publicKeyBase64}, &err));
        QVERIFY(!err.isEmpty());
        QVERIFY(!Qafl::Updater::verifySumsSignature(vec.sums, QByteArrayLiteral("   "), {vec.publicKeyBase64}, &err));
        QVERIFY(!Qafl::Updater::verifySumsSignature(vec.sums,
                                                     QByteArrayLiteral("!!!not-base64!!!"),
                                                     {vec.publicKeyBase64},
                                                     &err));
        QVERIFY(!Qafl::Updater::verifySumsSignature(vec.sums,
                                                     QByteArrayLiteral("AAAA"),
                                                     {vec.publicKeyBase64},
                                                     &err));
        QVERIFY(!Qafl::Updater::verifySumsSignature(vec.sums, vec.signatureBase64, {}, &err));
        QVERIFY(!Qafl::Updater::verifySumsSignature({}, vec.signatureBase64, {vec.publicKeyBase64}, &err));
    }

    void releaseSignatureSecondKeyInListAccepted()
    {
        const QByteArray sums = QByteArrayLiteral("abc123  Qafl-Setup-1.0.0-x64.exe\n");
        const TestEd25519Vector vec = makeSignedSums(sums);
        const TestEd25519Vector other = makeSignedSums(QByteArrayLiteral("different sums\n"));
        QString err;
        QVERIFY2(Qafl::Updater::verifySumsSignature(
                     vec.sums, vec.signatureBase64, {other.publicKeyBase64, vec.publicKeyBase64}, &err),
                 qPrintable(err));
    }

    void releaseSignatureUnconfiguredKeyRefusesAutomaticInstall()
    {
        QVERIFY(!Qafl::Updater::mayInstallAutomatically(false, true));
        QVERIFY(!Qafl::Updater::mayInstallAutomatically(false, false));
        QVERIFY(!Qafl::Updater::mayInstallAutomatically(true, false));
        QVERIFY(Qafl::Updater::mayInstallAutomatically(true, true));

        Qafl::Updater::UpdateDialog dlg;
        dlg.show();
        Qafl::Updater::ReleaseInfo info;
        info.version = QStringLiteral("9.9.9");
        info.tagName = QStringLiteral("v9.9.9");
        info.installerName = QStringLiteral("Qafl-Setup-9.9.9-x64.exe");
        info.installerUrl =
            QUrl(QStringLiteral("https://github.com/SHR1F/Qafl/releases/download/v9.9.9/Qafl-Setup-9.9.9-x64.exe"));
        info.checksumsUrl = QUrl(QStringLiteral("https://github.com/SHR1F/Qafl/releases/download/v9.9.9/SHA256SUMS.txt"));
        info.htmlUrl = QUrl(QStringLiteral("https://github.com/SHR1F/Qafl/releases/tag/v9.9.9"));
        dlg.showUnverifiedRelease(info);
        QVERIFY(dlg.isVisible());
        const auto* primary = dlg.findChild<QPushButton*>(QStringLiteral("qaflUpdateNow"));
        QVERIFY(primary);
        QVERIFY(primary->isHidden());
        const auto* webButton = dlg.findChild<QPushButton*>(QStringLiteral("qaflUpdateWeb"));
        QVERIFY(webButton);
        QVERIFY(webButton->isVisible());
        QCOMPARE(webButton->text(), QStringLiteral("Open release page"));
        const auto* status = dlg.findChild<QLabel*>(QStringLiteral("qaflUpdateStatus"));
        QVERIFY(status);
        QVERIFY(status->text().contains(QStringLiteral("could not be verified")));

        // The startUpdateDownload path is gated by the same decision in the dialog.
        const auto* primaryAfter = dlg.findChild<QPushButton*>(QStringLiteral("qaflUpdateNow"));
        QVERIFY(primaryAfter);
        QVERIFY(primaryAfter->isHidden());
    }

    void signedDownloadRefusedForWrongKeyOrMissingSignature()
    {
        const QByteArray payload = makeDeterministicPayload(96 * 1024 + 5);
        const QString installerName = QStringLiteral("Qafl-Setup-1.2.1-x64.exe");
        Qafl::Updater::setAllowLoopbackForTesting(true);
        Qafl::Updater::setChunkSizeForTesting(32 * 1024);

        const QByteArray otherKeySignature = makeSignedSums(QByteArrayLiteral("unrelated")).signatureBase64;
        for (const QByteArray& signatureBody : {otherKeySignature, QByteArray()}) {
            LocalHttpRangeServer server(payload, installerName, LocalHttpRangeServer::Mode::Parallel206);
            server.setSignatureBody(signatureBody);
            QVERIFY(server.listen(QHostAddress::LocalHost, 0));

            Qafl::Updater::Manager mgr;
            QSignalSpy readySpy(&mgr, &Qafl::Updater::Manager::installerReady);
            QSignalSpy failedSpy(&mgr, &Qafl::Updater::Manager::downloadFailed);
            mgr.downloadAndVerify(makeLocalRelease(server, installerName, payload.size()));

            QTRY_VERIFY_WITH_TIMEOUT(!readySpy.isEmpty() || !failedSpy.isEmpty(), 10000);
            QVERIFY(readySpy.isEmpty());
            QVERIFY(failedSpy.first().first().toString().contains(QStringLiteral("could not be verified")));
            // The installer itself must never have been requested.
            QCOMPARE(server.rangeRequestsServed(), 0);
            QCOMPARE(server.fullGetRequestsServed(), 0);
        }
    }
};

QTEST_MAIN(TestQaflUpdater)
#include "TestQaflUpdater.moc"
