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

#include "TestQaflCloudSync.h"

#include "cloud/BackupHistory.h"
#include "cloud/BackupNames.h"
#include "cloud/CloudSyncEngine.h"
#include "cloud/CloudSyncManager.h"
#include "cloud/CloudSyncTypes.h"
#include "cloud/DropboxProvider.h"
#include "cloud/GoogleDriveProvider.h"
#include "cloud/OAuthLoopback.h"
#include "cloud/SyncedFolderProvider.h"
#include "cloud/TokenStore.h"
#include "cloud/WebDavProvider.h"
#include "core/Config.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/Group.h"
#include "core/Metadata.h"
#include "core/Tools.h"
#include "crypto/Crypto.h"
#include "keys/CompositeKey.h"
#include "keys/PasswordKey.h"

#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QHostAddress>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QUrlQuery>

#include <chrono>
#include <thread>

using namespace Qafl::Cloud;

namespace
{
    struct HttpRequest
    {
        QByteArray method;
        QByteArray path;
        QHash<QByteArray, QByteArray> headers;
        QByteArray body;
    };

    struct HttpResponse
    {
        int status = 200;
        QByteArray statusText = QByteArrayLiteral("OK");
        QList<QPair<QByteArray, QByteArray>> headers;
        QByteArray body;
    };

    class MockHttpServer : public QObject
    {
    public:
        using Handler = std::function<HttpResponse(const HttpRequest&)>;

        explicit MockHttpServer(Handler handler, QObject* parent = nullptr)
            : QObject(parent)
            , m_handler(std::move(handler))
        {
            connect(&m_server, &QTcpServer::newConnection, this, &MockHttpServer::onConnection);
        }

        bool start()
        {
            return m_server.listen(QHostAddress::LocalHost, 0);
        }

        QUrl baseUrl() const
        {
            return QUrl(QStringLiteral("http://127.0.0.1:%1").arg(m_server.serverPort()));
        }

    private:
        void onConnection()
        {
            while (QTcpSocket* sock = m_server.nextPendingConnection()) {
                auto buf = QSharedPointer<QByteArray>::create();
                connect(sock, &QTcpSocket::readyRead, this, [this, sock, buf]() {
                    buf->append(sock->readAll());
                    const qsizetype headerEnd = buf->indexOf("\r\n\r\n");
                    if (headerEnd < 0) {
                        return;
                    }
                    const QByteArray headerBlock = buf->left(headerEnd);
                    const QList<QByteArray> lines = headerBlock.split('\n');
                    if (lines.isEmpty()) {
                        return;
                    }
                    const QList<QByteArray> reqLine = lines.first().trimmed().split(' ');
                    if (reqLine.size() < 2) {
                        return;
                    }

                    HttpRequest req;
                    req.method = reqLine.at(0);
                    req.path = reqLine.at(1);
                    qsizetype contentLen = 0;
                    for (qsizetype i = 1; i < lines.size(); ++i) {
                        const QByteArray line = lines.at(i).trimmed();
                        const qsizetype colon = line.indexOf(':');
                        if (colon > 0) {
                            const QByteArray k = line.left(colon).trimmed().toLower();
                            const QByteArray v = line.mid(colon + 1).trimmed();
                            req.headers.insert(k, v);
                            if (k == "content-length") {
                                contentLen = v.toLongLong();
                            }
                        }
                    }

                    const qsizetype bodyStart = headerEnd + 4;
                    if (buf->size() - bodyStart < contentLen) {
                        return;
                    }
                    req.body = buf->mid(bodyStart, contentLen);

                    const HttpResponse resp = m_handler ? m_handler(req) : HttpResponse{};
                    QByteArray wire;
                    wire.append("HTTP/1.1 ")
                        .append(QByteArray::number(resp.status))
                        .append(' ')
                        .append(resp.statusText)
                        .append("\r\n");
                    for (const auto& h : resp.headers) {
                        wire.append(h.first).append(": ").append(h.second).append("\r\n");
                    }
                    wire.append("Content-Length: ").append(QByteArray::number(resp.body.size())).append("\r\n");
                    wire.append("Connection: close\r\n\r\n");
                    wire.append(resp.body);
                    sock->write(wire);
                    sock->disconnectFromHost();
                });
                connect(sock, &QTcpSocket::disconnected, sock, &QObject::deleteLater);
            }
        }

    private:
        QTcpServer m_server;
        Handler m_handler;
    };

    QSharedPointer<CompositeKey> makeKey(const QString& password)
    {
        auto key = QSharedPointer<CompositeKey>::create();
        key->addKey(QSharedPointer<PasswordKey>::create(password));
        return key;
    }

    QSharedPointer<Database> createSavedVault(const QString& filePath, const QString& password, const QString& entryTitle)
    {
        auto db = QSharedPointer<Database>::create();
        db->setKey(makeKey(password));
        db->metadata()->setName(QStringLiteral("SyncTestVault"));
        auto* entry = new Entry();
        entry->setUuid(QUuid::createUuid());
        entry->setTitle(entryTitle);
        entry->setUsername(QStringLiteral("user@example.test"));
        entry->setPassword(QStringLiteral("Secret-1234!"));
        entry->setGroup(db->rootGroup());
        QString err;
        const bool saved = db->saveAs(filePath, Database::Atomic, {}, &err);
        Q_ASSERT(saved);
        return db;
    }

    // Minimal in-memory ICloudProvider for engine-level sync-cycle tests. fetchMetadata and
    // downloadFile report a canned remote blob; downloadFile first invokes onDownload (if set)
    // to simulate local edits landing while the download is in flight, then completes
    // synchronously. uploadFile records the uploaded ciphertext and returns uploadRev.
    class MockSyncProvider final : public ICloudProvider
    {
    public:
        explicit MockSyncProvider(QObject* parent = nullptr)
            : ICloudProvider(parent)
        {
        }

        ProviderType type() const override
        {
            return ProviderType::SyncedFolder;
        }
        QString providerName() const override
        {
            return QStringLiteral("Mock Sync");
        }
        bool requiresAuth() const override
        {
            return false;
        }

        void testConnection(const SyncProfile&, const OAuthTokenSet&, SyncCallback cb) override
        {
            SyncResult res;
            res.ok = true;
            res.meta = meta;
            if (cb) {
                cb(res);
            }
        }
        void fetchMetadata(const SyncProfile&, const OAuthTokenSet&, SyncCallback cb) override
        {
            SyncResult res;
            res.ok = true;
            res.meta = meta;
            if (cb) {
                cb(res);
            }
        }
        void downloadFile(const SyncProfile&, const OAuthTokenSet&, SyncCallback cb) override
        {
            if (onDownload) {
                onDownload();
            }
            SyncResult res;
            res.ok = true;
            res.data = remoteCiphertext;
            res.meta = meta;
            if (cb) {
                cb(res);
            }
        }
        void uploadFile(const SyncProfile&,
                        const OAuthTokenSet&,
                        const QByteArray& ciphertext,
                        const QString& expectedRev,
                        SyncCallback cb) override
        {
            ++uploadCalls;
            lastUploadedCiphertext = ciphertext;
            lastExpectedRev = expectedRev;
            SyncResult res;
            res.ok = true;
            res.meta = meta;
            res.meta.etagOrRev = uploadRev;
            if (cb) {
                cb(res);
            }
        }

        RemoteFileMeta meta;
        QByteArray remoteCiphertext;
        QString uploadRev = QStringLiteral("rev-up-1");
        int uploadCalls = 0;
        QByteArray lastUploadedCiphertext;
        QString lastExpectedRev;
        std::function<void()> onDownload;
    };

    QByteArray readAllBytes(const QString& path)
    {
        QFile file(path);
        if (!file.open(QIODevice::ReadOnly)) {
            return {};
        }
        return file.readAll();
    }

    bool writeAllBytes(const QString& path, const QByteArray& data)
    {
        QFile file(path);
        return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
    }

    bool vaultFileContainsEntry(const QString& path, const QString& password, const QUuid& uuid)
    {
        auto db = QSharedPointer<Database>::create();
        QString err;
        if (!db->open(path, makeKey(password), &err)) {
            return false;
        }
        return db->rootGroup()->findEntryByUuid(uuid) != nullptr;
    }

    Entry* addEntryWithUuid(Database* db, const QUuid& uuid, const QString& title)
    {
        auto* entry = new Entry();
        entry->setUuid(uuid);
        entry->setTitle(title);
        entry->setGroup(db->rootGroup());
        return entry;
    }
} // namespace

void TestQaflCloudSync::initTestCase()
{
    QStandardPaths::setTestModeEnabled(true);
    QVERIFY(m_configDir.isValid());
    Config::createConfigFromFile(QDir(m_configDir.path()).filePath(QStringLiteral("test-cloud.ini")));
    QVERIFY(Crypto::init());
}

void TestQaflCloudSync::tokenStoreDpapiRoundTrip()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        TokenStore store(dir.path());

        OAuthTokenSet original;
        original.accessToken = QByteArrayLiteral("ya29.super-secret-access-token");
        original.refreshToken = QByteArrayLiteral("1//super-secret-refresh-token");
        original.password = QByteArrayLiteral("webdav-app-secret-password");
        original.tokenType = QStringLiteral("Bearer");
        original.scope = QStringLiteral("drive.file");
        original.expiresAtUtc = QDateTime::currentDateTimeUtc().addSecs(3600);

        QString err;
#ifdef Q_OS_WIN
        QVERIFY2(store.saveTokens(QStringLiteral("profile-1"), original, &err), qPrintable(err));
        QVERIFY(store.hasTokens(QStringLiteral("profile-1")));

        // Verify disk file is DPAPI encrypted and NEVER contains plaintext secrets.
        QFile diskFile(store.storageFilePath());
        QVERIFY(diskFile.open(QIODevice::ReadOnly));
        const QByteArray raw = diskFile.readAll();
        diskFile.close();
        QVERIFY(raw.startsWith("QAFLTOK1"));
        QVERIFY(!raw.contains("super-secret-access-token"));
        QVERIFY(!raw.contains("super-secret-refresh-token"));
        QVERIFY(!raw.contains("webdav-app-secret-password"));

        const auto loaded = store.loadTokens(QStringLiteral("profile-1"), &err);
        QVERIFY2(loaded.has_value(), qPrintable(err));
        QCOMPARE(loaded->accessToken, original.accessToken);
        QCOMPARE(loaded->refreshToken, original.refreshToken);
        QCOMPARE(loaded->password, original.password);
        QCOMPARE(loaded->scope, original.scope);

        QVERIFY(store.removeTokens(QStringLiteral("profile-1"), &err));
        QVERIFY(!store.hasTokens(QStringLiteral("profile-1")));
#else
        QSKIP("Windows DPAPI token store test runs on Windows.");
#endif
    }

void TestQaflCloudSync::tokenStoreRecoversFromUnreadableFile()
{
#ifdef Q_OS_WIN
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    TokenStore store(dir.path());

    // Same header as a real store, but a payload this Windows account can't decrypt.
    QVERIFY(QDir().mkpath(QFileInfo(store.storageFilePath()).absolutePath()));
    const QByteArray unreadable = QByteArrayLiteral("QAFLTOK1-not-a-dpapi-blob");
    QVERIFY(writeAllBytes(store.storageFilePath(), unreadable));
    QVERIFY(!store.hasTokens(QStringLiteral("profile-1")));

    OAuthTokenSet tokens;
    tokens.accessToken = QByteArrayLiteral("fresh-access");
    tokens.refreshToken = QByteArrayLiteral("fresh-refresh");
    QString err;
    QVERIFY2(store.saveTokens(QStringLiteral("profile-1"), tokens, &err), qPrintable(err));
    const auto loaded = store.loadTokens(QStringLiteral("profile-1"), &err);
    QVERIFY2(loaded.has_value(), qPrintable(err));
    QCOMPARE(loaded->refreshToken, tokens.refreshToken);
    QCOMPARE(readAllBytes(store.storageFilePath() + QStringLiteral(".unreadable")), unreadable);
#else
    QSKIP("Windows DPAPI token store test runs on Windows.");
#endif
}

