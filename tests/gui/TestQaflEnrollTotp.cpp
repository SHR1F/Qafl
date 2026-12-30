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

#include "browser/BrowserAction.h"
#include "browser/BrowserMessageBuilder.h"
#include "browser/BrowserService.h"
#include "autotype/AutoType.h"
#include "config-keepassx-tests.h"
#include "config-keepassx.h"
#include "core/Config.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/Group.h"
#include "core/Metadata.h"
#include "core/Totp.h"
#include "crypto/Crypto.h"
#include "gui/Application.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/MainWindow.h"
#include "gui/qafl/entry/QaflEnrollTotp.h"
#include "gui/styles/qafl/QaflNote.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "keys/CompositeKey.h"
#include "keys/PasswordKey.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QRadioButton>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

#include <memory>
#include <optional>

namespace
{
    const QString VALID_TOTP_URI =
        QStringLiteral("otpauth://totp/ExampleSite:alice@example.com?secret=JBSWY3DPEHPK3PXP&issuer=ExampleSite");
    const QString SECOND_TOTP_URI =
        QStringLiteral("otpauth://totp/ExampleSite:bob@example.com?secret=GEZDGNBVGY3TQOJQ&issuer=ExampleSite");
    const QString HOTP_URI =
        QStringLiteral("otpauth://hotp/ExampleSite:alice@example.com?secret=JBSWY3DPEHPK3PXP&counter=1");
    const QString NONCE_B64 = QStringLiteral("AAAAAAAAAAAABBBBBBBBBBBBAAAAAAAA");

    QSharedPointer<Database> makeTestDb()
    {
        auto db = QSharedPointer<Database>::create();
        auto key = QSharedPointer<CompositeKey>::create();
        key->addKey(QSharedPointer<PasswordKey>::create(QStringLiteral("TestPass-123")));
        db->setKey(key);
        db->metadata()->setName(QStringLiteral("EnrollTestVault"));
        return db;
    }

    Entry* makeEntry(Database* db, const QString& title, const QString& username, const QString& url)
    {
        auto* entry = new Entry();
        entry->setUuid(QUuid::createUuid());
        entry->setTitle(title);
        entry->setUsername(username);
        entry->setUrl(url);
        entry->setGroup(db->rootGroup());
        return entry;
    }
} // namespace

