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

#include "autotype/AutoType.h"
#include "core/Config.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/EntryAttributes.h"
#include "core/Group.h"
#include "core/Metadata.h"
#include "crypto/Crypto.h"
#include "gui/Application.h"
#include "gui/DatabaseWidget.h"
#include "gui/Icons.h"
#include "gui/styles/qafl/QaflIcons.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/qafl/entry/QaflSiteLogos.h"
#include "keeshare/KeeShare.h"
#include "keys/CompositeKey.h"
#include "keys/PasswordKey.h"
#include "networking/NetworkManager.h"

#include <QHostAddress>
#include <QImage>
#include <QLabel>
#include <QNetworkAccessManager>
#include <QNetworkCookie>
#include <QNetworkCookieJar>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QPointer>
#include <QProgressDialog>
#include <QPushButton>
#include <QScopeGuard>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTest>

#include <functional>
#include <memory>

namespace
{
    const QByteArray SvgMark = QByteArrayLiteral(
        "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24'>"
        "<rect width='24' height='24' fill='#1f63c4'/></svg>");
    const QByteArray SvgLink = QByteArrayLiteral("<link rel='icon' href='/logo.svg'>");

    QSharedPointer<Database> makeUnlockedDatabase()
    {
        auto db = QSharedPointer<Database>::create();
        auto key = QSharedPointer<CompositeKey>::create();
        key->addKey(QSharedPointer<PasswordKey>::create(QStringLiteral("site-logos-test")));
        db->setKey(key, false, false, false);
        db->markAsClean();
        return db;
    }

    Entry* addEntry(Database& db, const QString& url)
    {
        auto* entry = new Entry;
        entry->setUuid(QUuid::createUuid());
        entry->setTitle(QStringLiteral("Synthetic website"));
        entry->setUrl(url);
        entry->setGroup(db.rootGroup());
        return entry;
    }

    QImage customIcon(const Database& db, const Entry* entry)
    {
        return entry->iconUuid().isNull() ? QImage() : QImage::fromData(db.metadata()->customIcon(entry->iconUuid()).data);
    }

    struct RecordedHttpRequest
    {
        QString method;
        QString path;
        QString host;
        bool hasCookie = false;
        bool hasAuthorization = false;
    };

    class LocalHttpServer final : public QObject
    {
    public:
        struct RouteResponse
        {
            int status = 200;
            QByteArray contentType;
            QByteArray body;
            QByteArray extraHeaders;
        };

        explicit LocalHttpServer(QObject* parent = nullptr)
            : QObject(parent)
        {
            connect(&m_server, &QTcpServer::newConnection, this, &LocalHttpServer::onNewConnection);
        }

        bool start(quint16 port = 0)
        {
            return m_server.listen(QHostAddress::LocalHost, port);
        }

        void stop()
        {
            m_server.close();
        }

        quint16 port() const
        {
            return m_server.serverPort();
        }

        QString baseUrl() const
        {
            return QStringLiteral("http://127.0.0.1:%1/").arg(port());
        }

        QString expectedHostHeader() const
        {
            return QStringLiteral("127.0.0.1:%1").arg(port());
        }

        void addRoute(const QString& path,
                      const QByteArray& contentType,
                      const QByteArray& body,
                      int status = 200,
                      const QByteArray& extraHeaders = {})
        {
            m_routes.insert(path, RouteResponse{status, contentType, body, extraHeaders});
        }

        const QList<RecordedHttpRequest>& requests() const
        {
            return m_requests;
        }

        int countPath(const QString& path) const
        {
            int count = 0;
            for (const auto& req : m_requests) {
                if (req.path == path) {
                    ++count;
                }
            }
            return count;
        }

        std::function<void(const RecordedHttpRequest&)> beforeResponse;

    private:
        struct ConnState
        {
            QByteArray buffer;
            bool responded = false;
        };

        void onNewConnection()
        {
            while (QTcpSocket* socket = m_server.nextPendingConnection()) {
                auto state = std::make_shared<ConnState>();
                connect(socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater);
                connect(socket, &QIODevice::readyRead, this, [this, socket, state] {
                    if (state->responded) {
                        return;
                    }
                    state->buffer.append(socket->readAll());
                    const qsizetype headerEnd = state->buffer.indexOf("\r\n\r\n");
                    if (headerEnd < 0) {
                        return;
                    }
                    state->responded = true;

                    const QList<QByteArray> lines = state->buffer.left(headerEnd).split('\n');
                    if (lines.isEmpty()) {
                        socket->disconnectFromHost();
                        return;
                    }

                    RecordedHttpRequest rec;
                    const QList<QByteArray> parts = lines.first().trimmed().split(' ');
                    if (parts.size() >= 2) {
                        rec.method = QString::fromLatin1(parts.at(0));
                        rec.path = QString::fromLatin1(parts.at(1));
                    }
                    for (qsizetype idx = 1; idx < lines.size(); ++idx) {
                        const QByteArray line = lines.at(idx).trimmed();
                        const qsizetype colon = line.indexOf(':');
                        if (colon <= 0) {
                            continue;
                        }
                        const QByteArray name = line.left(colon).trimmed().toLower();
                        const QByteArray value = line.mid(colon + 1).trimmed();
                        if (name == "host") {
                            rec.host = QString::fromLatin1(value);
                        } else if (name == "cookie") {
                            rec.hasCookie = true;
                        } else if (name == "authorization") {
                            rec.hasAuthorization = true;
                        }
                    }
                    m_requests.append(rec);

                    const RouteResponse resp =
                        m_routes.value(rec.path, RouteResponse{404, "text/plain", "Not Found", {}});
                    if (beforeResponse) {
                        beforeResponse(rec);
                    }
                    if (resp.status == 0) {
                        return; // Leave the connection open for cancellation and timeout tests.
                    }
                    const QByteArray reason = resp.status == 200 ? "OK" : "Not Found";
                    QByteArray wire;
                    wire += "HTTP/1.1 " + QByteArray::number(resp.status) + " " + reason + "\r\n";
                    wire += "Content-Type: " + resp.contentType + "\r\n";
                    wire += "Content-Length: " + QByteArray::number(resp.body.size()) + "\r\n";
                    wire += "Connection: close\r\n";
                    if (!resp.extraHeaders.isEmpty()) {
                        wire += resp.extraHeaders;
                    }
                    wire += "\r\n";
                    wire += resp.body;
                    socket->write(wire);
                    socket->flush();
                    socket->disconnectFromHost();
                });
            }
        }