void TestQaflCloudSync::tokenRefreshWhileOfflineIsQueued()
{
    // Refresh: no answer and server trouble can be retried, a refused grant can't.
    int status = 503;
    MockHttpServer server([&status](const HttpRequest&) {
        HttpResponse resp;
        resp.status = status;
        resp.statusText = QByteArrayLiteral("Status");
        resp.body = QByteArrayLiteral("{\"error\":\"invalid_grant\"}");
        return resp;
    });
    QVERIFY(server.start());

    QNetworkAccessManager netMgr;
    const auto refresh = [&netMgr](const QUrl& tokenUrl) {
        OAuthEndpointConfig cfg;
        cfg.tokenUrl = tokenUrl;
        cfg.clientId = QStringLiteral("client");
        QEventLoop loop;
        QPair<bool, bool> result{true, false};
        OAuthLoopback::refreshAccessToken(
            &netMgr,
            cfg,
            QByteArrayLiteral("refresh"),
            [&](bool ok, const OAuthTokenSet&, const QString&, bool retryLater) {
                result = {ok, retryLater};
                loop.quit();
            });
        loop.exec();
        return result;
    };
    QCOMPARE(refresh(server.baseUrl()), qMakePair(false, true));
    status = 400;
    QCOMPARE(refresh(server.baseUrl()), qMakePair(false, false));

    QTcpServer closedPort;
    QVERIFY(closedPort.listen(QHostAddress::LocalHost, 0));
    const QUrl closedUrl(QStringLiteral("http://127.0.0.1:%1").arg(closedPort.serverPort()));
    closedPort.close();
    QCOMPARE(refresh(closedUrl), qMakePair(false, true));

#ifdef Q_OS_WIN
    // Engine: an expired access token plus no network must wait and retry, not ask for a new sign-in.
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString vaultPath = dir.filePath(QStringLiteral("Offline.kdbx"));
    auto db = createSavedVault(vaultPath, QStringLiteral("OfflinePass-42!"), QStringLiteral("Entry"));

    TokenStore store(dir.path());
    OAuthTokenSet tokens;
    tokens.accessToken = QByteArrayLiteral("old-access");
    tokens.refreshToken = QByteArrayLiteral("refresh");
    tokens.expiresAtUtc = QDateTime::currentDateTimeUtc().addSecs(-60);
    QVERIFY(store.saveTokens(QStringLiteral("offline-1"), tokens));

    DropboxProvider provider(&netMgr);
    CloudSyncEngine engine(db, &provider, &store);
    SyncProfile profile;
    profile.profileId = QStringLiteral("offline-1");
    profile.localFilePath = vaultPath;
    profile.provider = ProviderType::Dropbox;
    profile.enabled = true;
    engine.setProfile(profile);

    bool retryLater = true;
    engine.setTokenRefreshCallback([&retryLater](const SyncProfile&, const OAuthTokenSet&, const auto& cb) {
        cb(false, {}, QStringLiteral("no answer"), retryLater);
    });
    QSignalSpy expiredSpy(&engine, &CloudSyncEngine::authExpired);
    engine.syncNow();
    QCOMPARE(engine.state(), SyncState::OfflineQueued);
    QCOMPARE(expiredSpy.count(), 0);

    retryLater = false;
    engine.syncNow();
    QCOMPARE(engine.state(), SyncState::AuthExpired);
    QCOMPARE(expiredSpy.count(), 1);
#endif
}

void TestQaflCloudSync::dropboxHeaderEscapesNonAsciiNames()
{
    QList<QByteArray> apiArgs;
    MockHttpServer server([&apiArgs](const HttpRequest& req) {
        apiArgs.append(req.headers.value("dropbox-api-arg"));
        HttpResponse resp;
        resp.body = QByteArrayLiteral("{\"rev\":\"r1\"}");
        return resp;
    });
    QVERIFY(server.start());

    QNetworkAccessManager netMgr;
    DropboxProvider dropbox(&netMgr);
    OAuthTokenSet tokens;
    tokens.accessToken = QByteArrayLiteral("mock-bearer");
    SyncProfile profile;
    profile.provider = ProviderType::Dropbox;
    profile.remoteUrl = server.baseUrl().toString();
    profile.remotePath = QStringLiteral("/Qafl/\u062E\u0632\u0646\u0629.kdbx");

    QEventLoop loop;
    dropbox.downloadFile(profile, tokens, [&loop](const SyncResult&) { loop.quit(); });
    loop.exec();
    dropbox.uploadFile(
        profile, tokens, QByteArrayLiteral("bytes"), QString(), [&loop](const SyncResult&) { loop.quit(); });
    loop.exec();

    QCOMPARE(apiArgs.size(), 2);
    for (const QByteArray& arg : std::as_const(apiArgs)) {
        for (const char c : arg) {
            QVERIFY2(c >= 0x20 && c < 0x7F, arg.constData());
        }
        // Still the same path once Dropbox reads the JSON.
        QCOMPARE(QJsonDocument::fromJson(arg).object().value(QStringLiteral("path")).toString(), profile.remotePath);
    }
}

void TestQaflCloudSync::reattachFollowsReloadedDatabase()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString password = QStringLiteral("ReloadPass-42!");
    const QString localPath = dir.filePath(QStringLiteral("Reloaded.kdbx"));
    const QString remotePath = dir.filePath(QStringLiteral("RemoteReloaded.kdbx"));
    auto firstDb = createSavedVault(localPath, password, QStringLiteral("BaseEntry"));
    QVERIFY(QFile::copy(localPath, remotePath));

    CloudSyncManager mgr(nullptr, dir.filePath(QStringLiteral("cfg")));
    SyncProfile profile;
    profile.profileId = QStringLiteral("reload-1");
    profile.localFilePath = localPath;
    profile.remotePath = remotePath;
    profile.provider = ProviderType::SyncedFolder;
    profile.lastSyncedRev = QString::fromLatin1(computeFileSha256(remotePath));
    profile.lastSyncedHash = computeFileSha256(localPath);
    profile.enabled = true;
    QString err;
    QVERIFY2(mgr.upsertProfile(profile, &err), qPrintable(err));

    auto* engine = mgr.attachDatabase(firstDb);
    QVERIFY(engine);
    engine->setDebounceMs(0);

    // The file changed on disk, so the window reloads it into a new Database and lets go of the old one.
    auto reloadedDb = QSharedPointer<Database>::create();
    QVERIFY2(reloadedDb->open(localPath, makeKey(password), &err), qPrintable(err));
    bool editing = true;
    QCOMPARE(mgr.attachDatabase(reloadedDb, [&editing] { return editing; }), engine);
    firstDb->releaseData();

    // The new edit guard counts too.
    engine->syncNow();
    QVERIFY(engine->state() != SyncState::Error);
    editing = false;

    const QUuid uuid = QUuid::createUuid();
    addEntryWithUuid(reloadedDb.data(), uuid, QStringLiteral("AfterReload"));
    QVERIFY2(reloadedDb->save(Database::Atomic, {}, &err), qPrintable(err));
    // Wait on the engine, not on the remote vault: opening a vault runs an event loop while the file is open,
    // so the upload would start inside that open and Windows would refuse to replace the file.
    QTRY_VERIFY2_WITH_TIMEOUT(engine->profile().lastSyncedHash == computeFileSha256(localPath),
                              qPrintable(engine->lastError()),
                              10000);
    QCOMPARE(engine->state(), SyncState::Synced);
    QVERIFY(vaultFileContainsEntry(remotePath, password, uuid));
}

void TestQaflCloudSync::oauthLoopbackPkceFlowAndStateCheck()
    {
        QByteArray seenVerifier;
        QByteArray seenCode;
        MockHttpServer tokenServer([&](const HttpRequest& req) {
            HttpResponse resp;
            if (req.method == "POST" && req.path == "/token") {
                const QUrlQuery form(QString::fromUtf8(req.body));
                seenVerifier = form.queryItemValue(QStringLiteral("code_verifier")).toLatin1();
                seenCode = form.queryItemValue(QStringLiteral("code")).toLatin1();
                resp.headers.append({QByteArrayLiteral("Content-Type"), QByteArrayLiteral("application/json")});
                resp.body = QByteArrayLiteral(
                    R"({"access_token":"tok_abc","refresh_token":"ref_xyz","expires_in":3600,"token_type":"Bearer"})");
            } else {
                resp.status = 404;
            }
            return resp;
        });
        QVERIFY(tokenServer.start());

        QNetworkAccessManager netMgr;
        OAuthLoopback oauth(&netMgr);
        oauth.setAutoOpenBrowser(false);
        oauth.setTimeoutMs(10000);

        OAuthEndpointConfig cfg;
        cfg.authorizeUrl = QUrl(QStringLiteral("https://accounts.example.test/auth"));
        cfg.tokenUrl = QUrl(tokenServer.baseUrl().toString() + QStringLiteral("/token"));
        cfg.clientId = QStringLiteral("qafl-test-client");
        cfg.scope = QStringLiteral("drive.file");

        QString err;
        QVERIFY2(oauth.startAuthorization(cfg, &err), qPrintable(err));
        QVERIFY(oauth.listenPort() > 0);

        const QByteArray expectedVerifier = oauth.codeVerifier();
        const QByteArray expectedState = oauth.stateToken();
        QCOMPARE(oauth.codeChallenge(), OAuthLoopback::computeS256Challenge(expectedVerifier));

        QSignalSpy doneSpy(&oauth, &OAuthLoopback::completed);
        QSignalSpy failSpy(&oauth, &OAuthLoopback::failed);

        // Simulate browser redirect back to 127.0.0.1:<port>/callback.
        QTcpSocket browserSim;
        browserSim.connectToHost(QHostAddress::LocalHost, oauth.listenPort());
        QVERIFY(browserSim.waitForConnected(3000));
        const QByteArray getReq = QByteArrayLiteral("GET /callback?code=authcode_99&state=") + expectedState
                                  + QByteArrayLiteral(" HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n");
        browserSim.write(getReq);
        browserSim.flush();

        QTRY_COMPARE_WITH_TIMEOUT(doneSpy.count(), 1, 5000);
        QCOMPARE(failSpy.count(), 0);
        QCOMPARE(seenCode, QByteArrayLiteral("authcode_99"));
        QCOMPARE(seenVerifier, expectedVerifier);
        // Listener torn down & ephemeral secrets scrubbed.
        QCOMPARE(oauth.listenPort(), static_cast<quint16>(0));
        QVERIFY(oauth.codeVerifier().isEmpty());
        QVERIFY(oauth.stateToken().isEmpty());
    }

void TestQaflCloudSync::webDavHttpsEnforcementAndMockSync()
    {
        QByteArray storedBytes = QByteArrayLiteral("initial-ciphertext");
        QByteArray currentEtag = QByteArrayLiteral("\"etag-v1\"");

        MockHttpServer dav([&](const HttpRequest& req) {
            HttpResponse resp;
            if (req.method == "PROPFIND") {
                resp.status = 207;
                resp.statusText = QByteArrayLiteral("Multi-Status");
                resp.body = QByteArrayLiteral(
                    "<?xml version=\"1.0\"?><d:multistatus xmlns:d=\"DAV:\"><d:response><d:propstat>"
                    "<d:prop><d:getetag>")
                    + currentEtag
                    + QByteArrayLiteral("</d:getetag><d:getcontentlength>")
                    + QByteArray::number(storedBytes.size())
                    + QByteArrayLiteral("</d:getcontentlength></d:prop><d:status>HTTP/1.1 200 OK</d:status>"
                                        "</d:propstat></d:response></d:multistatus>");
            } else if (req.method == "GET") {
                resp.headers.append({QByteArrayLiteral("ETag"), currentEtag});
                resp.body = storedBytes;
            } else if (req.method == "PUT") {
                const QByteArray ifMatch = req.headers.value("if-match");
                if (!ifMatch.isEmpty() && ifMatch != currentEtag) {
                    resp.status = 412;
                    resp.statusText = QByteArrayLiteral("Precondition Failed");
                } else {
                    storedBytes = req.body;
                    currentEtag = QByteArrayLiteral("\"etag-v2\"");
                    resp.status = 204;
                    resp.headers.append({QByteArrayLiteral("ETag"), currentEtag});
                }
            }
            return resp;
        });
        QVERIFY(dav.start());

        QNetworkAccessManager netMgr;
        WebDavProvider provider(&netMgr);
        OAuthTokenSet tokens;
        tokens.password = QByteArrayLiteral("app-pass");

        // 1. Plain HTTP to public host MUST be rejected even with allowInsecureLanHttp=true.
        {
            SyncProfile badProfile;
            badProfile.provider = ProviderType::WebDav;
            badProfile.remoteUrl = QStringLiteral("http://cloud.example.com/dav");
            badProfile.remotePath = QStringLiteral("/vault.kdbx");
            badProfile.allowInsecureLanHttp = true;

            QEventLoop loop;
            SyncResult res;
            provider.fetchMetadata(badProfile, tokens, [&](const SyncResult& r) {
                res = r;
                loop.quit();
            });
            if (!res.ok && res.error.isEmpty()) {
                loop.exec();
            }
            QVERIFY(!res.ok);
            QVERIFY(res.error.contains(QStringLiteral("HTTPS"), Qt::CaseInsensitive));
        }

        // 2. Local RFC1918/loopback mock WebDAV PROPFIND + PUT conflict + PUT success.
        SyncProfile prof;
        prof.provider = ProviderType::WebDav;
        prof.remoteUrl = dav.baseUrl().toString();
        prof.remotePath = QStringLiteral("/Qafl/Vault.kdbx");
        prof.username = QStringLiteral("alice");
        prof.allowInsecureLanHttp = true;

        {
            QEventLoop loop;
            SyncResult res;
            provider.fetchMetadata(prof, tokens, [&](const SyncResult& r) {
                res = r;
                loop.quit();
            });
            loop.exec();
            QVERIFY2(res.ok, qPrintable(res.error));
            QCOMPARE(res.meta.etagOrRev, QStringLiteral("\"etag-v1\""));
        }

        // Stale If-Match triggers 412 conflict.
        {
            QEventLoop loop;
            SyncResult res;
            provider.uploadFile(prof, tokens, QByteArrayLiteral("new-bytes"), QStringLiteral("\"stale\""),
                                [&](const SyncResult& r) {
                                    res = r;
                                    loop.quit();
                                });
            loop.exec();
            QVERIFY(!res.ok);
            QVERIFY(res.conflict);
            QCOMPARE(res.httpStatus, 412);
        }

        // Matching If-Match succeeds and updates ETag.
        {
            QEventLoop loop;
            SyncResult res;
            provider.uploadFile(prof, tokens, QByteArrayLiteral("updated-bytes"), QStringLiteral("\"etag-v1\""),
                                [&](const SyncResult& r) {
                                    res = r;
                                    loop.quit();
                                });
            loop.exec();
            QVERIFY2(res.ok, qPrintable(res.error));
            QCOMPARE(res.meta.etagOrRev, QStringLiteral("\"etag-v2\""));
            QCOMPARE(storedBytes, QByteArrayLiteral("updated-bytes"));
        }
    }

