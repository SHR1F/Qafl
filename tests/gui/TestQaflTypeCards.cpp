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

#include "config-keepassx.h"
#include "core/Config.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/EntryAttributes.h"
#include "core/Group.h"
#include "core/TimeInfo.h"
#include "crypto/Crypto.h"
#include "gui/Application.h"
#include "gui/Clipboard.h"
#include "gui/DatabaseWidget.h"
#include "gui/EntryPreviewWidget.h"
#include "gui/entry/EntryView.h"
#include "gui/MainWindow.h"
#include "gui/qafl/home/QaflNewItem.h"
#include "gui/styles/qafl/QaflFieldRow.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflRows.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/qafl/entry/QaflTypeCards.h"
#include "keys/CompositeKey.h"
#include "keys/PasswordKey.h"

#include <QApplication>
#include <QClipboard>
#include <QDateTime>
#include <QDialog>
#include <QLabel>
#include <QPointer>
#include <QScopeGuard>
#include <QSvgRenderer>
#include <QSvgWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QToolButton>
#include <QUuid>

#include <algorithm>
#include <memory>

namespace
{
    namespace TypeCards = Qafl::TypeCards;
    namespace NewItem = Qafl::NewItem;

    QSharedPointer<Database> makeDatabase()
    {
        auto db = QSharedPointer<Database>::create();
        auto key = QSharedPointer<CompositeKey>::create();
        key->addKey(QSharedPointer<PasswordKey>::create("type-cards-test"));
        db->setKey(key, false, false, false);
        db->rootGroup()->setName(QStringLiteral("Vault"));
        return db;
    }

    Entry* makeEntry(Group* group, const QString& title, const char* typeId = nullptr)
    {
        auto* entry = new Entry();
        entry->setUuid(QUuid::createUuid());
        entry->setTitle(title);
        if (typeId) {
            entry->attributes()->set(NewItem::TypeAttribute, QString::fromLatin1(typeId), false);
        }
        entry->setGroup(group);
        return entry;
    }

    QToolButton* eye(Qafl::ValueRow* row)
    {
        for (auto* button : row->findChildren<QToolButton*>()) {
            if (button->objectName().endsWith(QLatin1String("Eye"))) {
                return button;
            }
        }
        return nullptr;
    }

    // An item page in a real vault window.
    struct Page
    {
        explicit Page(const QSharedPointer<Database>& database)
            : widget(database)
        {
            widget.resize(1100, 900);
            widget.show();
            QCoreApplication::processEvents();
            preview = widget.findChild<EntryPreviewWidget*>();
            Q_ASSERT(preview);
        }

        void show(Entry* entry)
        {
            preview->setEntry(entry);
            QCoreApplication::processEvents();
        }

        void lock()
        {
            // The list of a locked vault is empty, so the keyboard coming back to it shows nothing again.
            widget.entryView()->setCurrentIndex({});
            widget.entryView()->clearSelection();
            preview->clear();
            QCoreApplication::processEvents();
        }

        QWidget* part(const char* objectName) const
        {
            auto* found = preview->findChild<QWidget*>(QLatin1String(objectName));
            if (!found) {
                qFatal("no %s", objectName);
            }
            return found;
        }

        // The type's own fields and the extra ones, from top to bottom.
        QList<Qafl::ValueRow*> rows() const
        {
            QList<Qafl::ValueRow*> found;
            for (auto* row : preview->findChildren<Qafl::ValueRow*>()) {
                if (!row->isHidden() && !row->name().isEmpty()) {
                    found.append(row);
                }
            }
            std::sort(found.begin(), found.end(), [](const auto* a, const auto* b) { return a->y() < b->y(); });
            return found;
        }

        QStringList names() const
        {
            QStringList found;
            for (const auto* row : rows()) {
                found.append(row->name());
            }
            return found;
        }

        Qafl::ValueRow* row(const char* name) const
        {
            for (auto* row : rows()) {
                if (row->name() == QLatin1String(name)) {
                    return row;
                }
            }
            return nullptr;
        }

        // Whether any widget of the page still keeps this text.
        bool holds(const QString& text) const
        {
            for (const auto* value : preview->findChildren<Qafl::ValueText*>()) {
                if (value->text().contains(text)) {
                    return true;
                }
            }
            for (const auto* label : preview->findChildren<QLabel*>()) {
                if (label->text().contains(text)) {
                    return true;
                }
            }
            return false;
        }

        DatabaseWidget widget;
        EntryPreviewWidget* preview = nullptr;
    };
} // namespace