        QTcpServer m_server;
        QHash<QString, RouteResponse> m_routes;
        QList<RecordedHttpRequest> m_requests;
    };

    QByteArray makeSolidPng(int width, int height, const QColor& color)
    {
        QImage image(width, height, QImage::Format_ARGB32);
        image.fill(color);
        return Icons::saveToBytes(image);
    }
} // namespace

class TestQaflSiteLogos : public QObject
{
    Q_OBJECT

    QTemporaryDir m_config;

    static bool hasPixelNear(const QImage& img, QColor want)
    {
        for (int y = 0; y < img.height(); ++y) {
            for (int x = 0; x < img.width(); ++x) {
                const QColor c = img.pixelColor(x, y);
                if (c.alpha() == 255 && qAbs(c.red() - want.red()) <= 2 && qAbs(c.green() - want.green()) <= 2
                    && qAbs(c.blue() - want.blue()) <= 2) {
                    return true;
                }
            }
        }
        return false;
    }

private slots:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
        Qafl::SiteLogos::setAllowLoopbackForTesting(true);
        QVERIFY(Crypto::init());
        QVERIFY(m_config.isValid());
        Config::createConfigFromFile(m_config.filePath("settings.ini"), m_config.filePath("local.ini"));
        Application::bootstrap("en_US");
        AutoType::createTestInstance();
        KeeShare::init(this); // a DatabaseWidget needs KeeShare (MainWindow normally starts it)
        icons();
        getNetMgr()->setProxy(QNetworkProxy::NoProxy);
    }

    void init()
    {
        Qafl::SiteLogos::clearLogoCache();
        Qafl::setTheme(true, false);
        Qafl::Settings::setFetchSiteLogos(false);
        config()->set(Config::AutoSaveAfterEveryChange, false); // Keep the in-memory vaults from opening Save As.
    }

    void cleanup()
    {
        Qafl::SiteLogos::clearLogoCache();
        Qafl::SiteLogos::setAllowLoopbackForTesting(true);
        Qafl::Settings::setFetchSiteLogos(false);
        Qafl::Settings::setLetterTiles(Qafl::Settings::LetterTiles::Default);
        Qafl::setTheme(false, false);
    }

    void testOptInAndOriginRules()
    {
        using Qafl::IconTheme::normalizedOrigin;
        using Qafl::SiteLogos::isSameOrigin;
        QSettings ini(m_config.filePath("qafl.ini"), QSettings::IniFormat);
        ini.remove("MainWindow/FetchSiteLogos");
        ini.sync();
        QVERIFY(!Qafl::Settings::fetchSiteLogos());

        Database db;
        auto* entry = addEntry(db, QStringLiteral("example.test"));
        QCOMPARE(normalizedOrigin(entry), QUrl("https://example.test/"));
        entry->setUrl("mail.example.test/login?next=https://example.test#fragment");
        QCOMPARE(normalizedOrigin(entry), QUrl("https://mail.example.test/"));
        entry->setUrl("example.test:8401/login");
        QCOMPARE(normalizedOrigin(entry), QUrl("https://example.test:8401/"));
        entry->setUrl("localhost");
        QCOMPARE(normalizedOrigin(entry), QUrl("https://localhost/"));
        entry->setUrl("http://user:password@127.0.0.1:8401/login?secret=hidden");
        QCOMPARE(normalizedOrigin(entry), QUrl("http://127.0.0.1:8401/"));
        for (const auto* invalid : {"single-host", "example.test/{USERNAME}", "example.test/a b", "ftp://example.test/"}) {
            entry->setUrl(QLatin1String(invalid));
            QVERIFY(!normalizedOrigin(entry).isValid());
        }
        entry->attributes()->set(EntryAttributes::URLKey, QStringLiteral("https://example.test"), true);
        QVERIFY(!normalizedOrigin(entry).isValid());

        const QUrl apex("https://example.test/");
        const QUrl www("https://www.example.test:443/path");
        QVERIFY(isSameOrigin(apex, www));
        QVERIFY(isSameOrigin(www, apex));
        QVERIFY(!isSameOrigin(apex, QUrl("http://www.example.test/")));
        QVERIFY(!isSameOrigin(apex, QUrl("https://www.example.test:8443/")));
        QVERIFY(!isSameOrigin(apex, QUrl("https://cdn.example.test/")));
        QVERIFY(!isSameOrigin(apex, QUrl("https://example.test.unrelated.test/")));
        QVERIFY(!isSameOrigin(QUrl("http://127.0.0.1:8401/"), QUrl("http://localhost:8401/")));
    }

    void testApexRedirectAndIconHrefThroughLoopbackProxy()
    {
        LocalHttpServer proxy;
        QVERIFY(proxy.start());
        getNetMgr()->setProxy(QNetworkProxy(QNetworkProxy::HttpProxy, QStringLiteral("127.0.0.1"), proxy.port()));
        const auto restoreProxy = qScopeGuard([] { getNetMgr()->setProxy(QNetworkProxy::NoProxy); });
        proxy.addRoute("http://apex.test/", "text/plain", {}, 302, "Location: http://www.apex.test/page\r\n");
        proxy.addRoute("http://www.apex.test/page",
                       "text/html",
                       "<link rel='icon' href='http://unrelated.test/ignored.svg'>"
                       "<link rel='icon' href='http://apex.test/mark.svg'>");
        proxy.addRoute("http://apex.test/mark.svg", "image/svg+xml", SvgMark);

        auto db = makeUnlockedDatabase();
        DatabaseWidget widget(db);
        auto* entry = addEntry(*db, QStringLiteral("http://apex.test/"));
        Qafl::SiteLogos::fetchForEntry(&widget, entry);
        QTRY_COMPARE_WITH_TIMEOUT(customIcon(*db, entry).size(), QSize(128, 128), 5000);
        QCOMPARE(proxy.requests().size(), 3);
        QCOMPARE(proxy.countPath("http://www.apex.test/page"), 1);
        QCOMPARE(proxy.countPath("http://apex.test/mark.svg"), 1);
    }

    void testRasterAndUnavailableResponses_data()
    {
        QTest::addColumn<QSize>("rasterSize");
        QTest::addColumn<bool>("mostlyTransparent");
        QTest::addColumn<int>("pageStatus");
        QTest::addColumn<QSize>("storedSize");
        QTest::newRow("16px") << QSize(16, 16) << false << 200 << QSize();
        QTest::newRow("one-short-edge") << QSize(48, 47) << false << 200 << QSize();
        QTest::newRow("48px") << QSize(48, 48) << false << 200 << QSize(48, 48);
        QTest::newRow("64px") << QSize(64, 64) << false << 200 << QSize(64, 64);
        QTest::newRow("rectangular") << QSize(96, 64) << false << 200 << QSize(96, 64);
        QTest::newRow("alpha-under-16") << QSize(64, 64) << true << 200 << QSize();
        QTest::newRow("403") << QSize() << false << 403 << QSize();
        QTest::newRow("empty HTML") << QSize() << false << 200 << QSize();
    }

    void testRasterAndUnavailableResponses()
    {
        QFETCH(QSize, rasterSize);
        QFETCH(bool, mostlyTransparent);
        QFETCH(int, pageStatus);
        QFETCH(QSize, storedSize);

        LocalHttpServer server;
        QVERIFY(server.start());
        if (rasterSize.isValid()) {
            server.addRoute("/", "text/html", "<link rel='icon' sizes='64x64' href='/logo.png'>");
            QImage raster(rasterSize, QImage::Format_ARGB32);
            raster.fill(mostlyTransparent ? QColor(20, 60, 90, 15) : QColor(20, 60, 90));
            if (mostlyTransparent) {
                raster.setPixelColor(0, 0, QColor(20, 60, 90));
            }
            server.addRoute("/logo.png", "image/png", Icons::saveToBytes(raster));
        } else {
            server.addRoute("/", "text/html", {}, pageStatus);
        }
        auto db = makeUnlockedDatabase();
        auto* entry = addEntry(*db, server.baseUrl());
        DatabaseWidget widget(db);
        QVERIFY(!Qafl::Settings::fetchSiteLogos());

        Qafl::SiteLogos::backfillVault(&widget);
        QPointer<QProgressDialog> progress = widget.findChild<QProgressDialog*>("qaflSiteLogoBackfill");
        QVERIFY(progress);
        QTRY_VERIFY_WITH_TIMEOUT(!progress, 5000);
        if (storedSize.isValid()) {
            QCOMPARE(customIcon(*db, entry).size(), storedSize);
        } else {
            QVERIFY(entry->iconUuid().isNull());
        }
        QCOMPARE(server.countPath("/"), 1);
        QCOMPARE(server.countPath("/logo.png"), rasterSize.isValid() ? 1 : 0);
    }

    void testCrossOriginRedirectBlocked()
    {
        LocalHttpServer origin;
        LocalHttpServer other;
        QVERIFY(origin.start());
        QVERIFY(other.start());
        origin.addRoute("/", "text/plain", {}, 302, "Location: " + other.baseUrl().toUtf8() + "\r\n");
        other.addRoute("/", "text/html", SvgLink);
        other.addRoute("/logo.svg", "image/svg+xml", SvgMark);

        auto db = makeUnlockedDatabase();
        auto* entry = addEntry(*db, origin.baseUrl());
        DatabaseWidget widget(db);
        Qafl::SiteLogos::backfillVault(&widget);
        QPointer<QProgressDialog> progress = widget.findChild<QProgressDialog*>("qaflSiteLogoBackfill");
        QVERIFY(progress);
        QTRY_VERIFY_WITH_TIMEOUT(!progress, 5000);
        QCOMPARE(origin.requests().size(), 3);
        QVERIFY(other.requests().isEmpty());
        QVERIFY(entry->iconUuid().isNull());
    }

    void testTransientFailureCanRetry_data()
    {
        QTest::addColumn<bool>("timeout");
        QTest::newRow("connection-refused") << false;
        QTest::newRow("host-timeout") << true;
    }

    void testTransientFailureCanRetry()
    {
        QFETCH(bool, timeout);
        LocalHttpServer server;
        QVERIFY(server.start());
        const auto url = server.baseUrl();
        const auto port = server.port();
        if (timeout) {
            server.addRoute("/", "text/plain", {}, 0);
        } else {
            server.stop();
        }

        Qafl::Settings::setFetchSiteLogos(true);
        auto db = makeUnlockedDatabase();
        DatabaseWidget widget(db);
        QSignalSpy replies(getNetMgr(), &QNetworkAccessManager::finished);
        auto* entry = addEntry(*db, url);
        QTRY_COMPARE_WITH_TIMEOUT(replies.size(), 1, 12000);
        QVERIFY(entry->iconUuid().isNull());

        if (!timeout) {
            QVERIFY(server.start(port));
        }
        server.addRoute("/", "text/html", SvgLink);
        server.addRoute("/logo.svg", "image/svg+xml", SvgMark);
        entry->setTitle(QStringLiteral("Retry after reconnect"));
        QTRY_VERIFY_WITH_TIMEOUT(!entry->iconUuid().isNull(), 5000);
        QCOMPARE(server.countPath("/logo.svg"), 1);
    }

    void testExplicitFetchBypassesDefinitiveNegativeCache()
    {
        LocalHttpServer server;
        QVERIFY(server.start());
        server.addRoute("/", "text/html", {});
        Qafl::Settings::setFetchSiteLogos(true);
        auto db = makeUnlockedDatabase();
        DatabaseWidget widget(db);
        QSignalSpy replies(getNetMgr(), &QNetworkAccessManager::finished);
        auto* entry = addEntry(*db, server.baseUrl());
        QTRY_COMPARE_WITH_TIMEOUT(replies.size(), 3, 5000);
        QVERIFY(entry->iconUuid().isNull());

        server.addRoute("/", "text/html", SvgLink);
        server.addRoute("/logo.svg", "image/svg+xml", SvgMark);
        entry->setTitle(QStringLiteral("Automatic lookup uses the negative result"));
        QTest::qWait(1700);
        QCOMPARE(server.countPath("/"), 1);
        Qafl::Settings::setFetchSiteLogos(false);
        Qafl::SiteLogos::fetchForEntry(&widget, entry);
        QTRY_VERIFY_WITH_TIMEOUT(!entry->iconUuid().isNull(), 5000);
        QCOMPARE(server.countPath("/"), 2);
        QCOMPARE(server.countPath("/logo.svg"), 1);
    }

    void testBackfillSkipsIneligibleItemsAndCanBeCancelled()
    {
        LocalHttpServer server;
        QVERIFY(server.start());
        server.addRoute("/", "text/plain", {}, 0);
        auto db = makeUnlockedDatabase();
        const auto url = server.baseUrl();
        auto* first = addEntry(*db, url);
        auto* second = addEntry(*db, url + "private?token=secret");
        auto* classic = addEntry(*db, url);
        classic->setIcon(5);
        auto* custom = addEntry(*db, url);
        const auto uuid = QUuid::createUuid();
        db->metadata()->addCustomIcon(uuid, makeSolidPng(32, 32, Qt::black));
        custom->setIcon(uuid);
        auto* protectedUrl = addEntry(*db, url);
        protectedUrl->attributes()->set(EntryAttributes::URLKey, url, true);
        auto* recycled = addEntry(*db, url);
        db->metadata()->setRecycleBinEnabled(true);
        db->recycleEntry(recycled);
        QVERIFY(recycled->isRecycled());
        db->markAsClean();
        DatabaseWidget widget(db);

        Qafl::SiteLogos::backfillVault(&widget);
        QPointer<QProgressDialog> progress = widget.findChild<QProgressDialog*>("qaflSiteLogoBackfill");
        QVERIFY(progress);
        QCOMPARE(progress->maximum(), 2);
        QCOMPARE(progress->labelText(), QStringLiteral("Fetching logos 1 of 2…"));
        QTRY_COMPARE_WITH_TIMEOUT(server.countPath("/"), 1, 5000);
        auto* cancel = progress->findChild<QPushButton*>();
        QVERIFY(cancel);
        cancel->click();
        QTRY_VERIFY_WITH_TIMEOUT(!progress, 5000);
        QVERIFY(!db->isModified());

        server.addRoute("/", "text/html", SvgLink);
        server.addRoute("/logo.svg", "image/svg+xml", SvgMark);
        Qafl::SiteLogos::backfillVault(&widget);
        QTRY_VERIFY_WITH_TIMEOUT(!first->iconUuid().isNull(), 5000);
        QCOMPARE(first->iconUuid(), second->iconUuid());
        QCOMPARE(custom->iconUuid(), uuid);
        QCOMPARE(classic->iconNumber(), 5);
        QVERIFY(recycled->iconUuid().isNull());
        QVERIFY(protectedUrl->iconUuid().isNull());
        QCOMPARE(server.countPath("/"), 2);
        QCOMPARE(server.countPath("/logo.svg"), 1);
        for (const auto& request : server.requests()) {
            QVERIFY(!request.hasCookie);
            QVERIFY(!request.hasAuthorization);
        }
    }

    void testBackgroundCompletionPreservesChosenIconAndExplainsModifiedVault()
    {
        LocalHttpServer server;
        QVERIFY(server.start());
        server.addRoute("/", "text/html", SvgLink);
        server.addRoute("/logo.svg", "image/svg+xml", SvgMark);
        Qafl::Settings::setFetchSiteLogos(true);
        auto db = makeUnlockedDatabase();
        DatabaseWidget widget(db);
        widget.show();
        auto* entry = addEntry(*db, server.baseUrl());
        auto* chosen = addEntry(*db, server.baseUrl());
        server.beforeResponse = [&](const RecordedHttpRequest& request) {
            if (request.path == "/logo.svg") {
                chosen->setIcon(5);
                db->markAsClean();
            }
        };

        QTRY_VERIFY_WITH_TIMEOUT(!entry->iconUuid().isNull(), 5000);
        QCOMPARE(chosen->iconNumber(), 5);
        QVERIFY(chosen->iconUuid().isNull());
        QVERIFY(db->isModified());
        const auto* toast = widget.findChild<QLabel*>("qaflToast");
        QVERIFY(toast);
        QCOMPARE(toast->text(), QStringLiteral("Added website logo — save vault to keep it"));
        QCOMPARE(server.countPath("/"), 1);
    }

    void testOfflineBrandAndCustomPlate()
    {
        using namespace Qafl::IconTheme;
        using LetterTiles = Qafl::Settings::LetterTiles;
        LocalHttpServer proxy;
        QVERIFY(proxy.start());
        getNetMgr()->setProxy(QNetworkProxy(QNetworkProxy::HttpProxy, QStringLiteral("127.0.0.1"), proxy.port()));
        const auto restoreProxy = qScopeGuard([] { getNetMgr()->setProxy(QNetworkProxy::NoProxy); });
        Qafl::Settings::setFetchSiteLogos(true);
        auto db = makeUnlockedDatabase();
        DatabaseWidget widget(db);
        auto* entry = addEntry(*db, QStringLiteral("www.github.com/account"));
        const auto icon = [entry, &widget] {
            return entryIconPixmap(entry, IconSize::Large, &widget, DetailTileSize).toImage();
        };
        const auto brand = icon();
        QVERIFY(hasPixelNear(brand, QColor(QStringLiteral("#24292F"))));
        QVERIFY(hasPixelNear(brand, QColor(QStringLiteral("#FFFFFF"))));

        // Verify subdomain & short-domain brand matching, 4-color Google G, and Instagram gradient.
        for (const auto& host : {QStringLiteral("web.telegram.org"), QStringLiteral("t.me")}) {
            auto* tg = addEntry(*db, host);
            const auto img = entryIconPixmap(tg, IconSize::Large, &widget, DetailTileSize).toImage();
            QVERIFY(hasPixelNear(img, QColor(QStringLiteral("#26A5E4"))));
            QVERIFY(hasPixelNear(img, QColor(QStringLiteral("#FFFFFF"))));
        }
        {
            auto* gg = addEntry(*db, QStringLiteral("google.com"));
            const auto img = entryIconPixmap(gg, IconSize::Large, &widget, DetailTileSize).toImage();
            QVERIFY(hasPixelNear(img, QColor(QStringLiteral("#FFFFFF"))));
            QVERIFY(hasPixelNear(img, QColor(QStringLiteral("#4285F4"))));
            QVERIFY(hasPixelNear(img, QColor(QStringLiteral("#EA4335"))));
            QVERIFY(hasPixelNear(img, QColor(QStringLiteral("#FBBC05"))));
            QVERIFY(hasPixelNear(img, QColor(QStringLiteral("#34A853"))));
        }
        {
            auto* ig = addEntry(*db, QStringLiteral("www.instagram.com"));
            const auto img = entryIconPixmap(ig, IconSize::Large, &widget, DetailTileSize).toImage();
            QVERIFY(hasPixelNear(img, QColor(QStringLiteral("#DD2A7B"))));
            QVERIFY(hasPixelNear(img, QColor(QStringLiteral("#FFFFFF"))));
        }

        Qafl::SiteLogos::backfillVault(&widget);
        QVERIFY(!widget.findChild<QProgressDialog*>("qaflSiteLogoBackfill"));
        QTest::qWait(1700);
        QVERIFY(proxy.requests().isEmpty());
        QVERIFY(entry->iconUuid().isNull());

        entry->setIcon(5);
        QCOMPARE(icon(), databaseIcons()->icon(5, IconSize::Large).toImage());
        entry->setIcon(0);
        Qafl::Settings::setLetterTiles(LetterTiles::Never);
        QCOMPARE(icon(), databaseIcons()->icon(0, IconSize::Large).toImage());
        const QColor logoColor(17, 41, 72);
        const auto uuid = QUuid::createUuid();
        db->metadata()->addCustomIcon(uuid, makeSolidPng(20, 24, logoColor));
        entry->setIcon(uuid);
        for (const bool dark : {false, true}) {
            Qafl::setTheme(true, dark);
            const auto plate = icon();
            QVERIFY(hasPixelNear(plate, QColor(Qafl::current().logoPlate)));
            QVERIFY(hasPixelNear(plate, QColor(Qafl::current().logoPlateBorder)));
            QCOMPARE(plate.pixelColor(0, 0).alpha(), 0);
            QCOMPARE(plate.pixelColor(plate.rect().center()), logoColor);
            int logoPixels = 0;
            for (int y = 0; y < plate.height(); ++y) {
                for (int x = 0; x < plate.width(); ++x) {
                    logoPixels += plate.pixelColor(x, y) == logoColor;
                }
            }
            QCOMPARE(logoPixels, 20 * 24);
        }

        // Full-bleed square app icons (>= 48px with opaque corners) clip directly to the rounded tile without a white frame.
        const QColor appColor(24, 119, 242);
        const auto fullBleedUuid = QUuid::createUuid();
        db->metadata()->addCustomIcon(fullBleedUuid, makeSolidPng(64, 64, appColor));
        entry->setIcon(fullBleedUuid);
        const auto fullBleed = icon();
        QCOMPARE(fullBleed.pixelColor(0, 0).alpha(), 0);
        QVERIFY(hasPixelNear(fullBleed, appColor));
        QCOMPARE(fullBleed.pixelColor(2, fullBleed.height() / 2), appColor);
        QCOMPARE(fullBleed.pixelColor(fullBleed.rect().center()), appColor);

        QVERIFY(proxy.requests().isEmpty());
    }

    void testSiteLogoAutoFetchPngSvgAndDeduplication()
    {
        QVERIFY(!Qafl::Settings::fetchSiteLogos());
        Qafl::Settings::setFetchSiteLogos(true);
        QVERIFY(!Qafl::Settings::fetchSiteLogosTitle().isEmpty());
        QVERIFY(!Qafl::Settings::fetchSiteLogosDescription().isEmpty());

        const bool prevFallback = config()->get(Config::Security_IconDownloadFallback).toBool();
        config()->set(Config::Security_IconDownloadFallback, true);
        const auto restoreFallback = qScopeGuard([prevFallback] {
            config()->set(Config::Security_IconDownloadFallback, prevFallback);
        });

        LocalHttpServer pngServer;
        QVERIFY(pngServer.start());
        LocalHttpServer svgServer;
        QVERIFY(svgServer.start());
        const QColor pngColor(18, 120, 96);
        pngServer.addRoute(
            QStringLiteral("/"),
            "text/html; charset=utf-8",
            QByteArray("<!doctype html><html><head><link rel=\"icon\" href=\"") + svgServer.baseUrl().toUtf8()
                + "ignored.png\" sizes=\"256x256\"><link rel=\"apple-touch-icon\" href=\"/t.png\">"
                  "</head><body>ok</body></html>",
            200,
            "Set-Cookie: qafl_server_cookie=1; Path=/\r\n");
        pngServer.addRoute(QStringLiteral("/t.png"), "image/png", makeSolidPng(180, 180, pngColor));

        // Seed the shared cookie jar for 127.0.0.1 to prove QaflSiteLogos sends no Cookie header.
        auto* jar = getNetMgr()->cookieJar();
        QNetworkCookie seedCookie(QByteArrayLiteral("qafl_seed"), QByteArrayLiteral("must_not_send"));
        seedCookie.setDomain(QStringLiteral("127.0.0.1"));
        seedCookie.setPath(QStringLiteral("/"));
        const QUrl pngOriginUrl(pngServer.baseUrl());
        jar->setCookiesFromUrl({seedCookie}, pngOriginUrl);
        const auto clearCookies = qScopeGuard([jar, seedCookie, pngOriginUrl] {
            jar->deleteCookie(seedCookie);
            const auto remaining = jar->cookiesForUrl(pngOriginUrl);
            for (const auto& cookie : remaining) {
                jar->deleteCookie(cookie);
            }
        });

        auto db = makeUnlockedDatabase();
        DatabaseWidget dbWidget(db);
        QVERIFY(!dbWidget.isLocked());

        // An entry that already has a custom icon must remain untouched and trigger no fetch.
        const QUuid existingIconUuid = QUuid::createUuid();
        db->metadata()->addCustomIcon(existingIconUuid, makeSolidPng(64, 64, QColor(200, 40, 80)));
        auto existingEntry = new Entry;
        existingEntry->setUuid(QUuid::createUuid());
        existingEntry->setTitle(QStringLiteral("Existing Custom"));
        existingEntry->setUrl(pngServer.baseUrl());
        existingEntry->setIcon(existingIconUuid);
        existingEntry->setGroup(db->rootGroup());

        db->markAsClean();

        // Save an entry without a custom icon; it should receive a 128x128 custom icon after the 1.5 s debounce.
        auto entry1 = new Entry;
        entry1->setUuid(QUuid::createUuid());
        entry1->setTitle(QStringLiteral("Site One"));
        QUrl savedUrl(pngServer.baseUrl());
        savedUrl.setUserInfo(QStringLiteral("user:password"));
        savedUrl.setPath(QStringLiteral("/login"));
        savedUrl.setQuery(QStringLiteral("secret=should-not-be-sent"));
        entry1->setUrl(savedUrl.toString());
        entry1->setGroup(db->rootGroup());

        QTRY_VERIFY_WITH_TIMEOUT(!entry1->iconUuid().isNull(), 5000);
        QVERIFY(db->isModified());
        QCOMPARE(existingEntry->iconUuid(), existingIconUuid);
        QVERIFY(entry1->iconUuid() != existingIconUuid);
        const QImage fetchedPng = QImage::fromData(db->metadata()->customIcon(entry1->iconUuid()).data);
        QCOMPARE(fetchedPng.size(), QSize(128, 128));
        QVERIFY(hasPixelNear(fetchedPng, pngColor));

        // Requests went only to that host, never carried cookies, and never sent the entry's path/query.
        QCOMPARE(pngServer.countPath(QStringLiteral("/")), 1);
        QCOMPARE(pngServer.countPath(QStringLiteral("/t.png")), 1);
        QCOMPARE(pngServer.requests().size(), 2);
        for (const auto& req : pngServer.requests()) {
            QCOMPARE(req.method, QStringLiteral("GET"));
            QCOMPARE(req.host, pngServer.expectedHostHeader());
            QVERIFY(!req.hasCookie);
            QVERIFY(!req.hasAuthorization);
        }
        // Server's Set-Cookie must not have been stored in the cookie jar.
        for (const auto& cookie : jar->cookiesForUrl(pngOriginUrl)) {
            QVERIFY(cookie.name() != QByteArrayLiteral("qafl_server_cookie"));
        }

        // A second entry for the same host must not trigger a second fetch.
        auto entry2 = new Entry;
        entry2->setUuid(QUuid::createUuid());
        entry2->setTitle(QStringLiteral("Site One Again"));
        entry2->setUrl(pngServer.baseUrl() + QStringLiteral("account"));
        entry2->setGroup(db->rootGroup());

        auto secondDb = makeUnlockedDatabase();
        DatabaseWidget secondWidget(secondDb);
        auto secondVaultEntry = new Entry;
        secondVaultEntry->setUuid(QUuid::createUuid());
        secondVaultEntry->setUrl(pngServer.baseUrl());
        secondVaultEntry->setGroup(secondDb->rootGroup());
        QTest::qWait(2000);
        QCOMPARE(pngServer.requests().size(), 2);
        QCOMPARE(entry2->iconUuid(), entry1->iconUuid());
        QVERIFY(!secondVaultEntry->iconUuid().isNull());
        QCOMPARE(secondDb->metadata()->customIcon(secondVaultEntry->iconUuid()).data,
                 db->metadata()->customIcon(entry1->iconUuid()).data);

        // SVG icon case on a second local server.
        svgServer.addRoute(
            QStringLiteral("/"),
            "text/html; charset=utf-8",
            "<html><head><link rel=\"icon\" type=\"image/svg+xml\" href=\"/logo.svg\"></head></html>");
        svgServer.addRoute(QStringLiteral("/logo.svg"), "text/plain", {}, 302, "Location: /vector.svg\r\n");
        svgServer.addRoute(
            QStringLiteral("/vector.svg"),
            "image/svg+xml",
            "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 24 24\">"
            "<rect width=\"24\" height=\"24\" fill=\"#1F63C4\"/>"
            "</svg>");

        auto svgEntry = new Entry;
        svgEntry->setUuid(QUuid::createUuid());
        svgEntry->setTitle(QStringLiteral("Vector Site"));
        svgEntry->setUrl(svgServer.baseUrl());
        svgEntry->setGroup(db->rootGroup());

        QTRY_VERIFY_WITH_TIMEOUT(!svgEntry->iconUuid().isNull(), 5000);
        const QImage fetchedSvg = QImage::fromData(db->metadata()->customIcon(svgEntry->iconUuid()).data);
        QCOMPARE(fetchedSvg.size(), QSize(128, 128));
        QVERIFY(hasPixelNear(fetchedSvg, QColor(0x1F, 0x63, 0xC4)));
        QCOMPARE(svgServer.countPath(QStringLiteral("/")), 1);
        QCOMPARE(svgServer.countPath(QStringLiteral("/logo.svg")), 1);
        QCOMPARE(svgServer.countPath(QStringLiteral("/vector.svg")), 1);
        QCOMPARE(svgServer.requests().size(), 3);
        for (const auto& req : svgServer.requests()) {
            QCOMPARE(req.host, svgServer.expectedHostHeader());
            QVERIFY(!req.hasCookie);
        }
    }

    void testSiteLogoDebounceAndFaviconIcoOnly()
    {
        Qafl::setTheme(true, false);
        Qafl::Settings::setFetchSiteLogos(true);

        LocalHttpServer debounceServer;
        QVERIFY(debounceServer.start());
        debounceServer.addRoute(
            QStringLiteral("/"),
            "text/html; charset=utf-8",
            "<html><head><link rel=\"apple-touch-icon\" href=\"/t.png\"></head></html>");
        debounceServer.addRoute(QStringLiteral("/t.png"), "image/png", makeSolidPng(180, 180, QColor(45, 130, 85)));

        LocalHttpServer icoOnlyServer;
        QVERIFY(icoOnlyServer.start());
        icoOnlyServer.addRoute(
            QStringLiteral("/"),
            "text/html; charset=utf-8",
            "<html><head><link rel=\"shortcut icon\" href=\"/favicon.ico\"></head></html>");
        icoOnlyServer.addRoute(
            QStringLiteral("/apple-touch-icon.png"), "text/plain", {}, 302, "Location: /favicon.ico\r\n");
        icoOnlyServer.addRoute(QStringLiteral("/favicon.ico"), "image/x-icon", makeSolidPng(64, 64, QColor(90, 90, 90)));

        auto db = makeUnlockedDatabase();
        DatabaseWidget dbWidget(db);

        // Typing changes within 1.5 s must coalesce into a single fetch.
        auto typingEntry = new Entry;
        typingEntry->setUuid(QUuid::createUuid());
        typingEntry->setTitle(QStringLiteral("Typing Site"));
        typingEntry->setUrl(debounceServer.baseUrl() + QStringLiteral("a"));
        typingEntry->setGroup(db->rootGroup());

        QTest::qWait(400);
        typingEntry->setUrl(debounceServer.baseUrl() + QStringLiteral("ab"));
        QTest::qWait(400);
        typingEntry->setUrl(debounceServer.baseUrl() + QStringLiteral("abc"));
        QCOMPARE(debounceServer.requests().size(), 0);

        QTRY_VERIFY_WITH_TIMEOUT(!typingEntry->iconUuid().isNull(), 5000);
        QCOMPARE(debounceServer.countPath(QStringLiteral("/")), 1);
        QCOMPARE(debounceServer.countPath(QStringLiteral("/t.png")), 1);

        // A page whose icon is only favicon.ico must give no custom icon (letter tile stays) and never request .ico.
        auto icoEntry = new Entry;
        icoEntry->setUuid(QUuid::createUuid());
        icoEntry->setTitle(QStringLiteral("Legacy Site"));
        icoEntry->setUrl(icoOnlyServer.baseUrl());
        icoEntry->setGroup(db->rootGroup());

        QTRY_VERIFY_WITH_TIMEOUT(icoOnlyServer.countPath(QStringLiteral("/favicon.svg")) == 1, 5000);
        QTest::qWait(200);
        QCOMPARE(icoOnlyServer.countPath(QStringLiteral("/apple-touch-icon.png")), 1);
        QCOMPARE(icoOnlyServer.countPath(QStringLiteral("/favicon.ico")), 0);
        QVERIFY(icoEntry->iconUuid().isNull());
        const QImage tileImage =
            Qafl::IconTheme::entryIconPixmap(icoEntry, Default, nullptr, Qafl::IconTheme::ListRowTileSize).toImage();
        QCOMPARE(tileImage,
                 Qafl::IconTheme::letterTile(Qafl::IconTheme::letters(u"Legacy Site"),
                                             Qafl::IconTheme::letterTileHue(u"Legacy Site"),
                                             Qafl::IconTheme::ListRowTileSize,
                                             qGuiApp->devicePixelRatio())
                     .toImage());
    }

    void testSiteLogoGuardsLockedSettingOffAndClassic()
    {
        LocalHttpServer server;
        QVERIFY(server.start());
        server.addRoute(
            QStringLiteral("/"),
            "text/html; charset=utf-8",
            "<html><head><link rel=\"apple-touch-icon\" href=\"/t.png\"></head></html>");
        server.addRoute(QStringLiteral("/t.png"), "image/png", makeSolidPng(180, 180, QColor(30, 100, 160)));

        // 1) Setting OFF in Qafl theme -> never fetches.
        {
            Qafl::setTheme(true, false);
            Qafl::Settings::setFetchSiteLogos(false);
            auto dbOff = makeUnlockedDatabase();
            DatabaseWidget widgetOff(dbOff);
            auto entryOff = new Entry;
            entryOff->setUuid(QUuid::createUuid());
            entryOff->setTitle(QStringLiteral("Setting Off"));
            entryOff->setUrl(server.baseUrl());
            entryOff->setGroup(dbOff->rootGroup());
            QTest::qWait(2000);
            QCOMPARE(server.requests().size(), 0);
            QVERIFY(entryOff->iconUuid().isNull());
        }

        // 2) Locked vault (both initially locked and locked before debounce fires) -> never fetches.
        {
            Qafl::setTheme(true, false);
            Qafl::Settings::setFetchSiteLogos(true);
            auto lockedDb = QSharedPointer<Database>::create();
            DatabaseWidget lockedWidget(lockedDb);
            QVERIFY(lockedWidget.isLocked());
            auto lockedEntry = new Entry;
            lockedEntry->setUuid(QUuid::createUuid());
            lockedEntry->setTitle(QStringLiteral("Locked Vault"));
            lockedEntry->setUrl(server.baseUrl());
            lockedEntry->setGroup(lockedDb->rootGroup());

            auto lockMidwayDb = makeUnlockedDatabase();
            DatabaseWidget lockMidwayWidget(lockMidwayDb);
            auto lockMidwayEntry = new Entry;
            lockMidwayEntry->setUuid(QUuid::createUuid());
            lockMidwayEntry->setTitle(QStringLiteral("Lock Before Debounce"));
            lockMidwayEntry->setUrl(server.baseUrl());
            lockMidwayEntry->setGroup(lockMidwayDb->rootGroup());
            lockMidwayDb->markAsClean();
            QVERIFY(lockMidwayWidget.lock());

            QTest::qWait(2000);
            QCOMPARE(server.requests().size(), 0);
            QVERIFY(lockedEntry->iconUuid().isNull());
        }

        // 3) Classic theme -> never fetches automatically even with setting ON.
        {
            Qafl::setTheme(false, false);
            Qafl::Settings::setFetchSiteLogos(true);
            auto classicDb = makeUnlockedDatabase();
            DatabaseWidget classicWidget(classicDb);
            auto classicEntry = new Entry;
            classicEntry->setUuid(QUuid::createUuid());
            classicEntry->setTitle(QStringLiteral("Classic Vault"));
            classicEntry->setUrl(server.baseUrl());
            classicEntry->setGroup(classicDb->rootGroup());

            QTest::qWait(2000);
            QCOMPARE(server.requests().size(), 0);
            QVERIFY(classicEntry->iconUuid().isNull());
        }
    }

    void testPrivateAndInternalHostsBlockedAndDiskCache()
    {
        Qafl::SiteLogos::clearLogoCache();
        auto db = makeUnlockedDatabase();
        DatabaseWidget widget(db);

        {
            Qafl::SiteLogos::setAllowLoopbackForTesting(false);
            const auto restoreLoopback = qScopeGuard([] { Qafl::SiteLogos::setAllowLoopbackForTesting(true); });
            const QStringList blockedUrls = {
                QStringLiteral("http://127.0.0.1:8080"),
                QStringLiteral("https://localhost/login"),
                QStringLiteral("https://192.168.1.10/"),
                QStringLiteral("https://10.0.0.5/"),
                QStringLiteral("https://172.16.0.1/"),
                QStringLiteral("https://nas.local/"),
                QStringLiteral("https://portal.internal/"),
                QStringLiteral("https://router.home/"),
                QStringLiteral("https://[::1]/"),
                QStringLiteral("https://singlehost/"),
                QStringLiteral("https://") + QString::fromLatin1(QUrl::toAce(QStringLiteral("g\u043Eogle.com"))) + QLatin1Char('/'),
            };
            for (const auto& url : blockedUrls) {
                auto* entry = addEntry(*db, url);
                QVERIFY2(!Qafl::SiteLogos::canFetchForEntry(&widget, entry), qPrintable(url));
            }
        }

        // Public-style test host populates 30-day disk cache, which serves later lookups offline.
        Qafl::SiteLogos::setAllowLoopbackForTesting(true);
        LocalHttpServer server;
        QVERIFY(server.start());
        server.addRoute("/", "text/html", SvgLink);
        server.addRoute("/logo.svg", "image/svg+xml", SvgMark);

        const QString baseUrl = server.baseUrl();
        auto* first = addEntry(*db, baseUrl);
        Qafl::SiteLogos::fetchForEntry(&widget, first);
        QTRY_COMPARE_WITH_TIMEOUT(customIcon(*db, first).size(), QSize(128, 128), 5000);
        const int fetchedReqs = server.requests().size();
        QVERIFY(fetchedReqs >= 2);
        const QString cacheDir = QDir(QStandardPaths::writableLocation(QStandardPaths::CacheLocation))
                                     .filePath(QStringLiteral("qafl-logos"));
        QVERIFY(!QDir(cacheDir).entryList(QStringList{QStringLiteral("*.png")}, QDir::Files).isEmpty());

        server.stop();
        auto db2 = makeUnlockedDatabase();
        DatabaseWidget widget2(db2);
        auto* second = addEntry(*db2, baseUrl);
        Qafl::SiteLogos::fetchForEntry(&widget2, second);
        QTRY_COMPARE_WITH_TIMEOUT(customIcon(*db2, second).size(), QSize(128, 128), 5000);
        QCOMPARE(server.requests().size(), fetchedReqs);

        Qafl::SiteLogos::clearLogoCache();
        QVERIFY(!QDir(cacheDir).exists());
    }
};

int main(int argc, char* argv[])
{
    Application app(argc, argv);
    TestQaflSiteLogos test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}
#include "TestQaflSiteLogos.moc"