void TestQaflCloudSync::googleDriveDropboxOneDriveMockContracts()
    {
        MockHttpServer api([](const HttpRequest& req) {
            HttpResponse resp;
            resp.headers.append({QByteArrayLiteral("Content-Type"), QByteArrayLiteral("application/json")});
            if (req.path.startsWith("/drive/v3/files/file123") && req.path.contains("alt=media")) {
                resp.body = QByteArrayLiteral("gdrive-cipher");
            } else if (req.path.startsWith("/drive/v3/files/file123")) {
                resp.body = QByteArrayLiteral(
                    R"({"id":"file123","name":"Vault.kdbx","headRevisionId":"rev_g1","size":"13"})");
            } else if (req.path == "/2/files/get_metadata") {
                resp.body = QByteArrayLiteral(R"({"id":"id:dbx1","rev":"rev_d1","size":12,"path_display":"/Qafl/Vault.kdbx"})");
            } else if (req.path == "/2/files/upload") {
                resp.status = 409;
                resp.body = QByteArrayLiteral(R"({"error_summary":"path/conflict/file/..."})");
            } else if (req.path.startsWith("/v1.0/me/drive/root:/Apps/Qafl/Vault.kdbx:/content") && req.method == "PUT") {
                resp.body = QByteArrayLiteral(R"({"id":"od1","eTag":"\"od-etag-2\"","size":9})");
            } else if (req.path.startsWith("/v1.0/me/drive/root:/Apps/Qafl/Vault.kdbx")) {
                resp.body = QByteArrayLiteral(R"({"id":"od1","eTag":"\"od-etag-1\"","size":9})");
            } else {
                resp.status = 404;
            }
            return resp;
        });
        QVERIFY(api.start());

        QNetworkAccessManager netMgr;
        OAuthTokenSet tokens;
        tokens.accessToken = QByteArrayLiteral("mock-bearer");

        // Google Drive metadata + download
        {
            GoogleDriveProvider gdrive(&netMgr);
            SyncProfile p;
            p.provider = ProviderType::GoogleDrive;
            p.remoteUrl = api.baseUrl().toString();
            p.remoteFileId = QStringLiteral("file123");

            QEventLoop loop;
            SyncResult res;
            gdrive.downloadFile(p, tokens, [&](const SyncResult& r) {
                res = r;
                loop.quit();
            });
            loop.exec();
            QVERIFY2(res.ok, qPrintable(res.error));
            QCOMPARE(res.data, QByteArrayLiteral("gdrive-cipher"));
            QCOMPARE(res.meta.etagOrRev, QStringLiteral("rev_g1"));
        }

        // Dropbox metadata + conflict detection + fixed 53682 loopback port for exact redirect URI
        {
            QCOMPARE(DropboxProvider::oauthConfig().preferredLoopbackPort, static_cast<quint16>(53682));
            DropboxProvider dbx(&netMgr);
            SyncProfile p;
            p.provider = ProviderType::Dropbox;
            p.remoteUrl = api.baseUrl().toString();
            p.remotePath = QStringLiteral("/Qafl/Vault.kdbx");

            QEventLoop loop;
            SyncResult metaRes;
            dbx.fetchMetadata(p, tokens, [&](const SyncResult& r) {
                metaRes = r;
                loop.quit();
            });
            loop.exec();
            QVERIFY(metaRes.ok);
            QCOMPARE(metaRes.meta.etagOrRev, QStringLiteral("rev_d1"));

            SyncResult upRes;
            dbx.uploadFile(p, tokens, QByteArrayLiteral("bytes"), QStringLiteral("stale"), [&](const SyncResult& r) {
                upRes = r;
                loop.quit();
            });
            loop.exec();
            QVERIFY(upRes.conflict);
        }
    }

void TestQaflCloudSync::threeWayMergeConflictAndPreMergeBackup()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString localPath = dir.filePath(QStringLiteral("LocalVault.kdbx"));
        const QString remotePath = dir.filePath(QStringLiteral("RemoteVault.kdbx"));
        const QString password = QStringLiteral("MasterSyncPass-42!");

        // Create base vault and copy to remote so both share root UUID & master key.
        auto localDb = createSavedVault(localPath, password, QStringLiteral("BaseEntry"));
        QVERIFY(QFile::copy(localPath, remotePath));
        const QByteArray initialHash = computeFileSha256(localPath);

        // Diverge 1: Add "RemoteOnlyEntry" into remotePath.
        {
            auto remoteDb = QSharedPointer<Database>::create();
            QString err;
            QVERIFY2(remoteDb->open(remotePath, makeKey(password), &err), qPrintable(err));
            auto* rEntry = new Entry();
            rEntry->setUuid(QUuid::createUuid());
            rEntry->setTitle(QStringLiteral("RemoteOnlyEntry"));
            rEntry->setGroup(remoteDb->rootGroup());
            QVERIFY2(remoteDb->save(Database::Atomic, {}, &err), qPrintable(err));
        }

        // Diverge 2: Add "LocalOnlyEntry" into localDb and save locally.
        {
            auto* lEntry = new Entry();
            lEntry->setUuid(QUuid::createUuid());
            lEntry->setTitle(QStringLiteral("LocalOnlyEntry"));
            lEntry->setGroup(localDb->rootGroup());
            QString err;
            QVERIFY2(localDb->save(Database::Atomic, {}, &err), qPrintable(err));
        }

        // Run CloudSyncEngine with stale lastSyncedRev/lastSyncedHash -> triggers 3-way merge!
        SyncedFolderProvider provider;
        CloudSyncEngine engine(localDb, &provider, nullptr);
        SyncProfile profile;
        profile.profileId = QStringLiteral("merge-test");
        profile.localFilePath = localPath;
        profile.remotePath = remotePath;
        profile.provider = ProviderType::SyncedFolder;
        profile.lastSyncedRev = QString::fromLatin1(initialHash);
        profile.lastSyncedHash = initialHash;
        profile.enabled = true;
        engine.setProfile(profile);

        QSignalSpy mergeSpy(&engine, &CloudSyncEngine::mergeResolved);
        engine.syncNow();

        QVERIFY2(engine.state() == SyncState::Synced, qPrintable(engine.lastError()));
        QCOMPARE(engine.state(), SyncState::Synced);
        QVERIFY(mergeSpy.count() >= 1);

        // Verify BOTH entries now exist in localDb AND in remotePath!
        QStringList localTitles;
        for (Entry* e : localDb->rootGroup()->entriesRecursive()) {
            localTitles.append(e->title());
        }
        QVERIFY(localTitles.contains(QStringLiteral("BaseEntry")));
        QVERIFY(localTitles.contains(QStringLiteral("LocalOnlyEntry")));
        QVERIFY(localTitles.contains(QStringLiteral("RemoteOnlyEntry")));

        auto verifyRemote = QSharedPointer<Database>::create();
        QString err;
        QVERIFY2(verifyRemote->open(remotePath, makeKey(password), &err), qPrintable(err));
        QStringList remoteTitles;
        for (Entry* e : verifyRemote->rootGroup()->entriesRecursive()) {
            remoteTitles.append(e->title());
        }
        QVERIFY(remoteTitles.contains(QStringLiteral("LocalOnlyEntry")));
        QVERIFY(remoteTitles.contains(QStringLiteral("RemoteOnlyEntry")));

        // Verify a _pre-merge_ rolling backup was created in .qafl-backups/.
        const auto backups = BackupHistory::listBackups(localPath);
        QVERIFY(!backups.isEmpty());
        QVERIFY(backups.first().isPreMerge);
    }

void TestQaflCloudSync::backupHistoryRetentionAndRestoreCopy()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString vaultPath = dir.filePath(QStringLiteral("Personal.kdbx"));
        createSavedVault(vaultPath, QStringLiteral("BackupPass-99"), QStringLiteral("Item1"));

        for (int i = 0; i < 8; ++i) {
            QString err;
            const QString snap = BackupHistory::createSnapshot(vaultPath, false, 5, &err);
            QVERIFY2(!snap.isEmpty(), qPrintable(err));
            QTest::qWait(5);
        }

        const auto list = BackupHistory::listBackups(vaultPath);
        QCOMPARE(list.size(), 5);

        QString err;
        const QString restored = BackupHistory::restoreAsCopy(list.first().filePath, {}, &err);
        QVERIFY2(!restored.isEmpty(), qPrintable(err));
        QVERIFY(QFileInfo::exists(restored));
        QVERIFY(restored != vaultPath);
    }

void TestQaflCloudSync::syncedFolderPathDetection()
    {
        QCOMPARE(SyncedFolderProvider::detectProviderForPath(QStringLiteral("C:/Users/alice/OneDrive/Vault.kdbx")),
                 QStringLiteral("OneDrive"));
        QCOMPARE(SyncedFolderProvider::detectProviderForPath(QStringLiteral("C:/Users/alice/Dropbox/Qafl.kdbx")),
                 QStringLiteral("Dropbox"));
        QCOMPARE(SyncedFolderProvider::detectProviderForPath(QStringLiteral("G:/My Drive/Qafl/Vault.kdbx")),
                 QStringLiteral("Google Drive"));
        QCOMPARE(SyncedFolderProvider::detectProviderForPath(QStringLiteral("C:/Users/alice/Documents/Vault.kdbx")),
                 QString());
    }

void TestQaflCloudSync::relativeBackupPathResolvesBesideVault()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString vaultPath = dir.filePath(QStringLiteral("Passwords.kdbx"));
        auto db = createSavedVault(vaultPath, QStringLiteral("BackupPatternPass-1"), QStringLiteral("First"));

        // Replicate DatabaseWidget::backupFilePath relative resolution: MUST use info.absolutePath(),
        // never info.absoluteFilePath() (which treated Passwords.kdbx as a directory!).
        const QFileInfo info(vaultPath);
        QString backupPath = Tools::substituteBackupFilePath(QStringLiteral("{DB_FILENAME}.old.kdbx"), info.absoluteFilePath());
        QVERIFY(QDir::isRelativePath(backupPath));
        backupPath = QDir::cleanPath(info.absolutePath() + QDir::separator() + backupPath);

        QCOMPARE(QFileInfo(backupPath).absolutePath(), info.absolutePath());
        QVERIFY(!backupPath.contains(QStringLiteral("Passwords.kdbx/")));
        QVERIFY(!backupPath.contains(QStringLiteral("Passwords.kdbx\\")));
        QCOMPARE(QFileInfo(backupPath).fileName(), QStringLiteral("Passwords.old.kdbx"));

        // Saving a modified vault with that backup path MUST succeed and create Passwords.old.kdbx beside it.
        auto* e2 = new Entry();
        e2->setUuid(QUuid::createUuid());
        e2->setTitle(QStringLiteral("Second"));
        e2->setGroup(db->rootGroup());
        QString err;
        QVERIFY2(db->saveAs(vaultPath, Database::Atomic, backupPath, &err), qPrintable(err));
        QVERIFY(QFileInfo::exists(backupPath));
    }

void TestQaflCloudSync::oauthLoopbackChunkedTcpAndClientSecret()
    {
        QByteArray seenSecret;
        QByteArray seenCode;
        MockHttpServer tokenServer([&](const HttpRequest& req) {
            HttpResponse resp;
            if (req.method == "POST" && req.path == "/token") {
                const QUrlQuery form(QString::fromUtf8(req.body));
                seenCode = form.queryItemValue(QStringLiteral("code")).toLatin1();
                seenSecret = form.queryItemValue(QStringLiteral("client_secret")).toLatin1();
                resp.headers.append({QByteArrayLiteral("Content-Type"), QByteArrayLiteral("application/json")});
                resp.body = QByteArrayLiteral(
                    R"({"access_token":"tok_chunk","refresh_token":"ref_chunk","expires_in":3600,"token_type":"Bearer"})");
            } else {
                resp.status = 404;
            }
            return resp;
        });
        QVERIFY(tokenServer.start());

        QNetworkAccessManager netMgr;
        OAuthLoopback oauth(&netMgr);
        oauth.setAutoOpenBrowser(false);
        oauth.setTimeoutMs(10000);

        OAuthEndpointConfig cfg;
        cfg.authorizeUrl = QUrl(QStringLiteral("https://accounts.example.test/auth"));
        cfg.tokenUrl = QUrl(tokenServer.baseUrl().toString() + QStringLiteral("/token"));
        cfg.clientId = QStringLiteral("qafl-desktop-client");
        cfg.clientSecret = QByteArrayLiteral("desktop-secret-xyz");
        cfg.scope = QStringLiteral("drive.file");

        QString err;
        QVERIFY2(oauth.startAuthorization(cfg, &err), qPrintable(err));
        const quint16 port = oauth.listenPort();
        QVERIFY(port > 0);

        // 1) Speculative /favicon.ico probe must get 204 and NOT tear down the listener.
        {
            QTcpSocket favSock;
            favSock.connectToHost(QHostAddress::LocalHost, port);
            QVERIFY(favSock.waitForConnected(3000));
            favSock.write("GET /favicon.ico HTTP/1.1\r\nHost: 127.0.0.1\r\n\r\n");
            favSock.flush();
            QTRY_VERIFY_WITH_TIMEOUT(favSock.bytesAvailable() > 0, 3000);
            const QByteArray favResp = favSock.readAll();
            QVERIFY(favResp.contains("204 No Content"));
            QVERIFY(oauth.listenPort() == port);
        }

        // 2) Chunked TCP browser callback must receive full HTTP 200 HTML without TCP RST and exchange client_secret.
        QSignalSpy doneSpy(&oauth, &OAuthLoopback::completed);
        QSignalSpy failSpy(&oauth, &OAuthLoopback::failed);
        const QByteArray expectedState = oauth.stateToken();

        QTcpSocket browserSim;
        browserSim.connectToHost(QHostAddress::LocalHost, port);
        QVERIFY(browserSim.waitForConnected(3000));
        const QByteArray part1 = QByteArrayLiteral("GET /callback?code=chunk_code_7&state=") + expectedState;
        const QByteArray part2 = QByteArrayLiteral(" HTTP/1.1\r\nHost: 127.0.0.1\r\nUser-Agent: TestBrowser\r\n\r\n");
        browserSim.write(part1);
        browserSim.flush();
        QTest::qWait(30);
        browserSim.write(part2);
        browserSim.flush();

        QByteArray httpReply;
        QTRY_VERIFY_WITH_TIMEOUT(
            (httpReply.append(browserSim.readAll()), httpReply.contains("Connected to Qafl")), 5000);
        QVERIFY(httpReply.startsWith("HTTP/1.1 200 OK"));

        QTRY_COMPARE_WITH_TIMEOUT(doneSpy.count(), 1, 5000);
        QCOMPARE(failSpy.count(), 0);
        QCOMPARE(seenCode, QByteArrayLiteral("chunk_code_7"));
        QCOMPARE(seenSecret, QByteArrayLiteral("desktop-secret-xyz"));

        const auto emittedTokens = doneSpy.first().first().value<OAuthTokenSet>();
        QCOMPARE(emittedTokens.clientSecret, QByteArrayLiteral("desktop-secret-xyz"));

#ifdef Q_OS_WIN
        // Verify clientSecret round-trips encrypted through DPAPI TokenStore.
        QTemporaryDir tokDir;
        QVERIFY(tokDir.isValid());
        TokenStore store(tokDir.path());
        QVERIFY2(store.saveTokens(QStringLiteral("oauth-secret-prof"), emittedTokens, &err), qPrintable(err));
        const auto reloaded = store.loadTokens(QStringLiteral("oauth-secret-prof"), &err);
        QVERIFY2(reloaded.has_value(), qPrintable(err));
        QCOMPARE(reloaded->clientSecret, QByteArrayLiteral("desktop-secret-xyz"));
#endif
    }