class TestQaflTypeCards : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(Crypto::init());
        QVERIFY(m_configDir.isValid());
        Config::createConfigFromFile(m_configDir.filePath("settings.ini"), m_configDir.filePath("local.ini"));
        Qafl::Settings::setFetchSiteLogos(false);
        Config::instance()->set(Config::GUI_ApplicationTheme, "light");
        Config::instance()->set(Config::AutoSaveAfterEveryChange, false);
        Config::instance()->set(Config::GUI_HidePreviewPanel, false);
        Application::bootstrap("en");
        kpxcApp->applyTheme();
        Qafl::Settings::setListStyle(Qafl::Settings::ListStyle::Cards);
        m_window = std::make_unique<MainWindow>();
    }

    void init()
    {
        Qafl::Settings::setListStyle(Qafl::Settings::ListStyle::Cards);
        Clipboard::instance()->clearCopiedText();
    }

    void cleanup()
    {
        Clipboard::instance()->clearCopiedText();
    }

    void testFormattingHelpers()
    {
        // Payment card number formatting (masked vs revealed)
        QCOMPARE(TypeCards::formatCardNumber(QStringLiteral("4111222233334242"), false),
                 QStringLiteral("\u2022\u2022\u2022\u2022 \u2022\u2022\u2022\u2022 \u2022\u2022\u2022\u2022 4242"));
        QCOMPARE(TypeCards::formatCardNumber(QStringLiteral("4111222233334242"), true),
                 QStringLiteral("4111 2222 3333 4242"));
        QCOMPARE(TypeCards::formatCardNumber(QStringLiteral("3782-822463-10005"), true),
                 QStringLiteral("3782 8224 6310 005"));
        QCOMPARE(TypeCards::formatCardNumber(QStringLiteral("4242"), false),
                 QStringLiteral("\u2022\u2022\u2022\u2022"));

        // Network detection: BIN used ONLY when revealed; title hint allowed when masked
        QCOMPARE(TypeCards::detectCardNetwork(QStringLiteral("4111222233334242"), false, QStringLiteral("Personal Card")),
                 QStringLiteral("CARD"));
        QCOMPARE(TypeCards::detectCardNetwork(QStringLiteral("4111222233334242"), false, QStringLiteral("Travel Visa")),
                 QStringLiteral("VISA"));
        QCOMPARE(TypeCards::detectCardNetwork(QStringLiteral("4111222233334242"), true, QStringLiteral("Personal Card")),
                 QStringLiteral("VISA"));
        QCOMPARE(TypeCards::detectCardNetwork(QStringLiteral("5200828282828210"), true),
                 QStringLiteral("MASTERCARD"));
        QCOMPARE(TypeCards::detectCardNetwork(QStringLiteral("378282246310005"), true),
                 QStringLiteral("AMEX"));

        // Wi-Fi QR payload escaping (\, ;, ,, :, ")
        QCOMPARE(TypeCards::escapeWifiField(QStringLiteral("Cafe\\Guest;5G,a:b\"c")),
                 QStringLiteral("Cafe\\\\Guest\\;5G\\,a\\:b\\\"c"));
        QCOMPARE(TypeCards::buildWifiQrPayload(QStringLiteral("Home;5G"), QStringLiteral("p\\a:s,s\"!"), QStringLiteral("WPA3")),
                 QStringLiteral("WIFI:T:WPA;S:Home\\;5G;P:p\\\\a\\:s\\,s\\\"!;;"));
        QCOMPARE(TypeCards::buildWifiQrPayload(QStringLiteral("Guest:Net"), QStringLiteral("Pass;1,2\"3\\4"), QStringLiteral("WPA2")),
                 QStringLiteral("WIFI:T:WPA;S:Guest\\:Net;P:Pass\\;1\\,2\\\"3\\\\4;;"));
        QCOMPARE(TypeCards::buildWifiQrPayload(QStringLiteral("Coffee"), QString(), QStringLiteral("Open")),
                 QStringLiteral("WIFI:T:nopass;S:Coffee;P:;;"));
        QCOMPARE(TypeCards::buildWifiQrPayload(QStringLiteral("Legacy"), QStringLiteral("12345"), QStringLiteral("WEP")),
                 QStringLiteral("WIFI:T:WEP;S:Legacy;P:12345;;"));

        // Local offline QR SVG generation
        const QByteArray svg = TypeCards::generateWifiQrSvg(
            TypeCards::buildWifiQrPayload(QStringLiteral("Studio-WiFi"), QStringLiteral("Secret#42"), QStringLiteral("WPA3")));
        QVERIFY(!svg.isEmpty());
        QVERIFY(svg.contains("<svg"));

        // API Key .env snippet helpers
        QCOMPARE(TypeCards::buildEnvVarName(QStringLiteral("Qafl Staging Token")),
                 QStringLiteral("QAFL_STAGING_TOKEN"));
        QCOMPARE(TypeCards::buildEnvVarName(QStringLiteral("2026 Stripe Key (Prod)")),
                 QStringLiteral("API_KEY_2026_STRIPE_KEY_PROD"));
        const QString maskedEnv = TypeCards::buildEnvSnippet(QStringLiteral("Qafl Staging Token"), QStringLiteral("sk_live_secret"), true);
        QVERIFY(maskedEnv.startsWith(QStringLiteral("QAFL_STAGING_TOKEN=\"")));
        QVERIFY(!maskedEnv.contains(QStringLiteral("sk_live_secret")));
        QCOMPARE(TypeCards::buildEnvSnippet(QStringLiteral("Qafl Staging Token"), QStringLiteral("sk_live_\"secret\""), false),
                 QStringLiteral("QAFL_STAGING_TOKEN=\"sk_live_\\\"secret\\\"\""));

        // Syntax-colored password HTML preserves characters and has no local font overrides
        const QString html = TypeCards::formatSyntaxPasswordHtml(QStringLiteral("Ab9#"));
        QVERIFY(html.contains(QStringLiteral("color:")));
        QVERIFY(!html.contains(QStringLiteral("font-size"), Qt::CaseInsensitive));
        QVERIFY(!html.contains(QStringLiteral("font-weight"), Qt::CaseInsensitive));
    }

    // A card shows its own fields in the order people read them, and nothing of a login.
    void testPaymentCardAndLock()
    {
        auto db = makeDatabase();
        auto* card = makeEntry(db->rootGroup(), QStringLiteral("Sapphire Travel"), "card");
        card->attributes()->set(QStringLiteral("Cardholder name"), QStringLiteral("Alex Morgan"), false);
        card->attributes()->set(QStringLiteral("Card number"), QStringLiteral("4111 2222 3333 4242"), true);
        card->attributes()->set(QStringLiteral("Expiry date"), QStringLiteral("08/29"), false);
        card->attributes()->set(QStringLiteral("Security code"), QStringLiteral("987"), true);
        card->attributes()->set(QStringLiteral("PIN"), QStringLiteral("1357"), true);
        card->attributes()->set(QStringLiteral("Billing ZIP"), QStringLiteral("94107"), false);

        auto* other = makeEntry(db->rootGroup(), QStringLiteral("Minimal Card"), "card");
        other->attributes()->set(QStringLiteral("Cardholder name"), QStringLiteral("Sam Lee"), false);
        other->attributes()->set(QStringLiteral("Card number"), QStringLiteral("5200 1111 2222 8899"), true);
        other->attributes()->set(QStringLiteral("Expiry date"), QStringLiteral("11/28"), false);
        other->attributes()->set(QStringLiteral("Security code"), QStringLiteral("321"), true);
        other->attributes()->set(QStringLiteral("PIN"), QString(), true);

        Page page(db);
        page.show(card);
        QVERIFY(page.part("qaflUsernameRow")->isHidden());
        QVERIFY(page.part("qaflPasswordRow")->isHidden());
        QVERIFY(page.part("qaflOpenSiteButton")->isHidden());
        QCOMPARE(page.names(),
                 QStringList({QStringLiteral("Card number"),
                              QStringLiteral("Expiry date"),
                              QStringLiteral("Security code"),
                              QStringLiteral("Cardholder name"),
                              QStringLiteral("PIN"),
                              QStringLiteral("Billing ZIP")}));
        // The kind and the network stand under the name.
        QCOMPARE(page.preview->findChild<QLabel*>(QStringLiteral("qaflItemKind"))->text(), QStringLiteral("Card · VISA"));

        // Secrets start as dots; a card number keeps its last four digits.
        auto* number = page.row("Card number");
        auto* code = page.row("Security code");
        QCOMPARE(number->shownText(),
                 QStringLiteral("\u2022\u2022\u2022\u2022 \u2022\u2022\u2022\u2022 \u2022\u2022\u2022\u2022 4242"));
        QVERIFY(!code->shownText().contains(QStringLiteral("987")));
        QVERIFY(!page.row("PIN")->shownText().contains(QStringLiteral("1357")));
        QCOMPARE(page.row("Expiry date")->shownText(), QStringLiteral("08/29"));

        eye(number)->click();
        QCOMPARE(number->shownText(), QStringLiteral("4111 2222 3333 4242"));
        QVERIFY(!code->isRevealed());
        eye(code)->click();
        QCOMPARE(code->shownText(), QStringLiteral("987"));

        // The row is the button, and forms want the number without spaces.
        QTest::mouseClick(number, Qt::LeftButton, {}, QPoint(number->width() / 2, number->height() - 6));
        QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("4111222233334242"));

        // Another card starts covered, and has no row for an empty PIN.
        page.show(other);
        QCOMPARE(page.names(),
                 QStringList({QStringLiteral("Card number"),
                              QStringLiteral("Expiry date"),
                              QStringLiteral("Security code"),
                              QStringLiteral("Cardholder name")}));
        number = page.row("Card number");
        QVERIFY(!number->isRevealed());
        QVERIFY(!number->shownText().contains(QStringLiteral("5200")));

        eye(number)->click();
        QVERIFY(number->shownText().contains(QStringLiteral("5200")));
        page.lock();
        QVERIFY(!page.holds(QStringLiteral("5200")));
        QVERIFY(page.names().isEmpty());
    }

    void testWifiAndGuestCode()
    {
        auto db = makeDatabase();
        auto* wifi = makeEntry(db->rootGroup(), QStringLiteral("Studio Guest"), "wifi");
        wifi->attributes()->set(QStringLiteral("Network name"), QStringLiteral("Home;Net:5G"), false);
        wifi->attributes()->set(QStringLiteral("Security type"), QStringLiteral("WPA3"), false);
        wifi->setPassword(QStringLiteral("Pass\\w;ord\"9!"));

        Page page(db);
        page.show(wifi);
        QVERIFY(page.part("qaflUsernameRow")->isHidden());
        QVERIFY(!page.part("qaflPasswordRow")->isHidden());
        QCOMPARE(page.names(), QStringList({QStringLiteral("Network name"), QStringLiteral("Security type")}));
        QCOMPARE(page.row("Network name")->shownText(), QStringLiteral("Home;Net:5G"));

        // The password is a password like any other: covered, and one press away.
        auto* password = page.preview->findChild<Qafl::ValueText*>(QStringLiteral("qaflPasswordValue"));
        QVERIFY(password);
        QVERIFY(password->isMasked());
        QVERIFY(page.preview->findChild<Qafl::FieldRow*>(QStringLiteral("qaflPasswordRow"))->copy());
        QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("Pass\\w;ord\"9!"));

        auto* join = page.preview->findChild<Qafl::ListRow*>(QStringLiteral("qaflWifiRow"));
        QVERIFY(join && !join->isHidden());
        QVERIFY(!page.widget.findChild<QDialog*>(QStringLiteral("qaflWifiCode")));
        join->click();
        QPointer<QDialog> window = page.widget.window()->findChild<QDialog*>(QStringLiteral("qaflWifiCode"));
        QVERIFY(window);
        QVERIFY(window->isVisible());
        auto* picture = window->findChild<QSvgWidget*>(QStringLiteral("qaflWifiCodePicture"));
        QVERIFY(picture && picture->renderer()->isValid());
        QCOMPARE(picture->width(), picture->height());
        // Cameras need dark on light, whatever the app's theme is.
        const auto shot = window->grab().toImage();
        const auto corner = QPointF(picture->mapTo(window.data(), QPoint(1, 1))) * window->devicePixelRatioF();
        QVERIFY(qGray(shot.pixel(corner.toPoint())) > 240);

        // The code holds the password, so it goes when the vault locks.
        emit page.widget.databaseLockRequested();
        QTRY_VERIFY(!window || !window->isVisible());
        page.lock();
        QVERIFY(join->isHidden());
        QVERIFY(!page.holds(QStringLiteral("Pass\\w")));
    }

    void testApiKeyAndEnvLine()
    {
        auto db = makeDatabase();
        auto* api = makeEntry(db->rootGroup(), QStringLiteral("Qafl Staging Token"), "api-key");
        api->attributes()->set(QStringLiteral("Key ID"), QStringLiteral("kid_live_42"), false);
        api->setPassword(QStringLiteral("sk_secret_987654"));
        auto timeInfo = api->timeInfo();
        timeInfo.setExpires(true);
        timeInfo.setExpiryTime(QDateTime::currentDateTimeUtc().addDays(14));
        api->setTimeInfo(timeInfo);

        Page page(db);
        page.show(api);
        QCOMPARE(page.names(), QStringList({QStringLiteral("Key ID"), QStringLiteral("Line for an .env file")}));
        QCOMPARE(page.row("Key ID")->shownText(), QStringLiteral("kid_live_42"));
        QVERIFY(!page.part("qaflExpiryRow")->isHidden());

        // The line never shows the key, and copies the real one.
        auto* line = page.row("Line for an .env file");
        QCOMPARE(line->shownText(),
                 QStringLiteral("QAFL_STAGING_TOKEN=\"\u2022\u2022\u2022\u2022\u2022\u2022\u2022\u2022\""));
        QVERIFY(line->copy());
        QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("QAFL_STAGING_TOKEN=\"sk_secret_987654\""));

        page.lock();
        QVERIFY(!page.holds(QStringLiteral("sk_secret")));
    }

    void testSecureNoteBankAndLogin()
    {
        auto db = makeDatabase();
        auto* note = makeEntry(db->rootGroup(), QStringLiteral("Safe place"), "secure-note");
        note->setNotes(QStringLiteral("Keep offline in a safe place."));

        auto* bank = makeEntry(db->rootGroup(), QStringLiteral("Checking Account"), "bank-account");
        bank->attributes()->set(QStringLiteral("Account holder"), QStringLiteral("Alex Morgan"), false);
        bank->attributes()->set(QStringLiteral("Account number"), QStringLiteral("00192837465"), true);
        bank->attributes()->set(QStringLiteral("IBAN"), QStringLiteral("DE89370400440532013000"), false);

        auto* login = makeEntry(db->rootGroup(), QStringLiteral("Example Login"));
        login->setUsername(QStringLiteral("alex@example.com"));
        login->setPassword(QStringLiteral("StrongPass!99"));

        Page page(db);
        // A note is its text. Nothing asks for a password it never had.
        page.show(note);
        QVERIFY(!page.part("qaflNotesRow")->isHidden());
        QVERIFY(page.part("qaflUsernameRow")->isHidden());
        QVERIFY(page.part("qaflPasswordRow")->isHidden());
        QVERIFY(page.part("qaflNoPasswordRow")->isHidden());
        QVERIFY(page.part("qaflNoTotpRow")->isHidden());
        QVERIFY(page.names().isEmpty());

        page.show(bank);
        QVERIFY(page.part("qaflNotesRow")->isHidden());
        QVERIFY(page.part("qaflPasswordRow")->isHidden());
        QVERIFY(!page.row("Account number")->shownText().contains(QStringLiteral("00192837465")));
        QCOMPARE(page.row("IBAN")->shownText(), QStringLiteral("DE89370400440532013000"));

        page.show(login);
        QVERIFY(!page.part("qaflUsernameRow")->isHidden());
        QVERIFY(!page.part("qaflPasswordRow")->isHidden());
        QVERIFY(page.names().isEmpty());
        QVERIFY(page.part("qaflWifiRow")->isHidden());
    }

    // Every field a new item of any kind starts with has a row once it holds something, and only one.
    void testEveryKindShowsEveryField_data()
    {
        QTest::addColumn<QString>("type");
        for (const char* type :
             {"card", "wifi", "api-key", "identity", "bank-account", "passport", "server", "software-licence"}) {
            QTest::newRow(type) << QString::fromLatin1(type);
        }
    }

    void testEveryKindShowsEveryField()
    {
        QFETCH(QString, type);
        auto db = makeDatabase();
        auto* entry = makeEntry(db->rootGroup(), QStringLiteral("Everything"), type.toLatin1().constData());
        const auto keys = TypeCards::handledCustomAttributes(entry);
        QVERIFY(!keys.isEmpty());
        for (const auto& key : keys) {
            entry->attributes()->set(key, QStringLiteral("value of ") + key, false);
        }
        entry->attributes()->set(QStringLiteral("My own field"), QStringLiteral("mine"), false);

        Page page(db);
        page.show(entry);
        const auto names = page.names();
        for (const auto& key : keys) {
            QCOMPARE(names.count(key), 1);
            auto* row = page.row(key.toLatin1().constData());
            row->setRevealed(true);
            QCOMPARE(row->shownText(), QStringLiteral("value of ") + key);
        }
        QCOMPARE(names.count(QStringLiteral("My own field")), 1);
    }

    void cleanupTestCase()
    {
        m_window.release();
    }

private:
    QTemporaryDir m_configDir;
    std::unique_ptr<MainWindow> m_window;
};

int main(int argc, char* argv[])
{
    Application app(argc, argv);
    app.setApplicationName("KeePassXC");
    app.setQuitOnLastWindowClosed(false);
    TestQaflTypeCards test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "TestQaflTypeCards.moc"
