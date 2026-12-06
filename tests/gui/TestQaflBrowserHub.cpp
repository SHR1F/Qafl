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
#include "browser/BrowserService.h"
#include "browser/BrowserSettings.h"
#include "config-keepassx-tests.h"
#include "config-keepassx.h"
#include "core/Config.h"
#include "core/CustomData.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/EntryAttributes.h"
#include "core/Group.h"
#include "core/Metadata.h"
#include "crypto/Crypto.h"
#include "gui/Application.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/MainWindow.h"
#include "gui/styles/qafl/QaflBrowserHub.h"
#include "gui/styles/qafl/QaflEnrollTotp.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflQrScanner.h"
#include "keys/CompositeKey.h"
#include "keys/PasswordKey.h"
#include "qrcode/QrCode.h"

#include <QAbstractButton>
#include <QBuffer>
#include <QCheckBox>
#include <QPainter>
#include <QSignalSpy>
#include <QSvgRenderer>
#include <QTemporaryDir>
#include <QTest>

namespace
{
    QSharedPointer<Database> makeTestVault()
    {
        auto db = QSharedPointer<Database>::create();
        auto key = QSharedPointer<CompositeKey>::create();
        key->addKey(QSharedPointer<PasswordKey>::create(QStringLiteral("BrowserHubPass-123")));
        db->setKey(key);
        db->metadata()->setName(QStringLiteral("BrowserHubVault"));
        return db;
    }

    Entry* addPasskeyEntry(Database* db, const QString& title, const QString& rp, const QString& username)
    {
        auto* e = new Entry();
        e->setUuid(QUuid::createUuid());
        e->setTitle(title);
        e->setUsername(username);
        e->setUrl(QStringLiteral("https://") + rp);
        e->attributes()->set(EntryAttributes::KPEX_PASSKEY_PRIVATE_KEY_PEM,
                             QStringLiteral("-----BEGIN PRIVATE KEY-----\nTEST\n-----END PRIVATE KEY-----"),
                             true);
        e->attributes()->set(EntryAttributes::KPEX_PASSKEY_RELYING_PARTY, rp);
        e->attributes()->set(EntryAttributes::KPEX_PASSKEY_USERNAME, username);
        e->attributes()->set(EntryAttributes::KPEX_PASSKEY_CREDENTIAL_ID, QStringLiteral("cred-id-123"));
        e->attributes()->set(EntryAttributes::KPEX_PASSKEY_USER_HANDLE, QStringLiteral("user-handle-123"));
        e->setGroup(db->rootGroup());
        return e;
    }

    QImage renderQrToImage(const QString& payload, int sizePx = 280, bool invert = false)
    {
        QrCode qr(payload);
        QBuffer svgBuf;
        if (!svgBuf.open(QIODevice::WriteOnly)) {
            return {};
        }
        qr.writeSvg(&svgBuf, 96, 4);
        svgBuf.close();

        QSvgRenderer renderer(svgBuf.data());
        QImage img(sizePx, sizePx, QImage::Format_ARGB32);
        img.fill(Qt::white);
        QPainter painter(&img);
        renderer.render(&painter, img.rect());
        painter.end();

        if (invert) {
            img.invertPixels(QImage::InvertRgb);
        }
        return img;
    }
} // namespace