void TestQaflCloudSync::storageModeSwitchingAndCloudOnlyCacheWipe()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString cfgDir = dir.filePath(QStringLiteral("cfg"));
        const QString localVault = dir.filePath(QStringLiteral("MyVault.kdbx"));
        const QString remoteVault = dir.filePath(QStringLiteral("RemoteVault.kdbx"));
        const QString restoredLocal = dir.filePath(QStringLiteral("RestoredLocal.kdbx"));

        auto db = createSavedVault(localVault, QStringLiteral("ModePass-77!"), QStringLiteral("CloudModeItem"));
        QVERIFY(QFile::copy(localVault, remoteVault));

        CloudSyncManager mgr(nullptr, cfgDir);
        SyncProfile prof;
        prof.profileId = QStringLiteral("mode-prof-1");
        prof.localFilePath = localVault;
        prof.remotePath = remoteVault;
        prof.provider = ProviderType::SyncedFolder;
        prof.storageMode = StorageMode::CloudAndLocal;
        prof.lastSyncedRev = QString::fromLatin1(computeFileSha256(remoteVault));
        prof.lastSyncedAtUtc = QDateTime::currentDateTimeUtc();
        prof.enabled = true;

        QString err;
        QVERIFY2(mgr.upsertProfile(prof, &err), qPrintable(err));

        // 1) Switch CloudAndLocal -> CloudOnly: stages into cloud-cache/<profileId>.kdbx.
        const QString cachePath = mgr.switchStorageMode(localVault, StorageMode::CloudOnly, {}, &err);
        QVERIFY2(!cachePath.isEmpty(), qPrintable(err));
        QVERIFY(mgr.isCloudCachePath(cachePath));
        QVERIFY(QFileInfo::exists(cachePath));
        const auto cloudOnlyProf = mgr.profileForVault(cachePath);
        QVERIFY(cloudOnlyProf.has_value());
        QCOMPARE(cloudOnlyProf->storageMode, StorageMode::CloudOnly);

        // 2) Switch CloudOnly -> CloudAndLocal: copies to permanent path & scrubs cache file.
        const QString backToLocal = mgr.switchStorageMode(cachePath, StorageMode::CloudAndLocal, restoredLocal, &err);
        QCOMPARE(backToLocal, restoredLocal);
        QVERIFY(QFileInfo::exists(restoredLocal));
        QVERIFY(!QFileInfo::exists(cachePath));

        // 3) Switch back to CloudOnly and verify detachDatabase() securely wipes temporary cache on lock!
        const QString cachePath2 = mgr.switchStorageMode(restoredLocal, StorageMode::CloudOnly, {}, &err);
        QVERIFY2(!cachePath2.isEmpty(), qPrintable(err));
        QVERIFY(QFileInfo::exists(cachePath2));
        mgr.detachDatabase(cachePath2);
        QVERIFY(!QFileInfo::exists(cachePath2));

        // 4) Switch CloudAndLocal -> LocalOnly removes profile while keeping permanent local vault.
        QVERIFY2(mgr.upsertProfile(prof, &err), qPrintable(err));
        const QString localOnlyPath = mgr.switchStorageMode(localVault, StorageMode::LocalOnly, {}, &err);
        QCOMPARE(localOnlyPath, localVault);
        QVERIFY(!mgr.profileForVault(localVault).has_value());
        QVERIFY(QFileInfo::exists(localVault));
    }

void TestQaflCloudSync::googleDriveFullLifecycleAndErrorSurfacing()
    {
        bool folderCreated = false;
        bool fileCreated = false;
        bool patchHadIfMatch = false;
        bool simulateDisabledApi = false;
        QByteArray storedCiphertext;
        QByteArray currentRev = QByteArrayLiteral("rev_1");

        MockHttpServer api([&](const HttpRequest& req) {
            HttpResponse resp;
            resp.headers.append({QByteArrayLiteral("Content-Type"), QByteArrayLiteral("application/json")});
            if (simulateDisabledApi) {
                resp.status = 403;
                resp.statusText = QByteArrayLiteral("Forbidden");
                resp.body = QByteArrayLiteral(
                    R"({"error":{"code":403,"message":"Google Drive API has not been used in project 123 or it is disabled.","errors":[{"reason":"accessNotConfigured"}]}})");
                return resp;
            }
            if (req.method == "GET" && req.path.startsWith("/drive/v3/files?")) {
                if (req.path.contains("google-apps.folder")) {
                    resp.body = folderCreated ? QByteArrayLiteral(R"({"files":[{"id":"fld_qafl"}]})")
                                              : QByteArrayLiteral(R"({"files":[]})");
                } else {
                    resp.body = fileCreated
                                    ? (QByteArrayLiteral(R"({"files":[{"id":"drv_file_1","name":"Vault.kdbx","headRevisionId":")")
                                       + currentRev + QByteArrayLiteral(R"(","size":")")
                                       + QByteArray::number(storedCiphertext.size()) + QByteArrayLiteral(R"("}]})"))
                                    : QByteArrayLiteral(R"({"files":[]})");
                }
            } else if (req.method == "POST" && req.path.startsWith("/drive/v3/files")) {
                folderCreated = true;
                resp.body = QByteArrayLiteral(R"({"id":"fld_qafl"})");
            } else if (req.method == "POST" && req.path.startsWith("/upload/drive/v3/files")) {
                fileCreated = true;
                storedCiphertext = QByteArrayLiteral("kdbx-v1-bytes");
                currentRev = QByteArrayLiteral("rev_1");
                resp.body = QByteArrayLiteral(
                    R"({"id":"drv_file_1","name":"Vault.kdbx","headRevisionId":"rev_1","size":"13"})");
            } else if (req.method == "GET" && req.path.startsWith("/drive/v3/files/drv_file_1")
                       && req.path.contains("alt=media")) {
                resp.headers.clear();
                resp.headers.append({QByteArrayLiteral("Content-Type"), QByteArrayLiteral("application/octet-stream")});
                resp.body = storedCiphertext;
            } else if (req.method == "GET" && req.path.startsWith("/drive/v3/files/drv_file_1")) {
                resp.body = QByteArrayLiteral(R"({"id":"drv_file_1","name":"Vault.kdbx","headRevisionId":")")
                            + currentRev + QByteArrayLiteral(R"(","size":")")
                            + QByteArray::number(storedCiphertext.size()) + QByteArrayLiteral(R"("})");
            } else if (req.method == "PATCH" && req.path.startsWith("/upload/drive/v3/files/drv_file_1")) {
                if (req.headers.contains("if-match")) {
                    patchHadIfMatch = true;
                    resp.status = 412;
                    resp.statusText = QByteArrayLiteral("Precondition Failed");
                    resp.body = QByteArrayLiteral(R"({"error":{"code":412,"message":"If-Match not supported"}})");
                    return resp;
                }
                storedCiphertext = req.body;
                currentRev = QByteArrayLiteral("rev_2");
                resp.body = QByteArrayLiteral(R"({"id":"drv_file_1","name":"Vault.kdbx","headRevisionId":"rev_2","size":")")
                            + QByteArray::number(storedCiphertext.size()) + QByteArrayLiteral(R"("})");
            } else {
                resp.status = 404;
                resp.statusText = QByteArrayLiteral("Not Found");
            }
            return resp;
        });
        QVERIFY(api.start());

        QNetworkAccessManager netMgr;
        GoogleDriveProvider gdrive(&netMgr);
        OAuthTokenSet tokens;
        tokens.accessToken = QByteArrayLiteral("mock-gdrive-bearer");

        SyncProfile p;
        p.provider = ProviderType::GoogleDrive;
        p.remoteUrl = api.baseUrl().toString();
        p.remotePath = QStringLiteral("Qafl/Vault.kdbx");

        const auto runOp = [&](std::function<void(SyncCallback)> fn) {
            QEventLoop loop;
            SyncResult res;
            fn([&](const SyncResult& r) {
                res = r;
                loop.quit();
            });
            loop.exec();
            return res;
        };

        // 1) Initial stat -> not found (not an error!).
        const SyncResult stat1 = runOp([&](SyncCallback cb) { gdrive.fetchMetadata(p, tokens, std::move(cb)); });
        QVERIFY2(stat1.ok, qPrintable(stat1.error));
        QVERIFY(stat1.notFound);

        // 2) Initial upload -> creates Qafl folder + POST multipart upload.
        const SyncResult up1 = runOp([&](SyncCallback cb) {
            gdrive.uploadFile(p, tokens, QByteArrayLiteral("kdbx-v1-bytes"), {}, std::move(cb));
        });
        QVERIFY2(up1.ok, qPrintable(up1.error));
        QVERIFY(folderCreated);
        QVERIFY(fileCreated);
        QCOMPARE(up1.meta.fileId, QStringLiteral("drv_file_1"));
        QCOMPARE(up1.meta.etagOrRev, QStringLiteral("rev_1"));
        p.remoteFileId = up1.meta.fileId;

        // 3) Stat hit -> rev_1.
        const SyncResult stat2 = runOp([&](SyncCallback cb) { gdrive.fetchMetadata(p, tokens, std::move(cb)); });
        QVERIFY2(stat2.ok, qPrintable(stat2.error));
        QVERIFY(!stat2.notFound);
        QCOMPARE(stat2.meta.etagOrRev, QStringLiteral("rev_1"));

        // 4) Update upload -> PATCH without If-Match header -> rev_2.
        const SyncResult up2 = runOp([&](SyncCallback cb) {
            gdrive.uploadFile(p, tokens, QByteArrayLiteral("kdbx-v2-updated-bytes"), QStringLiteral("rev_1"), std::move(cb));
        });
        QVERIFY2(up2.ok, qPrintable(up2.error));
        QVERIFY(!patchHadIfMatch);
        QCOMPARE(up2.meta.etagOrRev, QStringLiteral("rev_2"));

        // 5) Download returns updated bytes.
        const SyncResult dl = runOp([&](SyncCallback cb) { gdrive.downloadFile(p, tokens, std::move(cb)); });
        QVERIFY2(dl.ok, qPrintable(dl.error));
        QCOMPARE(dl.data, QByteArrayLiteral("kdbx-v2-updated-bytes"));

        // 6) Google API 403 JSON error message is surfaced verbatim for the user.
        simulateDisabledApi = true;
        const SyncResult errRes = runOp([&](SyncCallback cb) { gdrive.fetchMetadata(p, tokens, std::move(cb)); });
        QVERIFY(!errRes.ok);
        QVERIFY(errRes.error.contains(QStringLiteral("Google Drive API has not been used")));
        QVERIFY(errRes.error.contains(QStringLiteral("accessNotConfigured")));
    }