class TestQaflEnrollTotp : public QObject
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
        config()->set(Config::GUI_ApplicationTheme, QStringLiteral("light"));
        config()->set(Config::AutoSaveAfterEveryChange, false);
        config()->set(Config::UpdateCheckMessageShown, true);
        config()->set(Config::GUI_CheckForUpdates, false);
        config()->set(Config::Messages_HidePreReleaseWarning, KEEPASSXC_VERSION);
        AutoType::createTestInstance();
        kpxcApp->applyTheme();
        QVERIFY(Qafl::isActive());
        // As in the app: the main window starts the services that a vault view and the browser service need.
        m_window = std::make_unique<MainWindow>();
    }

    void cleanupTestCase()
    {
        m_window.reset();
    }

    void uriValidationAndLimits()
    {
        QString err;
        const auto valid = Qafl::EnrollTotp::parseAndValidateUri(VALID_TOTP_URI, err);
        QVERIFY2(valid.has_value(), qPrintable(err));
        QCOMPARE(valid->issuer, QStringLiteral("ExampleSite"));
        QCOMPARE(valid->account, QStringLiteral("alice@example.com"));
        QCOMPARE(valid->digits, 6u);
        QCOMPARE(valid->period, 30u);

        const auto hotp = Qafl::EnrollTotp::parseAndValidateUri(HOTP_URI, err);
        QVERIFY(!hotp.has_value());
        QVERIFY(err.contains(QStringLiteral("time-based"), Qt::CaseInsensitive)
                || err.contains(QStringLiteral("totp"), Qt::CaseInsensitive));

        const auto badSecret = Qafl::EnrollTotp::parseAndValidateUri(
            QStringLiteral("otpauth://totp/Site:user?secret=NOT!VALID!BASE32"), err);
        QVERIFY(!badSecret.has_value());
        QVERIFY(!err.isEmpty());

        const QString oversized = QStringLiteral("otpauth://totp/Site:user?secret=JBSWY3DPEHPK3PXP&pad=")
            + QString(Qafl::EnrollTotp::MAX_URI_LENGTH + 16, QLatin1Char('A'));
        const auto tooLong = Qafl::EnrollTotp::parseAndValidateUri(oversized, err);
        QVERIFY(!tooLong.has_value());
        QVERIFY(err.contains(QStringLiteral("64"), Qt::CaseInsensitive));
    }

    void dialogSixStatesAndWipe()
    {
        auto db = makeTestDb();
        Entry* matched = makeEntry(db.data(), QStringLiteral("ExampleSite"), QStringLiteral("alice@example.com"),
                                   QStringLiteral("https://example.com"));
        Entry* secondary = makeEntry(db.data(), QStringLiteral("Example Alt"), QStringLiteral("bob@example.com"),
                                     QStringLiteral("https://example.com"));

        // 1. InvalidUri state & secret wipe on close/reject.
        {
            Qafl::EnrollTotp::Dialog dlg(nullptr, db, {matched}, HOTP_URI, QStringLiteral("https://example.com"));
            QCOMPARE(dlg.state(), Qafl::EnrollTotp::Dialog::State::InvalidUri);
            QVERIFY(!dlg.validationError().isEmpty());
            auto* confirm = dlg.findChild<QPushButton*>(QStringLiteral("qaflEnrollTotpConfirmButton"));
            QVERIFY(confirm && !confirm->isEnabled());
            dlg.reject();
            QVERIFY(dlg.hasWipedSecrets());
        }

        // 2. MatchedEntry -> ConfirmPreview (live 6-digit code) -> Enrolled + wipes dialog buffer.
        {
            Qafl::EnrollTotp::Dialog dlg(nullptr, db, {matched}, VALID_TOTP_URI, QStringLiteral("https://example.com"));
            QCOMPARE(dlg.state(), Qafl::EnrollTotp::Dialog::State::MatchedEntry);
            dlg.advance();
            QCOMPARE(dlg.state(), Qafl::EnrollTotp::Dialog::State::ConfirmPreview);
            QCOMPARE(dlg.previewCode().size(), 6);
            QVERIFY(dlg.confirmEnroll());
            QCOMPARE(dlg.state(), Qafl::EnrollTotp::Dialog::State::Enrolled);
            QCOMPARE(dlg.enrolledUuid(), matched->uuid());
            QVERIFY(dlg.hasWipedSecrets());
            QVERIFY(matched->hasValidTotp());
            QCOMPARE(matched->totp().size(), 6);
        }

        // 3. Single matched entry WITH existing TOTP -> starts in ReplaceWarning -> ConfirmPreview.
        {
            Qafl::EnrollTotp::Dialog dlg(nullptr, db, {matched}, SECOND_TOTP_URI, QStringLiteral("https://example.com"));
            QCOMPARE(dlg.state(), Qafl::EnrollTotp::Dialog::State::ReplaceWarning);
            const auto* warning = dlg.findChild<Qafl::Note*>(QStringLiteral("qaflEnrollTotpWarning"));
            QVERIFY(warning && !warning->isHidden());
            QCOMPARE(warning->kind(), Qafl::Note::Kind::Warning);
            // The code that is replaced can still be found.
            const auto before = matched->historyItems().size();
            dlg.advance();
            QCOMPARE(dlg.state(), Qafl::EnrollTotp::Dialog::State::ConfirmPreview);
            QVERIFY(dlg.confirmEnroll());
            QCOMPARE(matched->historyItems().size(), before + 1);
            QVERIFY(matched->historyItems().constLast()->hasValidTotp());
            dlg.close();
            QVERIFY(dlg.hasWipedSecrets());
        }

        // 4. Multiple matches / no match -> ChooseOrCreate: pick entry vs create new.
        {
            Qafl::EnrollTotp::Dialog dlg(nullptr, db, {matched, secondary}, SECOND_TOTP_URI,
                                         QStringLiteral("https://example.com"));
            QCOMPARE(dlg.state(), Qafl::EnrollTotp::Dialog::State::ChooseOrCreate);
            QVERIFY(dlg.selectEntry(matched));
            dlg.advance();
            QCOMPARE(dlg.state(), Qafl::EnrollTotp::Dialog::State::ReplaceWarning);
        }
        {
            const int beforeEntries = db->rootGroup()->entries().size();
            Qafl::EnrollTotp::Dialog dlg(nullptr, db, {}, SECOND_TOTP_URI, QStringLiteral("https://newsite.test"));
            QCOMPARE(dlg.state(), Qafl::EnrollTotp::Dialog::State::ChooseOrCreate);
            dlg.selectCreateNew();
            dlg.advance();
            QCOMPARE(dlg.state(), Qafl::EnrollTotp::Dialog::State::ConfirmPreview);
            QVERIFY(dlg.confirmEnroll());
            QCOMPARE(db->rootGroup()->entries().size(), beforeEntries + 1);
            Entry* created = db->rootGroup()->findEntryByUuid(dlg.enrolledUuid());
            QVERIFY(created && created->hasValidTotp());
        }
    }

    void chooseOrCreateNeverPicksAnUnrelatedItem()
    {
        auto db = makeTestDb();
        QList<Entry*> entries;
        for (int i = 0; i < 20; ++i) {
            entries.append(makeEntry(db.data(), QStringLiteral("Item %1").arg(i, 2, 10, QLatin1Char('0')),
                                     QStringLiteral("user"), QStringLiteral("https://item%1.test").arg(i)));
        }

        Qafl::EnrollTotp::Dialog dlg(nullptr, db, {}, SECOND_TOTP_URI, {});
        QCOMPARE(dlg.state(), Qafl::EnrollTotp::Dialog::State::ChooseOrCreate);
        auto* list = dlg.findChild<QListWidget*>(QStringLiteral("qaflEnrollTotpEntryList"));
        auto* create = dlg.findChild<QRadioButton*>(QStringLiteral("qaflEnrollTotpCreateRadio"));
        QVERIFY(list && create);
        // Every item can be chosen, and a new one is offered first.
        QCOMPARE(list->count(), entries.size());
        QVERIFY(create->isChecked());
        QCOMPARE(list->currentRow(), -1);

        // An item left for "Create new" can be picked again.
        list->setCurrentRow(3);
        QVERIFY(!create->isChecked());
        create->click();
        QCOMPARE(list->currentRow(), -1);
        list->setCurrentRow(3);
        dlg.advance();
        QCOMPARE(dlg.state(), Qafl::EnrollTotp::Dialog::State::ConfirmPreview);
        QVERIFY(dlg.confirmEnroll());
        QCOMPARE(dlg.enrolledUuid(), entries.at(3)->uuid());
        QCOMPARE(db->rootGroup()->entries().size(), entries.size());
    }

    void scanGoesToTheOpenItemAndAsksForAnotherAccount()
    {
        auto db = makeTestDb();
        Entry* alice = makeEntry(db.data(), QStringLiteral("ExampleSite"), QStringLiteral("alice@example.com"),
                                 QStringLiteral("https://example.com"));
        Entry* unrelated = makeEntry(db.data(), QStringLiteral("My bank"), QStringLiteral("shared"),
                                     QStringLiteral("https://bank.test"));
        DatabaseWidget widget(db);
        QVERIFY(!widget.isLocked());

        using Dialog = Qafl::EnrollTotp::Dialog;
        const auto stateShown = [&](const QString& uri, Entry* target, bool save) {
            std::optional<Dialog::State> state;
            QTimer::singleShot(0, &widget, [&] {
                if (auto* dlg = qobject_cast<Dialog*>(QApplication::activeModalWidget())) {
                    state = dlg->state();
                    if (save) {
                        dlg->confirmEnroll();
                    } else {
                        dlg->reject();
                    }
                }
            });
            const bool saved = Qafl::EnrollTotp::enrollFromUri(&widget, &widget, uri, {}, target);
            return saved == save ? state : std::nullopt;
        };

        // Scanned from the item's own page: that item, whatever the code's issuer says.
        QCOMPARE(stateShown(VALID_TOTP_URI, unrelated, true), std::make_optional(Dialog::State::MatchedEntry));
        QVERIFY(unrelated->hasValidTotp());
        QVERIFY(!alice->hasValidTotp());

        // Scanned from the menu: the site's login of the same account, else the person chooses.
        QCOMPARE(stateShown(VALID_TOTP_URI, nullptr, false), std::make_optional(Dialog::State::MatchedEntry));
        QCOMPARE(stateShown(SECOND_TOTP_URI, nullptr, false), std::make_optional(Dialog::State::ChooseOrCreate));
    }

    void browserIpcEnrollTotpErrorsAndDispatch()
    {
        const auto clientKeys = browserMessageBuilder()->getKeyPair();
        const auto serverKeys = browserMessageBuilder()->getKeyPair();

        BrowserAction action;
        action.m_clientPublicKey = clientKeys.first;
        action.m_publicKey = serverKeys.first;
        action.m_secretKey = serverKeys.second;
        action.m_associated = false;

        auto makeOuter = [&](const QJsonObject& inner) {
            const QString enc =
                browserMessageBuilder()->encryptMessage(inner, NONCE_B64, clientKeys.first, serverKeys.second);
            return QJsonObject{{QStringLiteral("action"), QStringLiteral("enroll-totp")},
                               {QStringLiteral("message"), enc},
                               {QStringLiteral("nonce"), NONCE_B64},
                               {QStringLiteral("clientID"), QStringLiteral("qafl-test-client")}};
        };

        // 1. Locked / no database open rejected even before handler invocation.
        {
            const QJsonObject reply = action.processClientMessage(
                nullptr, makeOuter({{QStringLiteral("action"), QStringLiteral("enroll-totp")},
                                    {QStringLiteral("otpauth"), VALID_TOTP_URI}}));
            QCOMPARE(reply.value(QStringLiteral("errorCode")).toString().toInt(),
                     static_cast<int>(ERROR_KEEPASS_DATABASE_NOT_OPENED));
        }

        // Open an unlocked database in tab widget.
        auto db = makeTestDb();
        Entry* existing = makeEntry(db.data(), QStringLiteral("Example"), QStringLiteral("alice@example.com"),
                                    QStringLiteral("https://example.com"));
        auto* tabWidget = m_window->findChild<DatabaseTabWidget*>(QStringLiteral("tabWidget"));
        QVERIFY(tabWidget);
        tabWidget->addDatabaseTab(new DatabaseWidget(db, tabWidget));
        QCoreApplication::processEvents();
        QVERIFY(browserService()->isDatabaseOpened());

        // 2. Unassociated client rejected while vault is open.
        {
            const QJsonObject reply = action.processClientMessage(
                nullptr, makeOuter({{QStringLiteral("action"), QStringLiteral("enroll-totp")},
                                    {QStringLiteral("otpauth"), VALID_TOTP_URI}}));
            QCOMPARE(reply.value(QStringLiteral("errorCode")).toString().toInt(),
                     static_cast<int>(ERROR_KEEPASS_ASSOCIATION_FAILED));
        }

        action.m_associated = true;

        // 3. HOTP rejected before handler invocation.
        bool handlerCalled = false;
        const auto restoreHandler = qScopeGuard([] { browserService()->setEnrollTotpHandler({}); });
        browserService()->setEnrollTotpHandler([&](QWidget*, const QSharedPointer<Database>&, const QList<Entry*>&,
                                                   const QString&, const QString&) -> QJsonObject {
            handlerCalled = true;
            return QJsonObject{{QStringLiteral("enrolled"), QStringLiteral("false")}};
        });

        {
            const QJsonObject reply = action.processClientMessage(
                nullptr, makeOuter({{QStringLiteral("action"), QStringLiteral("enroll-totp")},
                                    {QStringLiteral("otpauth"), HOTP_URI},
                                    {QStringLiteral("origin"), QStringLiteral("https://example.com")}}));
            QCOMPARE(reply.value(QStringLiteral("errorCode")).toString().toInt(),
                     static_cast<int>(ERROR_KEEPASS_INVALID_TOTP_URI));
            QVERIFY(!handlerCalled);
        }

        // 4. Oversized URI rejected before handler invocation.
        {
            const QString huge = QStringLiteral("otpauth://totp/Site:u?secret=JBSWY3DPEHPK3PXP&p=")
                + QString(66000, QLatin1Char('X'));
            const QJsonObject reply = action.processClientMessage(
                nullptr, makeOuter({{QStringLiteral("action"), QStringLiteral("enroll-totp")},
                                    {QStringLiteral("otpauth"), huge}}));
            QCOMPARE(reply.value(QStringLiteral("errorCode")).toString().toInt(),
                     static_cast<int>(ERROR_KEEPASS_INVALID_TOTP_URI));
            QVERIFY(!handlerCalled);
        }

        // 5. Valid enroll-totp dispatches handler and encrypts enrolled UUID response.
        QString seenUri;
        QString seenOrigin;
        browserService()->setEnrollTotpHandler([&](QWidget*, const QSharedPointer<Database>&, const QList<Entry*>&,
                                                   const QString& uri, const QString& origin) -> QJsonObject {
            handlerCalled = true;
            seenUri = uri;
            seenOrigin = origin;
            return QJsonObject{{QStringLiteral("enrolled"), QStringLiteral("true")},
                               {QStringLiteral("uuid"), existing->uuid().toString(QUuid::WithoutBraces)}};
        });

        {
            const QJsonObject reply = action.processClientMessage(
                nullptr, makeOuter({{QStringLiteral("action"), QStringLiteral("enroll-totp")},
                                    {QStringLiteral("otpauth"), VALID_TOTP_URI},
                                    {QStringLiteral("origin"), QStringLiteral("https://example.com")}}));
            QVERIFY(handlerCalled);
            QCOMPARE(seenUri, VALID_TOTP_URI);
            QCOMPARE(seenOrigin, QStringLiteral("https://example.com"));
            QVERIFY(!reply.contains(QStringLiteral("errorCode")));
            QVERIFY(reply.contains(QStringLiteral("message")));
            const QJsonObject decrypted = browserMessageBuilder()->decryptMessage(
                reply.value(QStringLiteral("message")).toString(),
                reply.value(QStringLiteral("nonce")).toString(),
                serverKeys.first,
                clientKeys.second);
            QCOMPARE(decrypted.value(QStringLiteral("enrolled")).toString(), QStringLiteral("true"));
            QCOMPARE(decrypted.value(QStringLiteral("uuid")).toString(),
                     existing->uuid().toString(QUuid::WithoutBraces));
        }
    }

private:
    QTemporaryDir m_configDir;
    std::unique_ptr<MainWindow> m_window;
};

int main(int argc, char** argv)
{
    Application app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    QLocale::setDefault(QLocale::c());
    TestQaflEnrollTotp test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "TestQaflEnrollTotp.moc"