class TestQaflBrowserHub : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(Crypto::init());
        QVERIFY(m_configDir.isValid());
        const QString ro = m_configDir.filePath(QStringLiteral("roaming.ini"));
        const QString lo = m_configDir.filePath(QStringLiteral("local.ini"));
        Config::createConfigFromFile(ro, lo);
        Application::bootstrap(QStringLiteral("en_US"));
        config()->set(Config::GUI_ApplicationTheme, QStringLiteral("light"));
        config()->set(Config::AutoSaveAfterEveryChange, false);
        config()->set(Config::UpdateCheckMessageShown, true);
        config()->set(Config::GUI_CheckForUpdates, false);
        config()->set(Config::Messages_HidePreReleaseWarning, KEEPASSXC_VERSION);
        AutoType::createTestInstance();
        kpxcApp->applyTheme();
        QVERIFY(Qafl::isActive());
    }

    void qrDecoderNormalInvertedAndWipe()
    {
        if (!Qafl::QrScanner::isDecoderAvailable()) {
            QSKIP("ZXing-C++ decoder is not compiled into this build.");
        }

        const QString uri =
            QStringLiteral("otpauth://totp/GitHub:alice@example.com?secret=JBSWY3DPEHPK3PXP&issuer=GitHub");

        // Normal black-on-white QR code
        {
            const QImage normalImg = renderQrToImage(uri, 280, false);
            const auto res = Qafl::QrScanner::decodeImage(normalImg);
            QVERIFY2(res.ok, qPrintable(res.error));
            QCOMPARE(res.payload, uri);
        }

        // Inverted white-on-black (dark mode) QR code
        {
            const QImage darkImg = renderQrToImage(uri, 280, true);
            const auto res = Qafl::QrScanner::decodeImage(darkImg);
            QVERIFY2(res.ok, qPrintable(res.error));
            QCOMPARE(res.payload, uri);
        }

        // Explicit wipeImage clears pixel buffer
        {
            QImage buf(64, 64, QImage::Format_Grayscale8);
            buf.fill(0xAA);
            Qafl::QrScanner::wipeImage(buf);
            QVERIFY(buf.isNull());
        }

        // Smart auto-detect across multiple screens with a decoy URL QR + an otpauth:// QR
        {
            QImage emptyScreen(800, 600, QImage::Format_ARGB32);
            emptyScreen.fill(Qt::white);

            QImage browserScreen(1280, 720, QImage::Format_ARGB32);
            browserScreen.fill(QColor(0xF6, 0xF7, 0xF7));
            QPainter p(&browserScreen);
            p.drawImage(QPoint(120, 180), renderQrToImage(QStringLiteral("https://example.com/download-app"), 260, false));
            p.drawImage(QPoint(760, 200), renderQrToImage(uri, 260, false));
            p.end();

            const auto autoRes = Qafl::QrScanner::autoDetectOtpAuthInScreens({emptyScreen, browserScreen});
            QVERIFY2(autoRes.ok, qPrintable(autoRes.error));
            QCOMPARE(autoRes.payload, uri);
        }
    }

    void enrollTotpOriginMismatchDetection()
    {
        // Lookalike / phishing domain vs issuer
        QVERIFY(Qafl::EnrollTotp::isOriginIssuerMismatch(
            QStringLiteral("https://github-login.example"), QStringLiteral("GitHub"), false));
        // Explicit domain issuer on wrong site
        QVERIFY(Qafl::EnrollTotp::isOriginIssuerMismatch(
            QStringLiteral("https://evil.example"), QStringLiteral("github.com"), false));
        // Legitimate matches
        QVERIFY(!Qafl::EnrollTotp::isOriginIssuerMismatch(
            QStringLiteral("https://github.com/settings/security"), QStringLiteral("GitHub"), true));
        QVERIFY(!Qafl::EnrollTotp::isOriginIssuerMismatch(
            QStringLiteral("https://example.com"), QStringLiteral("ExampleSite"), true));

        auto db = makeTestVault();
        const QString ghUri =
            QStringLiteral("otpauth://totp/GitHub:alice@example.com?secret=JBSWY3DPEHPK3PXP&issuer=GitHub");
        Qafl::EnrollTotp::Dialog dlg(nullptr, db, {}, ghUri, QStringLiteral("https://github-login.example"));
        QCOMPARE(dlg.state(), Qafl::EnrollTotp::Dialog::State::OriginMismatch);
        auto* banner = dlg.findChild<QWidget*>(QStringLiteral("qaflEnrollTotpMismatchBanner"));
        QVERIFY(banner);
        dlg.reject();
        QVERIFY(dlg.hasWipedSecrets());
    }

    void browserHubTelemetryAndPasskeys()
    {
        MainWindow window;
        auto db = makeTestVault();
        Entry* ghPasskey = addPasskeyEntry(db.data(), QStringLiteral("GitHub"), QStringLiteral("github.com"),
                                           QStringLiteral("alice"));
        addPasskeyEntry(db.data(), QStringLiteral("Cloudflare"), QStringLiteral("dash.cloudflare.com"),
                        QStringLiteral("ops@example.test"));

        // Add one regular non-passkey login
        auto* regular = new Entry();
        regular->setUuid(QUuid::createUuid());
        regular->setTitle(QStringLiteral("RegularLogin"));
        regular->setGroup(db->rootGroup());

        // Add one paired browser key to vault metadata
        db->metadata()->customData()->set(CustomData::BrowserKeyPrefix + QStringLiteral("Edge-Desktop"),
                                          QStringLiteral("dummy-public-key"));

        auto* tabWidget = window.findChild<DatabaseTabWidget*>(QStringLiteral("tabWidget"));
        QVERIFY(tabWidget);
        auto* dbWidget = new DatabaseWidget(db, tabWidget);
        tabWidget->addDatabaseTab(dbWidget);
        QCoreApplication::processEvents();

        Qafl::BrowserHub::Widget hub(dbWidget);
        hub.show();
        QCoreApplication::processEvents();

        QCOMPARE(hub.passkeyCount(), 2);
        QCOMPARE(hub.pairedVaultKeyCount(), 1);
        QCOMPARE(browserService()->activeProxyCount(), 0);

        // Clicking the GitHub passkey row emits entryOpenRequested(ghPasskey).
        // Entries are sorted alphabetically: Cloudflare = row 0, GitHub = row 1.
        QSignalSpy openSpy(&hub, &Qafl::BrowserHub::Widget::entryOpenRequested);
        auto* ghRow = hub.findChild<QAbstractButton*>(QStringLiteral("qaflPasskeyRow_1"));
        QVERIFY(ghRow);
        ghRow->click();
        QCOMPARE(openSpy.count(), 1);
        QCOMPARE(openSpy.first().first().value<Entry*>(), ghPasskey);

        // Master toggle controls BrowserSettings & BrowserService state.
        auto* masterToggle = hub.findChild<QCheckBox*>(QStringLiteral("qaflBrowserMasterToggle"));
        QVERIFY(masterToggle);
        masterToggle->setChecked(false);
        QVERIFY(!browserSettings()->isEnabled());
        QVERIFY(!browserService()->isEnabled());
        QCOMPARE(hub.statusPillText(), QStringLiteral("Off"));
    }

private:
    QTemporaryDir m_configDir;
};

int main(int argc, char** argv)
{
    Application app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    QLocale::setDefault(QLocale::c());
    TestQaflBrowserHub test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}
#include "TestQaflBrowserHub.moc"