void TestQaflCloudSync::listVaultsAcrossProviders()
    {
        // 1) Google Drive listVaults filters to .kdbx files.
        MockHttpServer gdriveApi([](const HttpRequest& req) {
            HttpResponse resp;
            resp.headers.append({QByteArrayLiteral("Content-Type"), QByteArrayLiteral("application/json")});
            if (req.method == "GET" && req.path.startsWith("/drive/v3/files")) {
                resp.body = QByteArrayLiteral(
                    R"({"files":[)"
                    R"({"id":"gd_1","name":"Personal.kdbx","size":"4096","headRevisionId":"r1","modifiedTime":"2026-12-06T12:00:00Z"},)"
                    R"({"id":"gd_2","name":"Notes.txt","size":"120","headRevisionId":"r2","modifiedTime":"2026-12-06T11:00:00Z"},)"
                    R"({"id":"gd_3","name":"Work.kdbx","size":"8192","headRevisionId":"r3","modifiedTime":"2026-12-05T10:00:00Z"})"
                    R"(]})");
            } else {
                resp.status = 404;
                resp.statusText = QByteArrayLiteral("Not Found");
            }
            return resp;
        });
        QVERIFY(gdriveApi.start());

        QNetworkAccessManager netMgr;
        GoogleDriveProvider gdrive(&netMgr);
        OAuthTokenSet tokens;
        tokens.accessToken = QByteArrayLiteral("mock-token");
        SyncProfile gdProf;
        gdProf.provider = ProviderType::GoogleDrive;
        gdProf.remoteUrl = gdriveApi.baseUrl().toString();

        const auto runList = [](std::function<void(ListVaultsCallback)> fn) {
            ListVaultsResult out;
            bool done = false;
            QEventLoop loop;
            QTimer::singleShot(5000, &loop, &QEventLoop::quit);
            fn([&](const ListVaultsResult& r) {
                out = r;
                done = true;
                loop.quit();
            });
            if (!done) {
                loop.exec();
            }
            if (!done) {
                out.ok = false;
                out.error = QStringLiteral("listVaults timed out");
            }
            return out;
        };

        const ListVaultsResult gdRes = runList([&](ListVaultsCallback cb) {
            gdrive.listVaults(gdProf, tokens, std::move(cb));
        });
        QVERIFY2(gdRes.ok, qPrintable(gdRes.error));
        QCOMPARE(gdRes.vaults.size(), 2);
        QCOMPARE(gdRes.vaults.at(0).fileId, QStringLiteral("gd_1"));
        QCOMPARE(gdRes.vaults.at(0).fileName, QStringLiteral("Personal.kdbx"));
        QCOMPARE(gdRes.vaults.at(1).fileName, QStringLiteral("Work.kdbx"));

        // 2) Dropbox listVaults falls back from missing /Qafl folder to root recursive listing.
        bool triedQafl = false;
        bool triedRoot = false;
        MockHttpServer dbxApi([&](const HttpRequest& req) {
            HttpResponse resp;
            resp.headers.append({QByteArrayLiteral("Content-Type"), QByteArrayLiteral("application/json")});
            if (req.method == "POST" && req.path == "/2/files/list_folder") {
                const QJsonObject body = QJsonDocument::fromJson(req.body).object();
                const QString path = body.value(QStringLiteral("path")).toString();
                if (path == QLatin1String("/Qafl")) {
                    triedQafl = true;
                    resp.status = 409;
                    resp.statusText = QByteArrayLiteral("Conflict");
                    resp.body = QByteArrayLiteral(R"({"error_summary":"path/not_found/.."})");
                } else {
                    triedRoot = true;
                    resp.body = QByteArrayLiteral(
                        R"({"entries":[)"
                        R"({".tag":"folder","name":"Backups","path_display":"/Backups"},)"
                        R"({".tag":"file","id":"id:dbx1","name":"Home.kdbx","path_display":"/Home.kdbx","rev":"revA","size":2048,"server_modified":"2026-12-06T15:00:00Z"},)"
                        R"({".tag":"file","id":"id:dbx2","name":"readme.md","path_display":"/readme.md","rev":"revB","size":50,"server_modified":"2026-12-06T16:00:00Z"})"
                        R"(]})");
                }
            }
            return resp;
        });
        QVERIFY(dbxApi.start());

        DropboxProvider dbx(&netMgr);
        SyncProfile dbxProf;
        dbxProf.provider = ProviderType::Dropbox;
        dbxProf.remoteUrl = dbxApi.baseUrl().toString();

        const ListVaultsResult dbxRes = runList([&](ListVaultsCallback cb) {
            dbx.listVaults(dbxProf, tokens, std::move(cb));
        });
        QVERIFY2(dbxRes.ok, qPrintable(dbxRes.error));
        QVERIFY(triedQafl);
        QVERIFY(triedRoot);
        QCOMPARE(dbxRes.vaults.size(), 1);
        QCOMPARE(dbxRes.vaults.at(0).fileName, QStringLiteral("Home.kdbx"));
        QCOMPARE(dbxRes.vaults.at(0).remotePath, QStringLiteral("/Home.kdbx"));

        // 3) SyncedFolder listVaults scans root + Qafl/ and skips backup files.
        QTemporaryDir syncDir;
        QVERIFY(syncDir.isValid());
        QVERIFY(QDir(syncDir.path()).mkpath(QStringLiteral("Qafl")));
        const auto touchFile = [](const QString& path) {
            QFile f(path);
            QVERIFY(f.open(QIODevice::WriteOnly));
            f.write("kdbx");
            f.close();
        };
        touchFile(QDir(syncDir.path()).filePath(QStringLiteral("RootVault.kdbx")));
        touchFile(QDir(syncDir.path()).filePath(QStringLiteral("RootVault.old.kdbx")));
        touchFile(QDir(syncDir.path()).filePath(QStringLiteral("Qafl/Mobile.kdbx")));
        touchFile(QDir(syncDir.path()).filePath(QStringLiteral("Qafl/Mobile_pre-merge_20261206.kdbx")));

        SyncedFolderProvider synced;
        SyncProfile sfProf;
        sfProf.provider = ProviderType::SyncedFolder;
        sfProf.remotePath = syncDir.path();

        const ListVaultsResult sfRes = runList([&](ListVaultsCallback cb) {
            synced.listVaults(sfProf, {}, std::move(cb));
        });
        QVERIFY2(sfRes.ok, qPrintable(sfRes.error));
        QCOMPARE(sfRes.vaults.size(), 2);
        QStringList sfNames;
        for (const auto& v : sfRes.vaults) {
            sfNames.append(v.fileName);
        }
        QVERIFY(sfNames.contains(QStringLiteral("RootVault.kdbx")));
        QVERIFY(sfNames.contains(QStringLiteral("Mobile.kdbx")));
    }

void TestQaflCloudSync::cloudOnlyReopenDownloadsWipedCache()
    {
#ifndef Q_OS_WIN
        QSKIP("DPAPI token round-trip test runs on Windows.");
#else
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());

        const QString seedPath = QDir(tmp.path()).filePath(QStringLiteral("CloudSeed.kdbx"));
        auto seedDb = createSavedVault(seedPath, QStringLiteral("CloudOnlyPass!9"), QStringLiteral("CloudEntry"));
        QFile seedFile(seedPath);
        QVERIFY(seedFile.open(QIODevice::ReadOnly));
        const QByteArray encryptedVaultBytes = seedFile.readAll();
        seedFile.close();
        QVERIFY(!encryptedVaultBytes.isEmpty());

        int downloadCount = 0;
        MockHttpServer gdriveApi([&](const HttpRequest& req) {
            HttpResponse resp;
            if (req.method == "GET" && req.path == "/drive/v3/files/drv_cloud_only?alt=media") {
                ++downloadCount;
                resp.headers.append({QByteArrayLiteral("Content-Type"), QByteArrayLiteral("application/octet-stream")});
                resp.body = encryptedVaultBytes;
            } else if (req.method == "GET" && req.path.startsWith("/drive/v3/files/drv_cloud_only")) {
                resp.headers.append({QByteArrayLiteral("Content-Type"), QByteArrayLiteral("application/json")});
                resp.body = QByteArrayLiteral(
                                R"({"id":"drv_cloud_only","name":"CloudSeed.kdbx","headRevisionId":"rev_1","trashed":false,"size":")")
                            + QByteArray::number(encryptedVaultBytes.size()) + QByteArrayLiteral(R"("})");
            } else {
                resp.status = 404;
                resp.statusText = QByteArrayLiteral("Not Found");
            }
            return resp;
        });
        QVERIFY(gdriveApi.start());

        QNetworkAccessManager netMgr;
        CloudSyncManager mgr(&netMgr, QDir(tmp.path()).filePath(QStringLiteral("cfg")));

        SyncProfile profile;
        profile.profileId = QStringLiteral("cloud-only-reopen-1");
        profile.localFilePath = seedPath;
        profile.provider = ProviderType::GoogleDrive;
        profile.storageMode = StorageMode::CloudAndLocal;
        profile.displayProvider = QStringLiteral("Google Drive");
        profile.remoteFileId = QStringLiteral("drv_cloud_only");
        profile.remotePath = QStringLiteral("/Qafl/CloudSeed.kdbx");
        profile.remoteUrl = gdriveApi.baseUrl().toString();
        profile.lastSyncedRev = QStringLiteral("rev_1");
        profile.lastSyncedAtUtc = QDateTime::currentDateTimeUtc();
        profile.enabled = true;

        OAuthTokenSet tokens;
        tokens.accessToken = QByteArrayLiteral("valid-gdrive-token");
        tokens.refreshToken = QByteArrayLiteral("valid-gdrive-refresh");
        QString err;
        QVERIFY2(mgr.tokenStore()->saveTokens(profile.profileId, tokens, &err), qPrintable(err));
        QVERIFY2(mgr.upsertProfile(profile, &err), qPrintable(err));

        // Reusable token lookup finds the Google Drive account automatically.
        const auto reused = mgr.findReusableTokensForProvider(ProviderType::GoogleDrive);
        QVERIFY(reused.has_value());
        QCOMPARE(reused->accessToken, tokens.accessToken);

        // Switch to CloudOnly -> moves active path into ephemeral cloud-cache.
        const QString cachePath = mgr.switchStorageMode(seedPath, StorageMode::CloudOnly, {}, &err);
        QVERIFY2(!cachePath.isEmpty(), qPrintable(err));
        QVERIFY(QFileInfo::exists(cachePath));
        QVERIFY(mgr.isCloudOnlyProfilePath(cachePath));
        QCOMPARE(mgr.providerDisplayNameForPath(cachePath), QStringLiteral("Google Drive"));

        // Detaching on lock/close securely wipes the temporary cache file.
        seedDb->setFilePath(cachePath);
        mgr.attachDatabase(seedDb);
        mgr.detachDatabase(cachePath);
        QVERIFY(!QFileInfo::exists(cachePath));

        // Reopen triggers ensureCloudOnlyCacheReady -> downloads encrypted .kdbx from Google Drive.
        bool readyOk = false;
        bool readyDone = false;
        QString readyErr;
        {
            QEventLoop loop;
            QTimer::singleShot(5000, &loop, &QEventLoop::quit);
            mgr.ensureCloudOnlyCacheReady(cachePath, [&](bool ok, const QString& e) {
                readyOk = ok;
                readyErr = e;
                readyDone = true;
                loop.quit();
            });
            if (!readyDone) {
                loop.exec();
            }
        }
        QVERIFY(readyDone);
        QVERIFY2(readyOk, qPrintable(readyErr));
        QCOMPARE(downloadCount, 1);
        QVERIFY(QFileInfo::exists(cachePath));

        // Downloaded ciphertext unlocks cleanly with the master password and preserves vault data.
        auto reopened = QSharedPointer<Database>::create();
        QString openErr;
        QVERIFY2(reopened->open(cachePath, makeKey(QStringLiteral("CloudOnlyPass!9")), &openErr), qPrintable(openErr));
        QCOMPARE(reopened->rootGroup()->entries().size(), 1);
        QCOMPARE(reopened->rootGroup()->entries().first()->title(), QStringLiteral("CloudEntry"));
#endif
    }

void TestQaflCloudSync::backupHistoryExcludesUnrelatedPrefixVaults()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        const QString mainVault = QDir(dir.path()).filePath(QStringLiteral("Passwords.kdbx"));
        createSavedVault(mainVault, QStringLiteral("BackupFilter!1"), QStringLiteral("Main"));

        // Unrelated active vault sharing the "Passwords" prefix must NOT be listed as a backup!
        const QString unrelatedVault = QDir(dir.path()).filePath(QStringLiteral("Passwordscloud1.kdbx"));
        createSavedVault(unrelatedVault, QStringLiteral("BackupFilter!1"), QStringLiteral("Other"));

        // Genuine .old.kdbx and .qafl-backups snapshot MUST be listed.
        const QString oldBackup = QDir(dir.path()).filePath(QStringLiteral("Passwords.old.kdbx"));
        QVERIFY(QFile::copy(mainVault, oldBackup));
        QString snapErr;
        const QString snap = BackupHistory::createSnapshot(mainVault, false, 10, &snapErr);
        QVERIFY2(!snap.isEmpty(), qPrintable(snapErr));

        // Unrelated snapshot inside .qafl-backups must NOT be listed.
        const QString otherSnap = QDir(BackupHistory::backupDirectoryFor(mainVault))
                                      .filePath(QStringLiteral("Passwordscloud1_20261206-120000-000.kdbx"));
        QVERIFY(QFile::copy(unrelatedVault, otherSnap));

        const auto backups = BackupHistory::listBackups(mainVault, 10);
        QStringList names;
        for (const auto& b : backups) {
            names.append(b.fileName);
        }
        QCOMPARE(backups.size(), 2);
        QVERIFY(names.contains(QStringLiteral("Passwords.old.kdbx")));
        QVERIFY(names.contains(QFileInfo(snap).fileName()));
        QVERIFY(!names.contains(QStringLiteral("Passwordscloud1.kdbx")));
        QVERIFY(!names.contains(QStringLiteral("Passwordscloud1_20261206-120000-000.kdbx")));
    }

