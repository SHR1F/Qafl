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
#include "browser/NativeMessageInstaller.h"
#include "config-keepassx-tests.h"
#include "config-keepassx.h"
#include "core/Config.h"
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
#include "gui/qafl/entry/QaflPasskeys.h"
#include "gui/qafl/entry/QaflEnrollTotp.h"
#include "gui/styles/qafl/QaflNote.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/qafl/entry/QaflQrScanner.h"
#include "keys/CompositeKey.h"
#include "keys/PasswordKey.h"
#include "qrcode/QrCode.h"

#include <QAbstractButton>
#include <QBuffer>
#include <QDialog>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPainter>
#include <QPointer>
#include <QScopeGuard>
#include <QSettings>
#include <QStandardPaths>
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
        auto* warning = dlg.findChild<Qafl::Note*>();
        QVERIFY(warning && warning->isVisibleTo(&dlg));
        dlg.reject();
        QVERIFY(dlg.hasWipedSecrets());
    }

    void passkeysOfTheOpenVault()
    {
        MainWindow window;
        auto db = makeTestVault();
        auto* github = addPasskeyEntry(db.data(), QStringLiteral("GitHub"), QStringLiteral("github.com"),
                                       QStringLiteral("alice"));
        addPasskeyEntry(db.data(), QStringLiteral("Cloudflare"), QStringLiteral("dash.cloudflare.com"),
                        QStringLiteral("ops@example.test"));
        auto* thrownAway = addPasskeyEntry(db.data(), QStringLiteral("Old"), QStringLiteral("old.example"),
                                           QStringLiteral("alice"));
        db->recycleEntry(thrownAway);
        auto* plain = new Entry();
        plain->setUuid(QUuid::createUuid());
        plain->setTitle(QStringLiteral("RegularLogin"));
        plain->setGroup(db->rootGroup());

        auto* tabs = window.findChild<DatabaseTabWidget*>(QStringLiteral("tabWidget"));
        QVERIFY(tabs);
        auto* vault = new DatabaseWidget(db, tabs);
        tabs->addDatabaseTab(vault);
        window.show();
        QCoreApplication::processEvents();

        // By name, and nothing that is in Deleted.
        const auto found = Qafl::Passkeys::all(db.data());
        QCOMPARE(found.size(), 2);
        QCOMPARE(found.first()->title(), QStringLiteral("Cloudflare"));

        const auto openSheet = [&] {
            Qafl::Passkeys::open(vault);
            QCoreApplication::processEvents();
            return window.findChild<QDialog*>(QStringLiteral("qaflPasskeys"));
        };
        const auto rows = [](QDialog* sheet) {
            QList<QAbstractButton*> shown;
            for (auto* row : sheet->findChildren<QAbstractButton*>(QStringLiteral("qaflPasskeyRow"))) {
                if (row->isVisible()) {
                    shown.append(row);
                }
            }
            return shown;
        };
        QPointer<QDialog> sheet = openSheet();
        QVERIFY(sheet && sheet->isVisible());
        QCOMPARE(rows(sheet).size(), 2);
        QCOMPARE(sheet->findChildren<QAbstractButton*>(QStringLiteral("qaflPasskeyCopy")).size(), 2);
        QVERIFY(sheet->findChild<QAbstractButton*>(QStringLiteral("qaflPasskeysImport")));

        // It follows the vault while it is open.
        plain->attributes()->set(EntryAttributes::KPEX_PASSKEY_PRIVATE_KEY_PEM, QStringLiteral("key"), true);
        QTRY_COMPARE(rows(sheet).size(), 3);

        // A row goes to its item.
        for (auto* row : rows(sheet)) {
            if (row->text() == QStringLiteral("GitHub")) {
                row->click();
                break;
            }
        }
        QTRY_VERIFY(!sheet);
        QTRY_COMPARE(vault->currentSelectedEntry(), github);

        // Locking closes it.
        db->markAsClean();
        sheet = openSheet();
        QVERIFY(sheet);
        QVERIFY(vault->lock());
        QTRY_VERIFY(!sheet);
        Qafl::Passkeys::open(vault);
        QVERIFY(!window.findChild<QDialog*>(QStringLiteral("qaflPasskeys")));
    }

    void nativeMessagingAllowsQaflBrowserAndUpstreamIds()
    {
        QStandardPaths::setTestModeEnabled(true);
        const QString prevLocation = browserSettings()->customBrowserLocation();
        const int prevType = browserSettings()->customBrowserType();

        NativeMessageInstaller installer;
#ifdef Q_OS_WIN
        const QString testTarget =
            QStringLiteral("HKEY_CURRENT_USER\\Software\\QaflUnitTest\\NativeMessagingHosts\\org.keepassxc.keepassxc_browser");
#else
        QTemporaryDir customDir;
        QVERIFY(customDir.isValid());
        const QString testTarget = customDir.path();
#endif
        browserSettings()->setCustomBrowserType(BrowserShared::CHROME);
        browserSettings()->setCustomBrowserLocation(testTarget);

        const auto cleanup = qScopeGuard([&]() {
            installer.setBrowserEnabled(BrowserShared::CUSTOM, false);
#ifdef Q_OS_WIN
            QSettings reg(QStringLiteral("HKEY_CURRENT_USER\\Software\\QaflUnitTest"), QSettings::NativeFormat);
            reg.remove(QString());
#endif
            browserSettings()->setCustomBrowserType(prevType);
            browserSettings()->setCustomBrowserLocation(prevLocation);
        });

        installer.setBrowserEnabled(BrowserShared::CUSTOM, true);

#ifdef Q_OS_WIN
        QString jsonPath =
            QDir(QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation))
                .filePath(QStringLiteral("org.keepassxc.keepassxc_browser_custom.json"));
#else
        QString jsonPath = QDir(testTarget).filePath(QStringLiteral("org.keepassxc.keepassxc_browser.json"));
#endif
        // Under ctest the installer writes manifests below QAFL_NATIVE_MESSAGING_TEST_ROOT.
        const QString testRoot = qEnvironmentVariable("QAFL_NATIVE_MESSAGING_TEST_ROOT");
        if (!testRoot.isEmpty()) {
            QString relative = QDir::fromNativeSeparators(jsonPath);
            relative.remove(QLatin1Char(':'));
            while (relative.startsWith(QLatin1Char('/'))) {
                relative.remove(0, 1);
            }
            jsonPath = QDir(testRoot).filePath(relative);
        }
        QFile f(jsonPath);
        QVERIFY2(f.exists(), qPrintable(jsonPath));
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
        f.close();
        QVERIFY(doc.isObject());

        const QJsonArray origins = doc.object().value(QStringLiteral("allowed_origins")).toArray();
        QStringList originList;
        for (const QJsonValue& v : origins) {
            originList.append(v.toString());
        }
        QVERIFY(originList.contains(QStringLiteral("chrome-extension://gdnodhclpbldnmepjfikjbghfkcnkpnn/")));
        QVERIFY(originList.contains(QStringLiteral("chrome-extension://pdffhmdngciaglkoonimfcmckehcpafo/")));
        QVERIFY(originList.contains(QStringLiteral("chrome-extension://oboonakemofpalcgghocfoadofidjkkk/")));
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