void TestQaflCloudSync::switchStorageModeMigratesRecentOpenedAndActiveConfigKeys()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        const QString desktopVault = QDir(dir.path()).filePath(QStringLiteral("Passwords.kdbx"));
        const QString remoteVault = QDir(dir.path()).filePath(QStringLiteral("remote.kdbx"));
        const QString restoredVault = QDir(dir.path()).filePath(QStringLiteral("Restored.kdbx"));
        createSavedVault(desktopVault, QStringLiteral("Migrate!1"), QStringLiteral("Item"));
        QVERIFY(QFile::copy(desktopVault, remoteVault));

        config()->set(Config::RememberLastDatabases, true);
        config()->set(Config::LastDatabases, QStringList{QDir::toNativeSeparators(desktopVault)});
        config()->set(Config::LastOpenedDatabases, QStringList{QDir::toNativeSeparators(desktopVault)});
        config()->set(Config::LastActiveDatabase, QDir::toNativeSeparators(desktopVault));

        CloudSyncManager mgr(nullptr, QDir(dir.path()).filePath(QStringLiteral("cfg")));
        SyncProfile prof;
        prof.profileId = QStringLiteral("migrate-prof-1");
        prof.vaultDisplayName = QStringLiteral("Passwords");
        prof.localFilePath = desktopVault;
        prof.remotePath = remoteVault;
        prof.provider = ProviderType::SyncedFolder;
        prof.storageMode = StorageMode::CloudAndLocal;
        prof.lastSyncedRev = QString::fromLatin1(computeFileSha256(remoteVault));
        prof.lastSyncedAtUtc = QDateTime::currentDateTimeUtc();
        prof.enabled = true;

        QString err;
        QVERIFY2(mgr.upsertProfile(prof, &err), qPrintable(err));

        // Switch to CloudOnly -> migrates all three Config keys & records previousLocalPath.
        const QString cachePath = mgr.switchStorageMode(desktopVault, StorageMode::CloudOnly, {}, &err);
        QVERIFY2(!cachePath.isEmpty(), qPrintable(err));
        const QString nativeCache = QDir::toNativeSeparators(cachePath);
        const QString nativeDesktop = QDir::toNativeSeparators(desktopVault);

        const QStringList lastDbs = config()->get(Config::LastDatabases).toStringList();
        const QStringList openedDbs = config()->get(Config::LastOpenedDatabases).toStringList();
        const QString activeDb = config()->get(Config::LastActiveDatabase).toString();
        QVERIFY(lastDbs.contains(nativeCache));
        QVERIFY(!lastDbs.contains(nativeDesktop));
        QVERIFY(openedDbs.contains(nativeCache));
        QVERIFY(!openedDbs.contains(nativeDesktop));
        QCOMPARE(activeDb, nativeCache);

        // Even if user deletes the old Desktop file and a legacy shortcut still points to it,
        // resolveMigratedVaultPath redirects cleanly to the active CloudOnly cache path.
        QVERIFY(QFile::remove(desktopVault));
        QCOMPARE(mgr.resolveMigratedVaultPath(desktopVault), cachePath);

        // Switch back to CloudAndLocal -> migrates all three Config keys again.
        const QString backPath = mgr.switchStorageMode(cachePath, StorageMode::CloudAndLocal, restoredVault, &err);
        QCOMPARE(backPath, restoredVault);
        const QString nativeRestored = QDir::toNativeSeparators(restoredVault);
        QVERIFY(config()->get(Config::LastDatabases).toStringList().contains(nativeRestored));
        QVERIFY(!config()->get(Config::LastDatabases).toStringList().contains(nativeCache));
        QCOMPARE(config()->get(Config::LastActiveDatabase).toString(), nativeRestored);
    }

void TestQaflCloudSync::cloudAndLocalMissingFileAutoRecoversFromCloud()
    {
#ifndef Q_OS_WIN
        QSKIP("DPAPI token round-trip test runs on Windows.");
#else
        QTemporaryDir tmp;
        QVERIFY(tmp.isValid());

        const QString localPath = QDir(tmp.path()).filePath(QStringLiteral("DesktopVault.kdbx"));
        createSavedVault(localPath, QStringLiteral("RecoverLocal!2"), QStringLiteral("RecoveredEntry"));
        QFile f(localPath);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QByteArray encryptedBytes = f.readAll();
        f.close();
        QVERIFY(!encryptedBytes.isEmpty());

        int dlHits = 0;
        MockHttpServer gdriveApi([&](const HttpRequest& req) {
            HttpResponse resp;
            if (req.method == "GET" && req.path == "/drive/v3/files/drv_local_rec?alt=media") {
                ++dlHits;
                resp.headers.append({QByteArrayLiteral("Content-Type"), QByteArrayLiteral("application/octet-stream")});
                resp.body = encryptedBytes;
            } else if (req.method == "GET" && req.path.startsWith("/drive/v3/files/drv_local_rec")) {
                resp.headers.append({QByteArrayLiteral("Content-Type"), QByteArrayLiteral("application/json")});
                resp.body = QByteArrayLiteral(
                                R"({"id":"drv_local_rec","name":"DesktopVault.kdbx","headRevisionId":"r1","trashed":false,"size":")")
                            + QByteArray::number(encryptedBytes.size()) + QByteArrayLiteral(R"("})");
            } else {
                resp.status = 404;
                resp.statusText = QByteArrayLiteral("Not Found");
            }
            return resp;
        });
        QVERIFY(gdriveApi.start());

        QNetworkAccessManager netMgr;
        CloudSyncManager mgr(&netMgr, QDir(tmp.path()).filePath(QStringLiteral("cfg")));

        SyncProfile profile;
        profile.profileId = QStringLiteral("cloud-local-recover-1");
        profile.vaultDisplayName = QStringLiteral("DesktopVault");
        profile.localFilePath = localPath;
        profile.provider = ProviderType::GoogleDrive;
        profile.storageMode = StorageMode::CloudAndLocal;
        profile.displayProvider = QStringLiteral("Google Drive");
        profile.remoteFileId = QStringLiteral("drv_local_rec");
        profile.remotePath = QStringLiteral("Qafl/DesktopVault.kdbx");
        profile.remoteUrl = gdriveApi.baseUrl().toString();
        profile.enabled = true;

        OAuthTokenSet tokens;
        tokens.accessToken = QByteArrayLiteral("mock-recover-token");
        QString err;
        QVERIFY2(mgr.tokenStore()->saveTokens(profile.profileId, tokens, &err), qPrintable(err));
        QVERIFY2(mgr.upsertProfile(profile, &err), qPrintable(err));

        // User deletes the local file in CloudAndLocal mode: NOT CloudOnly, but still recoverable!
        QVERIFY(QFile::remove(localPath));
        QVERIFY(!QFileInfo::exists(localPath));
        QVERIFY(!mgr.isCloudOnlyProfilePath(localPath));
        QVERIFY(mgr.isCloudRecoverableProfilePath(localPath));

        bool ok = false;
        bool done = false;
        QString dlErr;
        {
            QEventLoop loop;
            QTimer::singleShot(5000, &loop, &QEventLoop::quit);
            mgr.ensureCloudVaultReady(localPath, [&](bool resOk, const QString& e) {
                ok = resOk;
                dlErr = e;
                done = true;
                loop.quit();
            });
            if (!done) {
                loop.exec();
            }
        }
        QVERIFY(done);
        QVERIFY2(ok, qPrintable(dlErr));
        QCOMPARE(dlHits, 1);
        QVERIFY(QFileInfo::exists(localPath));

        auto reopened = QSharedPointer<Database>::create();
        QString openErr;
        QVERIFY2(reopened->open(localPath, makeKey(QStringLiteral("RecoverLocal!2")), &openErr), qPrintable(openErr));
        QCOMPARE(reopened->rootGroup()->entries().first()->title(), QStringLiteral("RecoveredEntry"));
#endif
    }

void TestQaflCloudSync::cloudOnlyFriendlyDisplayNameHidesUuidPath()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        const QString cfgDir = QDir(dir.path()).filePath(QStringLiteral("cfg"));

        QString cachePath1;
        QString cachePath2;
        {
            CloudSyncManager mgr(nullptr, cfgDir);
            SyncProfile p1;
            p1.profileId = QStringLiteral("550e8400-e29b-41d4-a716-446655440000");
            p1.vaultDisplayName = QStringLiteral("Personal Vault");
            p1.localFilePath = mgr.cloudCachePathForProfile(p1.profileId);
            p1.previousLocalPath = QDir(dir.path()).filePath(QStringLiteral("OldPersonal.kdbx"));
            p1.provider = ProviderType::GoogleDrive;
            p1.storageMode = StorageMode::CloudOnly;
            p1.displayProvider = QStringLiteral("Google Drive");
            p1.remotePath = QStringLiteral("Qafl/Personal Vault.kdbx");
            p1.enabled = true;
            cachePath1 = p1.localFilePath;

            SyncProfile p2;
            p2.profileId = QStringLiteral("660e8400-e29b-41d4-a716-446655440001");
            p2.localFilePath = mgr.cloudCachePathForProfile(p2.profileId);
            p2.provider = ProviderType::Dropbox;
            p2.storageMode = StorageMode::CloudOnly;
            p2.displayProvider = QStringLiteral("Dropbox");
            p2.remotePath = QStringLiteral("/Qafl/Work.kdbx");
            p2.enabled = true;
            cachePath2 = p2.localFilePath;

            QString err;
            QVERIFY2(mgr.upsertProfile(p1, &err), qPrintable(err));
            QVERIFY2(mgr.upsertProfile(p2, &err), qPrintable(err));
        }

        // Reload fresh manager from cloud-sync.json to verify persistence.
        CloudSyncManager reloaded(nullptr, cfgDir);
        QCOMPARE(reloaded.displayNameForVaultPath(cachePath1), QStringLiteral("Personal Vault"));
        const QString loc1 = reloaded.displayLocationForVaultPath(cachePath1);
        QVERIFY(loc1.contains(QStringLiteral("Google Drive")));
        QVERIFY(loc1.contains(QStringLiteral("Cloud only")));
        QVERIFY(!loc1.contains(QStringLiteral("550e8400")));
        QVERIFY(!loc1.contains(QStringLiteral("cloud-cache")));

        // Fallback when vaultDisplayName is empty derives from remotePath, never the UUID filename.
        QCOMPARE(reloaded.displayNameForVaultPath(cachePath2), QStringLiteral("Work"));
        QCOMPARE(reloaded.resolveMigratedVaultPath(QDir(dir.path()).filePath(QStringLiteral("OldPersonal.kdbx"))),
                 cachePath1);
    }

void TestQaflCloudSync::cloudCreationSavesDirectlyAndRegistersProfile()
    {
#ifndef Q_OS_WIN
        QSKIP("DPAPI token round-trip test runs on Windows.");
#else
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        bool uploaded = false;
        MockHttpServer gdriveApi([&](const HttpRequest& req) {
            HttpResponse resp;
            resp.headers.append({QByteArrayLiteral("Content-Type"), QByteArrayLiteral("application/json")});
            if (req.method == "GET" && req.path.startsWith("/drive/v3/files?")) {
                const QString q = QUrlQuery(QUrl(QString::fromUtf8(req.path))).queryItemValue(
                    QStringLiteral("q"), QUrl::FullyDecoded);
                if (q.contains(QLatin1String("mimeType = 'application/vnd.google-apps.folder'"))) {
                    resp.body = QByteArrayLiteral(R"({"files":[{"id":"fld_1"}]})");
                } else {
                    resp.body = QByteArrayLiteral(R"({"files":[]})");
                }
            } else if (req.method == "POST" && req.path.startsWith("/upload/drive/v3/files")) {
                uploaded = true;
                resp.body = QByteArrayLiteral(R"({"id":"drv_new_1","name":"Imported.kdbx","headRevisionId":"rev_1","size":"1234"})");
            } else {
                resp.status = 404;
                resp.statusText = QByteArrayLiteral("Not Found");
            }
            return resp;
        });
        QVERIFY(gdriveApi.start());

        QNetworkAccessManager netMgr;
        CloudSyncManager mgr(&netMgr, QDir(dir.path()).filePath(QStringLiteral("cfg")));

        const QString profileId = QStringLiteral("created-cloud-only-1");
        const QString targetPath = mgr.cloudCachePathForProfile(profileId);
        QVERIFY(QDir().mkpath(QFileInfo(targetPath).absolutePath()));

        auto db = createSavedVault(targetPath, QStringLiteral("CreateCloud!1"), QStringLiteral("Imported1PasswordItem"));
        db->metadata()->setName(QStringLiteral("Imported"));

        SyncProfile profile;
        profile.profileId = profileId;
        profile.vaultUuid = db->uuid().toString(QUuid::WithoutBraces);
        profile.vaultDisplayName = QStringLiteral("Imported");
        profile.localFilePath = targetPath;
        profile.provider = ProviderType::GoogleDrive;
        profile.storageMode = StorageMode::CloudOnly;
        profile.displayProvider = QStringLiteral("Google Drive");
        profile.remotePath = QStringLiteral("Qafl/Imported.kdbx");
        profile.remoteUrl = gdriveApi.baseUrl().toString();
        profile.enabled = true;

        OAuthTokenSet tokens;
        tokens.accessToken = QByteArrayLiteral("fresh-oauth-token");
        QString err;
        QVERIFY2(mgr.tokenStore()->saveTokens(profile.profileId, tokens, &err), qPrintable(err));
        QVERIFY2(mgr.upsertProfile(profile, &err), qPrintable(err));

        // Profile immediately reports CloudOnly (never LocalOnly) and uploads on attach.
        const auto savedProf = mgr.profileForVault(targetPath);
        QVERIFY(savedProf.has_value());
        QCOMPARE(savedProf->storageMode, StorageMode::CloudOnly);
        QCOMPARE(savedProf->provider, ProviderType::GoogleDrive);

        auto* engine = mgr.attachDatabase(db);
        QVERIFY(engine != nullptr);
        QEventLoop loop;
        QTimer::singleShot(5000, &loop, &QEventLoop::quit);
        connect(engine, &CloudSyncEngine::stateChanged, &loop, [&](SyncState st, const QString&) {
            if (st == SyncState::Synced || st == SyncState::Error) {
                loop.quit();
            }
        });
        engine->notifyVaultUnlocked();
        if (!uploaded) {
            loop.exec();
        }
        QVERIFY2(uploaded, qPrintable(engine->lastError()));
        QCOMPARE(engine->state(), SyncState::Synced);
#endif
    }

void TestQaflCloudSync::cloudOnlyDetachKeepsFriendlyNameUntilReopen()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        CloudSyncManager mgr(nullptr, QDir(dir.path()).filePath(QStringLiteral("cfg")));
        const QString remoteVault = QDir(dir.path()).filePath(QStringLiteral("synced-remote.kdbx"));
        createSavedVault(remoteVault, QStringLiteral("DeferLock!3"), QStringLiteral("Secret"));

        const QString profileId = QStringLiteral("defer-lock-1");
        const QString cachePath = mgr.cloudCachePathForProfile(profileId);
        QVERIFY(QDir().mkpath(QFileInfo(cachePath).absolutePath()));
        QVERIFY(QFile::copy(remoteVault, cachePath));

        SyncProfile profile;
        profile.profileId = profileId;
        profile.vaultDisplayName = QStringLiteral("Family Vault");
        profile.localFilePath = cachePath;
        profile.remotePath = remoteVault;
        profile.provider = ProviderType::SyncedFolder;
        profile.storageMode = StorageMode::CloudOnly;
        profile.displayProvider = QStringLiteral("OneDrive");
        profile.lastSyncedRev = QString::fromLatin1(computeFileSha256(remoteVault));
        profile.lastSyncedHash = computeFileSha256(remoteVault);
        profile.lastSyncedAtUtc = QDateTime::currentDateTimeUtc();
        profile.enabled = true;

        QString err;
        QVERIFY2(mgr.upsertProfile(profile, &err), qPrintable(err));

        // Locking detaches and wipes temporary cache; friendly name and recoverability remain intact with zero disk file.
        mgr.detachDatabase(cachePath);
        QVERIFY(!QFileInfo::exists(cachePath));
        QVERIFY(mgr.isCloudOnlyProfilePath(cachePath));
        QVERIFY(mgr.isCloudRecoverableProfilePath(cachePath));
        QCOMPARE(mgr.displayNameForVaultPath(cachePath), QStringLiteral("Family Vault"));

        // Reopening later downloads the vault cleanly on demand.
        bool ok = false;
        bool done = false;
        QString dlErr;
        {
            QEventLoop loop;
            QTimer::singleShot(5000, &loop, &QEventLoop::quit);
            mgr.ensureCloudVaultReady(cachePath, [&](bool resOk, const QString& e) {
                ok = resOk;
                dlErr = e;
                done = true;
                loop.quit();
            });
            if (!done) {
                loop.exec();
            }
        }
        QVERIFY(done);
        QVERIFY2(ok, qPrintable(dlErr));
        QVERIFY(QFileInfo::exists(cachePath));
    }

void TestQaflCloudSync::cloudOnlyDetachPreservesUnsyncedCacheAndPurgesSynced()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        CloudSyncManager mgr(nullptr, QDir(dir.path()).filePath(QStringLiteral("cfg")));
        const QString profileId = QStringLiteral("unsynced-cloud-only-1");
        const QString cachePath = mgr.cloudCachePathForProfile(profileId);
        QVERIFY(QDir().mkpath(QFileInfo(cachePath).absolutePath()));
        createSavedVault(cachePath, QStringLiteral("KeepUnsynced!1"), QStringLiteral("NewEntry"));

        // 1) Never-uploaded CloudOnly vault (empty lastSyncedRev/lastSyncedHash): MUST stay on disk on detach!
        SyncProfile profile;
        profile.profileId = profileId;
        profile.vaultDisplayName = QStringLiteral("Unsynced");
        profile.localFilePath = cachePath;
        profile.remotePath = QStringLiteral("Qafl/Unsynced-unsynced.kdbx");
        profile.provider = ProviderType::GoogleDrive;
        profile.storageMode = StorageMode::CloudOnly;
        profile.displayProvider = QStringLiteral("Google Drive");
        profile.enabled = true;

        QString err;
        QVERIFY2(mgr.upsertProfile(profile, &err), qPrintable(err));
        mgr.detachDatabase(cachePath);
        QVERIFY2(QFileInfo::exists(cachePath), "Unsynced CloudOnly cache must NOT be wiped on detach");

        // 2) Synced once, then edited locally (hash mismatch): MUST stay on disk on detach!
        profile.lastSyncedRev = QStringLiteral("rev_1");
        profile.lastSyncedHash = QByteArrayLiteral("0000000000000000000000000000000000000000000000000000000000000000");
        profile.lastSyncedAtUtc = QDateTime::currentDateTimeUtc();
        QVERIFY2(mgr.upsertProfile(profile, &err), qPrintable(err));
        mgr.detachDatabase(cachePath);
        QVERIFY2(QFileInfo::exists(cachePath), "Locally modified CloudOnly cache must NOT be wiped on detach");

        // 3) Confirmed synced (lastSyncedRev non-empty + exact SHA-256 match): MUST be securely purged on detach!
        profile.lastSyncedHash = computeFileSha256(cachePath);
        QVERIFY2(mgr.upsertProfile(profile, &err), qPrintable(err));
        mgr.detachDatabase(cachePath);
        QVERIFY2(!QFileInfo::exists(cachePath), "Confirmed-synced CloudOnly cache should be scrubbed on detach");
    }

void TestQaflCloudSync::retiredCloudCachePathRedirectsAfterCloudToLocalMigration()
    {
        QTemporaryDir dir;
        QVERIFY(dir.isValid());

        const QString seedVault = QDir(dir.path()).filePath(QStringLiteral("Seed.kdbx"));
        const QString remoteVault = QDir(dir.path()).filePath(QStringLiteral("Remote.kdbx"));
        const QString permanentLocal = QDir(dir.path()).filePath(QStringLiteral("Permanent.kdbx"));
        createSavedVault(seedVault, QStringLiteral("RetireCache!1"), QStringLiteral("Entry"));
        QVERIFY(QFile::copy(seedVault, remoteVault));

        CloudSyncManager mgr(nullptr, QDir(dir.path()).filePath(QStringLiteral("cfg")));
        SyncProfile prof;
        prof.profileId = QStringLiteral("retire-cache-1");
        prof.vaultDisplayName = QStringLiteral("Seed");
        prof.localFilePath = seedVault;
        prof.remotePath = remoteVault;
        prof.provider = ProviderType::SyncedFolder;
        prof.storageMode = StorageMode::CloudAndLocal;
        prof.lastSyncedRev = QString::fromLatin1(computeFileSha256(remoteVault));
        prof.lastSyncedHash = computeFileSha256(remoteVault);
        prof.lastSyncedAtUtc = QDateTime::currentDateTimeUtc();
        prof.enabled = true;

        QString err;
        QVERIFY2(mgr.upsertProfile(prof, &err), qPrintable(err));

        // Switch CloudAndLocal -> CloudOnly -> CloudAndLocal (retiring the old cloud-cache/<id>.kdbx path).
        const QString retiredCachePath = mgr.switchStorageMode(seedVault, StorageMode::CloudOnly, {}, &err);
        QVERIFY2(!retiredCachePath.isEmpty(), qPrintable(err));
        const QString movedLocal = mgr.switchStorageMode(retiredCachePath, StorageMode::CloudAndLocal, permanentLocal, &err);
        QCOMPARE(movedLocal, permanentLocal);
        QVERIFY(!QFileInfo::exists(retiredCachePath));

        // Retired cache path must NOT match profileForVault directly, and resolveMigratedVaultPath must redirect to permanentLocal!
        QVERIFY(!mgr.profileForVault(retiredCachePath).has_value());
        QCOMPARE(mgr.resolveMigratedVaultPath(retiredCachePath), permanentLocal);
    }

void TestQaflCloudSync::fastForwardNeverLosesLocalEdits()
    {
        // Shared setup: local vault and "remote" vault start byte-identical (one BaseEntry).
        // The profile reports lastSyncedHash/rev of the base bytes, while the mock reports a
        // newer remote rev whose ciphertext is the remote file's bytes (also containing only
        // BaseEntry). That forces the Case-4 fast-forward path unless a local edit intervenes.
        const QString password = QStringLiteral("FfRacePass-42!");

        struct Outcome
        {
            QByteArray localBytes;
            QByteArray servedRemoteBytes;
            QByteArray uploadedBytes;
            int uploadCalls = 0;
            QString lastExpectedRev;
            QString lastSyncedRev;
            QByteArray lastSyncedHash;
            SyncState state = SyncState::Error;
            QString stateError;
            bool inMemoryHasEntry = false;
            bool localFileHasEntryBeforeSync = false;
            bool setupOk = false;
        };

        const auto runScenario = [&](bool saveLocalEdit, bool addLocalEdit, const QUuid& localUuid) -> Outcome {
            Outcome out;
            QTemporaryDir dir;
            if (!dir.isValid()) {
                return out;
            }
            const QString localPath = dir.filePath(QStringLiteral("LocalFf.kdbx"));
            const QString remotePath = dir.filePath(QStringLiteral("RemoteFf.kdbx"));

            auto localDb = createSavedVault(localPath, password, QStringLiteral("BaseEntry"));
            if (!QFile::copy(localPath, remotePath)) {
                return out;
            }
            const QByteArray baseHash = computeFileSha256(localPath);
            const QByteArray remoteCiphertext = readAllBytes(remotePath);
            if (remoteCiphertext.isEmpty()) {
                return out;
            }
            out.setupOk = true;

            MockSyncProvider provider;
            provider.remoteCiphertext = remoteCiphertext;
            provider.meta.exists = true;
            provider.meta.etagOrRev = QStringLiteral("rev-remote-2");
            provider.meta.fileId = QStringLiteral("mock-file-1");

            CloudSyncEngine engine(localDb, &provider, nullptr);
            SyncProfile profile;
            profile.profileId = QStringLiteral("ff-race-test");
            profile.localFilePath = localPath;
            profile.remotePath = remotePath;
            profile.provider = ProviderType::SyncedFolder;
            profile.lastSyncedRev = QString::fromLatin1(baseHash);
            profile.lastSyncedHash = baseHash;
            profile.enabled = true;
            engine.setProfile(profile);

            if (addLocalEdit) {
                provider.onDownload = [&]() {
                    addEntryWithUuid(localDb.data(), localUuid, QStringLiteral("LocalRaceEntry"));
                    if (saveLocalEdit) {
                        QString err;
                        const bool saved = localDb->save(Database::Atomic, {}, &err);
                        Q_ASSERT(saved);
                    }
                };
            }

            engine.syncNow();

            out.servedRemoteBytes = remoteCiphertext;
            out.localBytes = readAllBytes(localPath);
            out.uploadedBytes = provider.lastUploadedCiphertext;
            out.uploadCalls = provider.uploadCalls;
            out.lastExpectedRev = provider.lastExpectedRev;
            out.lastSyncedRev = engine.profile().lastSyncedRev;
            out.lastSyncedHash = engine.profile().lastSyncedHash;
            out.state = engine.state();
            out.stateError = engine.lastError();
            out.inMemoryHasEntry = localDb->rootGroup()->findEntryByUuid(localUuid) != nullptr;
            out.localFileHasEntryBeforeSync = vaultFileContainsEntry(localPath, password, localUuid);
            return out;
        };

        // (a) Normal fast-forward (no local change): adopt remote bytes, update rev, no upload.
        {
            const auto out = runScenario(false, false, QUuid());
            QVERIFY(out.setupOk);
            QVERIFY2(out.state == SyncState::Synced, qPrintable(out.stateError));
            QCOMPARE(out.uploadCalls, 0);
            // Local file is byte-identical to the remote ciphertext the mock served
            // (captured in uploadedBytes' sibling field via the scenario's served blob).
            QCOMPARE(out.localBytes, out.servedRemoteBytes);
            QCOMPARE(QCryptographicHash::hash(out.localBytes, QCryptographicHash::Sha256).toHex(), out.lastSyncedHash);
            QCOMPARE(out.lastSyncedRev, QStringLiteral("rev-remote-2"));
            QVERIFY(!out.inMemoryHasEntry);
        }

        // (b) Local entry added AND saved to disk while download is in flight.
        {
            const QUuid localUuid = QUuid::createUuid();
            const auto out = runScenario(true, true, localUuid);
            QVERIFY(out.setupOk);
            QVERIFY2(out.state == SyncState::Synced, qPrintable(out.stateError));
            QVERIFY(out.inMemoryHasEntry);
            QVERIFY2(out.localFileHasEntryBeforeSync, "local entry should be on disk after sync");
            QCOMPARE(out.lastExpectedRev, QStringLiteral("rev-remote-2"));
            QVERIFY(out.uploadCalls >= 1);
            // Uploaded file must contain the local-only entry.
            QTemporaryDir uploadDir;
            QVERIFY(uploadDir.isValid());
            const QString uploadPath = uploadDir.filePath(QStringLiteral("Uploaded.kdbx"));
            QVERIFY(writeAllBytes(uploadPath, out.uploadedBytes));
            QVERIFY2(vaultFileContainsEntry(uploadPath, password, localUuid),
                     "uploaded ciphertext must contain the local entry");
        }

        // (c) Local entry added but NOT saved (db modified) while download is in flight.
        {
            const QUuid localUuid = QUuid::createUuid();
            const auto out = runScenario(false, true, localUuid);
            QVERIFY(out.setupOk);
            QVERIFY2(out.state == SyncState::Synced, qPrintable(out.stateError));
            // Remote ciphertext must NOT have been adopted over the unsaved edit.
            QVERIFY(out.inMemoryHasEntry);
            QVERIFY2(out.localFileHasEntryBeforeSync, "local entry should be persisted after sync");
            QCOMPARE(out.lastExpectedRev, QStringLiteral("rev-remote-2"));
            QVERIFY(out.uploadCalls >= 1);
            QTemporaryDir uploadDir;
            QVERIFY(uploadDir.isValid());
            const QString uploadPath = uploadDir.filePath(QStringLiteral("Uploaded.kdbx"));
            QVERIFY(writeAllBytes(uploadPath, out.uploadedBytes));
            QVERIFY2(vaultFileContainsEntry(uploadPath, password, localUuid),
                     "uploaded ciphertext must contain the local entry");
        }
    }

namespace
{
    // An item last touched @p ageSecs ago, so a deletion made now is clearly newer.
    void setAge(Entry* entry, int ageSecs)
    {
        TimeInfo times = entry->timeInfo();
        const QDateTime when = QDateTime::currentDateTimeUtc().addSecs(-ageSecs);
        times.setCreationTime(when);
        times.setLastModificationTime(when);
        times.setLocationChanged(when);
        entry->setTimeInfo(times);
    }

    SyncProfile syncedFolderProfile(const QString& localPath, const QString& remotePath, const QByteArray& baseHash)
    {
        SyncProfile profile;
        profile.profileId = QStringLiteral("deletions");
        profile.localFilePath = localPath;
        profile.remotePath = remotePath;
        profile.provider = ProviderType::SyncedFolder;
        profile.lastSyncedRev = QString::fromLatin1(baseHash);
        profile.lastSyncedHash = baseHash;
        profile.enabled = true;
        return profile;
    }
} // namespace

void TestQaflCloudSync::deletionsReachTheOtherDevice()
{
    const QString password = QStringLiteral("DeletePass-42!");
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString localPath = dir.filePath(QStringLiteral("Local.kdbx"));
    const QString remotePath = dir.filePath(QStringLiteral("Remote.kdbx"));

    const QUuid deletedThere = QUuid::createUuid();
    const QUuid deletedHere = QUuid::createUuid();
    const QUuid editedHere = QUuid::createUuid();
    auto localDb = createSavedVault(localPath, password, QStringLiteral("BaseEntry"));
    for (const QUuid& uuid : {deletedThere, deletedHere, editedHere}) {
        setAge(addEntryWithUuid(localDb.data(), uuid, QStringLiteral("Item")), 3600);
    }
    QString err;
    QVERIFY2(localDb->save(Database::Atomic, {}, &err), qPrintable(err));
    QVERIFY(QFile::copy(localPath, remotePath));
    const QByteArray baseHash = computeFileSha256(localPath);

    // The other device deletes two items for good.
    {
        auto remoteDb = QSharedPointer<Database>::create();
        QVERIFY2(remoteDb->open(remotePath, makeKey(password), &err), qPrintable(err));
        delete remoteDb->rootGroup()->findEntryByUuid(deletedThere);
        delete remoteDb->rootGroup()->findEntryByUuid(editedHere);
        QVERIFY2(remoteDb->save(Database::Atomic, {}, &err), qPrintable(err));
    }
    // This one deletes another, and edits one of those two after it was deleted there.
    delete localDb->rootGroup()->findEntryByUuid(deletedHere);
    setAge(localDb->rootGroup()->findEntryByUuid(editedHere), -60);
    QVERIFY2(localDb->save(Database::Atomic, {}, &err), qPrintable(err));

    SyncedFolderProvider provider;
    CloudSyncEngine engine(localDb, &provider, nullptr);
    engine.setProfile(syncedFolderProfile(localPath, remotePath, baseHash));
    engine.syncNow();
    QVERIFY2(engine.state() == SyncState::Synced, qPrintable(engine.lastError()));

    for (const QString& path : {localPath, remotePath}) {
        QVERIFY(!vaultFileContainsEntry(path, password, deletedThere));
        QVERIFY(!vaultFileContainsEntry(path, password, deletedHere));
        QVERIFY(vaultFileContainsEntry(path, password, editedHere));
    }
}

void TestQaflCloudSync::syncedFolderUploadWaitsForABusyFile()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString target = dir.filePath(QStringLiteral("Vault.kdbx"));
    {
        QFile file(target);
        QVERIFY(file.open(QIODevice::WriteOnly));
        file.write("before");
    }
    const QString rev = QString::fromLatin1(computeFileSha256(target));
    const SyncProfile profile = syncedFolderProfile(target, target, {});

    // The sync client reads the file: on Windows it cannot be replaced until the reader lets go.
    QFile reader(target);
    QVERIFY(reader.open(QIODevice::ReadOnly));
    std::thread letGo([&reader] {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        reader.close();
    });
    SyncedFolderProvider provider;
    SyncResult result;
    provider.uploadFile(profile, {}, QByteArrayLiteral("after"), rev, [&](const SyncResult& res) { result = res; });
    letGo.join();
    QVERIFY2(result.ok, qPrintable(result.error));
    QCOMPARE(computeFileSha256(target), QCryptographicHash::hash("after", QCryptographicHash::Sha256).toHex());

    // The file is no longer the one last seen: nothing is written over it.
    result = {};
    provider.uploadFile(profile, {}, QByteArrayLiteral("again"), rev, [&](const SyncResult& res) { result = res; });
    QVERIFY(result.conflict);
    QCOMPARE(computeFileSha256(target), QCryptographicHash::hash("after", QCryptographicHash::Sha256).toHex());
}

void TestQaflCloudSync::findsTheBackupsOfOneVaultOnly()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QDir root(dir.path());
    QVERIFY(root.mkpath(QStringLiteral(".qafl-backups")) && root.mkpath(QStringLiteral("elsewhere")));
    const QStringList files{QStringLiteral("Home.kdbx"),
                            QStringLiteral("Home.old.kdbx"),
                            QStringLiteral("Home Work.kdbx"),
                            QStringLiteral("Homestead.kdbx"),
                            QStringLiteral(".qafl-backups/Home_20261201-101010-000.kdbx"),
                            QStringLiteral(".qafl-backups/Homestead_20261201-101010-000.kdbx"),
                            QStringLiteral("elsewhere/latest.kdbx"),
                            QStringLiteral("elsewhere/other.kdbx")};
    for (const auto& name : files) {
        QFile file(root.filePath(name));
        QVERIFY(file.open(QIODevice::WriteOnly));
    }
    QStringList found;
    const auto backups = BackupNames::findBackups(root.filePath(QStringLiteral("Home.kdbx")),
                                                  root.filePath(QStringLiteral("elsewhere/latest.kdbx")));
    for (const auto& backup : backups) {
        found.append(root.relativeFilePath(backup.absoluteFilePath()));
    }
    found.sort();
    QCOMPARE(found,
             (QStringList{QStringLiteral(".qafl-backups/Home_20261201-101010-000.kdbx"),
                          QStringLiteral("Home.old.kdbx"),
                          QStringLiteral("elsewhere/latest.kdbx")}));
}

void TestQaflCloudSync::restoredItemsSurviveOlderDeletions()
{
    const QDateTime deletedAt = QDateTime::currentDateTimeUtc().addSecs(-600);
    const auto newDb = [] {
        auto db = QSharedPointer<Database>::create();
        db->setKey(makeKey(QStringLiteral("RestorePass-42!")));
        return db;
    };

    // Brought back by an earlier sync: in the vault, although the vault itself recorded the deletion.
    {
        auto localDb = newDb();
        auto remoteDb = newDb();
        const QUuid uuid = QUuid::createUuid();
        for (const auto& db : {localDb, remoteDb}) {
            setAge(addEntryWithUuid(db.data(), uuid, QStringLiteral("CameBack")), 3600);
        }
        localDb->addDeletedObject({uuid, deletedAt});
        CloudSyncEngine::mergeRemoteInto(remoteDb.data(), localDb.data());
        QVERIFY(localDb->rootGroup()->findEntryByUuid(uuid));
        QVERIFY(!localDb->containsDeletedObject(uuid));
    }

    // Moved here after the other device deleted it: kept. Moved before that: deleted.
    for (const bool movedAfter : {true, false}) {
        auto localDb = newDb();
        auto remoteDb = newDb();
        const QUuid uuid = QUuid::createUuid();
        auto* entry = addEntryWithUuid(localDb.data(), uuid, QStringLiteral("Moved"));
        setAge(entry, 3600);
        TimeInfo times = entry->timeInfo();
        times.setLocationChanged(deletedAt.addSecs(movedAfter ? 60 : -60));
        entry->setTimeInfo(times);
        remoteDb->addDeletedObject({uuid, deletedAt});
        CloudSyncEngine::mergeRemoteInto(remoteDb.data(), localDb.data());
        QCOMPARE(localDb->rootGroup()->findEntryByUuid(uuid) != nullptr, movedAfter);
    }
}

void TestQaflCloudSync::unreadableRemoteIsKeptOnce()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString localPath = dir.filePath(QStringLiteral("Mine.kdbx"));
    const QString remotePath = dir.filePath(QStringLiteral("Remote.kdbx"));
    auto localDb = createSavedVault(localPath, QStringLiteral("OldPass-42!"), QStringLiteral("Entry"));
    createSavedVault(remotePath, QStringLiteral("NewPass-42!"), QStringLiteral("Entry"));

    MockSyncProvider provider;
    provider.remoteCiphertext = readAllBytes(remotePath);
    provider.meta.exists = true;
    provider.meta.etagOrRev = QStringLiteral("rev-2");
    CloudSyncEngine engine(localDb, &provider, nullptr);
    engine.setProfile(syncedFolderProfile(localPath, remotePath, computeFileSha256(localPath)));

    const auto conflictCopies = [&localPath] {
        return QDir(BackupHistory::backupDirectoryFor(localPath))
            .entryList({QStringLiteral("Mine_cloud-conflict_*.kdbx")}, QDir::Files);
    };
    engine.syncNow();
    QCOMPARE(engine.state(), SyncState::ConflictNeedsUser);
    QCOMPARE(conflictCopies().size(), 1);
    engine.syncNow();
    engine.syncNow();
    QCOMPARE(conflictCopies().size(), 1);

    // A new remote version is a new copy.
    createSavedVault(remotePath, QStringLiteral("NewPass-42!"), QStringLiteral("Changed"));
    provider.remoteCiphertext = readAllBytes(remotePath);
    engine.syncNow();
    QCOMPARE(conflictCopies().size(), 2);
}

void TestQaflCloudSync::pruningLeavesOtherFilesAlone()
{
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString vaultPath = dir.filePath(QStringLiteral("Personal.kdbx"));
    const QString otherVault = dir.filePath(QStringLiteral("Personal_Work.kdbx"));
    createSavedVault(vaultPath, QStringLiteral("PrunePass-42!"), QStringLiteral("Mine"));
    createSavedVault(otherVault, QStringLiteral("PrunePass-42!"), QStringLiteral("Work"));

    const QString otherSnapshot = BackupHistory::createSnapshot(otherVault);
    QVERIFY(!otherSnapshot.isEmpty());
    const QDir rolling(BackupHistory::backupDirectoryFor(vaultPath));
    const QString conflictCopy = rolling.filePath(QStringLiteral("Personal_cloud-conflict_20261201-101010.kdbx"));
    QVERIFY(QFile::copy(vaultPath, conflictCopy));
    // Older versions put "Restore as a copy" in this folder.
    const QString workingCopy =
        rolling.filePath(QStringLiteral("Personal_20261201-101010-000-restored-copy-20261202-101010.kdbx"));
    QVERIFY(QFile::copy(vaultPath, workingCopy));

    for (int i = 0; i < 4; ++i) {
        QVERIFY(!BackupHistory::createSnapshot(vaultPath, i % 2 == 0, 2).isEmpty());
        QTest::qWait(5);
    }
    QVERIFY(QFileInfo::exists(otherSnapshot));
    QVERIFY(QFileInfo::exists(conflictCopy));
    QVERIFY(QFileInfo::exists(workingCopy));
    QCOMPARE(rolling.entryList({QStringLiteral("*.kdbx")}, QDir::Files).size(), 5);

    // Neither the other vault nor its backups are offered as backups of this one.
    const auto backups = BackupHistory::listBackups(vaultPath);
    QCOMPARE(backups.size(), 4);
    for (const auto& backup : backups) {
        QVERIFY2(!backup.fileName.startsWith(QStringLiteral("Personal_Work")), qPrintable(backup.fileName));
    }
}

void TestQaflCloudSync::restoredCopyLandsBesideTheVault()
{
    using namespace Qafl::Cloud;
    QCOMPARE(QFileInfo(BackupNames::restoredCopyPath(QStringLiteral("/v/.qafl-backups/Home_20261201-101010-000.kdbx")))
                 .dir()
                 .dirName(),
             QStringLiteral("v"));

    const QString base = QStringLiteral("Home (new)");
    QVERIFY(BackupNames::isBackupOf(base, QStringLiteral("Home (new)_06_12_2026_10-11-12.kdbx"), false));
    QVERIFY(BackupNames::isBackupOf(base, QStringLiteral("Home (new)_2026-12-06.kdbx"), false));
    QVERIFY(BackupNames::isBackupOf(base, QStringLiteral("Home (new)_backup.kdbx"), false));
    QVERIFY(BackupNames::isBackupOf(base, QStringLiteral("home (new).old.kdbx"), false));
    QVERIFY(!BackupNames::isBackupOf(base, QStringLiteral("Home (new)_Work.kdbx"), false));
    QVERIFY(!BackupNames::isBackupOf(base, QStringLiteral("Home (new)_2024_20261206-101010-000.kdbx"), true));
    QVERIFY(!BackupNames::isBackupOf(base, QStringLiteral("Home (new).kdbx"), false));
}

QTEST_GUILESS_MAIN(TestQaflCloudSync)
