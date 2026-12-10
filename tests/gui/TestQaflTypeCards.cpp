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
#include "gui/MainWindow.h"
#include "gui/SquareSvgWidget.h"
#include "gui/qafl/home/QaflNewItem.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/qafl/entry/QaflTypeCards.h"
#include "keys/CompositeKey.h"
#include "keys/PasswordKey.h"

#include <QApplication>
#include <QClipboard>
#include <QDateTime>
#include <QLabel>
#include <QScopeGuard>
#include <QSvgRenderer>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QTextDocument>
#include <QToolButton>
#include <QUuid>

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

    void testPaymentCardPreviewAndLock()
    {
        auto db = makeDatabase();
        auto* card = makeEntry(db->rootGroup(), QStringLiteral("Sapphire Travel Visa"), "card");
        card->attributes()->set(QStringLiteral("Cardholder name"), QStringLiteral("Alex Morgan"), false);
        card->attributes()->set(QStringLiteral("Card number"), QStringLiteral("4111 2222 3333 4242"), true);
        card->attributes()->set(QStringLiteral("Expiry date"), QStringLiteral("08/29"), false);
        card->attributes()->set(QStringLiteral("Security code"), QStringLiteral("987"), true);
        card->attributes()->set(QStringLiteral("PIN"), QStringLiteral("1357"), true);
        card->attributes()->set(QStringLiteral("Billing ZIP"), QStringLiteral("94107"), false);

        auto* cardNoExtra = makeEntry(db->rootGroup(), QStringLiteral("Minimal Card"), "card");
        cardNoExtra->attributes()->set(QStringLiteral("Cardholder name"), QStringLiteral("Sam Lee"), false);
        cardNoExtra->attributes()->set(QStringLiteral("Card number"), QStringLiteral("5200 1111 2222 8899"), true);
        cardNoExtra->attributes()->set(QStringLiteral("Expiry date"), QStringLiteral("11/28"), false);
        cardNoExtra->attributes()->set(QStringLiteral("Security code"), QStringLiteral("321"), true);
        cardNoExtra->attributes()->set(QStringLiteral("PIN"), QString(), true);

        DatabaseWidget widget(db);
        widget.resize(1100, 720);
        widget.show();
        QCoreApplication::processEvents();

        auto* preview = widget.findChild<EntryPreviewWidget*>();
        QVERIFY(preview);
        preview->setEntry(card);
        QCoreApplication::processEvents();

        // Empty Login rows are hidden on Payment Card; the field card itself
        // stays for the unhandled Billing ZIP custom field row.
        auto* fieldsCard = preview->findChild<QWidget*>(QStringLiteral("qaflFieldsCard"));
        auto* userRow = preview->findChild<QWidget*>(QStringLiteral("qaflUsernameRow"));
        auto* passRow = preview->findChild<QWidget*>(QStringLiteral("qaflPasswordRow"));
        QVERIFY(fieldsCard);
        QVERIFY(userRow);
        QVERIFY(passRow);
        QVERIFY(userRow->isHidden());
        QVERIFY(passRow->isHidden());
        QVERIFY(!fieldsCard->isHidden());
        QCOMPARE(preview->findChildren<QWidget*>(QStringLiteral("qaflCustomFieldRow")).size(), 1);

        auto* host = preview->findChild<TypeCards::VisualHost*>(QStringLiteral("qaflTypeCardsHost"));
        QVERIFY(host);
        QVERIFY(!host->isHidden());
        QCOMPARE(host->currentTypeId(), QStringLiteral("card"));

        // Card number & CVV & PIN are masked by default
        auto* numValue = host->findChild<QLabel*>(QStringLiteral("qaflCardNumberValue"));
        auto* numToggle = host->findChild<QToolButton*>(QStringLiteral("qaflCardNumberToggle"));
        auto* numCopy = host->findChild<QToolButton*>(QStringLiteral("qaflCardNumberCopy"));
        auto* cvvValue = host->findChild<QLabel*>(QStringLiteral("qaflCardCvvValue"));
        auto* cvvToggle = host->findChild<QToolButton*>(QStringLiteral("qaflCardCvvToggle"));
        auto* pinRow = host->findChild<QWidget*>(QStringLiteral("qaflCardPinRow"));
        auto* pinValue = host->findChild<QLabel*>(QStringLiteral("qaflCardPinValue"));
        QVERIFY(numValue && numToggle && numCopy && cvvValue && cvvToggle && pinRow && pinValue);
        QVERIFY(!pinRow->isHidden());

        QCOMPARE(numValue->text(), QStringLiteral("\u2022\u2022\u2022\u2022 \u2022\u2022\u2022\u2022 \u2022\u2022\u2022\u2022 4242"));
        QVERIFY(!numValue->text().contains(QStringLiteral("4111")));
        QCOMPARE(cvvValue->text(), QStringLiteral("\u2022\u2022\u2022"));
        QVERIFY(!cvvValue->text().contains(QStringLiteral("987")));
        QCOMPARE(pinValue->text(), QStringLiteral("\u2022\u2022\u2022\u2022"));
        QVERIFY(!pinValue->text().contains(QStringLiteral("1357")));

        // Reveal card number & CVV cleanly
        numToggle->click();
        QCOMPARE(numValue->text(), QStringLiteral("4111 2222 3333 4242"));
        cvvToggle->click();
        QCOMPARE(cvvValue->text(), QStringLiteral("987"));
        if (const auto shotDir = qEnvironmentVariable("QAFL_SHOT_DIR"); !shotDir.isEmpty()) {
            QCoreApplication::processEvents();
            QVERIFY(widget.grab().save(QDir(shotDir).filePath(QStringLiteral("card-payment-light.png"))));
        }

        // 1-click Copy goes through Clipboard::instance()->setText(...)
        numCopy->click();
        QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("4111222233334242"));

        // Deduplication: extra attribute "Billing ZIP" stays visible as a field-card
        // row (the Advanced attributes block is no longer a panel section), and
        // handled card attributes are hidden in the upstream table.
        auto* attrBlock = preview->findChild<QWidget*>(QStringLiteral("qaflAttributesBlock"));
        auto* attrTable = preview->findChild<QTableWidget*>(QStringLiteral("entryAttributesTable"));
        QVERIFY(attrBlock && attrTable);
        QVERIFY(!attrBlock->isVisible());
        const auto customRows = preview->findChildren<QWidget*>(QStringLiteral("qaflCustomFieldRow"));
        QCOMPARE(customRows.size(), 1);
        QCOMPARE(customRows.first()->accessibleName(), QStringLiteral("Billing ZIP"));
        // The upstream table stays unpopulated while its (now off-panel) host is hidden;
        // the field-card row above carries the one unhandled attribute.

        // Switching to a card with no extra attributes hides the custom row and empty PIN row
        preview->setEntry(cardNoExtra);
        QCoreApplication::processEvents();
        QVERIFY(attrBlock->isHidden());
        QVERIFY(pinRow->isHidden());
        QVERIFY(!numToggle->isChecked());
        QVERIFY(!cvvToggle->isChecked());
        QVERIFY(!numValue->text().contains(QStringLiteral("5200")));

        // Reveal then simulate vault lock (preview->clear()) -> all secrets cleared immediately
        numToggle->click();
        cvvToggle->click();
        QVERIFY(numValue->text().contains(QStringLiteral("5200")));
        preview->clear();
        QCoreApplication::processEvents();
        QVERIFY(numValue->text().isEmpty());
        QVERIFY(cvvValue->text().isEmpty());
        QVERIFY(!numToggle->isChecked());
        QVERIFY(!cvvToggle->isChecked());
    }

    void testWifiCardQrAndLock()
    {
        auto db = makeDatabase();
        auto* wifi = makeEntry(db->rootGroup(), QStringLiteral("Studio Guest"), "wifi");
        wifi->attributes()->set(QStringLiteral("Network name"), QStringLiteral("Home;Net:5G"), false);
        wifi->attributes()->set(QStringLiteral("Security type"), QStringLiteral("WPA3"), false);
        wifi->setPassword(QStringLiteral("Pass\\w;ord\"9!"));

        DatabaseWidget widget(db);
        widget.resize(1100, 720);
        widget.show();
        QCoreApplication::processEvents();

        auto* preview = widget.findChild<EntryPreviewWidget*>();
        QVERIFY(preview);
        preview->setEntry(wifi);
        QCoreApplication::processEvents();

        // Built-in login fields card hidden (username empty, password handled by VisualHost)
        auto* fieldsCard = preview->findChild<QWidget*>(QStringLiteral("qaflFieldsCard"));
        auto* attrBlock = preview->findChild<QWidget*>(QStringLiteral("qaflAttributesBlock"));
        QVERIFY(fieldsCard && fieldsCard->isHidden());
        QVERIFY(attrBlock && attrBlock->isHidden());

        auto* host = preview->findChild<TypeCards::VisualHost*>(QStringLiteral("qaflTypeCardsHost"));
        QVERIFY(host && !host->isHidden());
        QCOMPARE(host->currentTypeId(), QStringLiteral("wifi"));

        auto* ssidValue = host->findChild<QLabel*>(QStringLiteral("qaflWifiSsidValue"));
        auto* secBadge = host->findChild<QLabel*>(QStringLiteral("qaflWifiSecurityBadge"));
        auto* passValue = host->findChild<QLabel*>(QStringLiteral("qaflWifiPasswordValue"));
        auto* revealBtn = host->findChild<QToolButton*>(QStringLiteral("qaflWifiRevealButton"));
        auto* copyBtn = host->findChild<QToolButton*>(QStringLiteral("qaflWifiCopyButton"));
        auto* qrToggle = host->findChild<QToolButton*>(QStringLiteral("qaflWifiQrToggleButton"));
        auto* qrWidget = host->findChild<QSvgWidget*>(QStringLiteral("qaflWifiQrWidget"));
        QVERIFY(ssidValue && secBadge && passValue && revealBtn && copyBtn && qrToggle && qrWidget);

        QCOMPARE(ssidValue->text(), QStringLiteral("Home;Net:5G"));
        QCOMPARE(secBadge->text(), QStringLiteral("WPA3"));

        // Passphrase masked and QR unloaded/hidden by default
        QVERIFY(!passValue->text().contains(QStringLiteral("Pass")));
        QVERIFY(!host->isWifiQrVisible());
        QVERIFY(!host->hasLoadedWifiQr());
        QVERIFY(!qrWidget->renderer()->isValid());

        // User clicks "Show QR code" -> generates non-empty offline SVG
        qrToggle->click();
        QCoreApplication::processEvents();
        QVERIFY(host->isWifiQrVisible());
        QVERIFY(host->hasLoadedWifiQr());
        QVERIFY(qrWidget->renderer()->isValid());

        // Reveal passphrase & copy via Clipboard
        revealBtn->click();
        QCOMPARE(passValue->textFormat(), Qt::RichText);
        QTextDocument doc;
        doc.setHtml(passValue->text());
        QCOMPARE(doc.toPlainText(), QStringLiteral("Pass\\w;ord\"9!"));
        if (const auto shotDir = qEnvironmentVariable("QAFL_SHOT_DIR"); !shotDir.isEmpty()) {
            QCoreApplication::processEvents();
            QVERIFY(widget.grab().save(QDir(shotDir).filePath(QStringLiteral("card-wifi-qr-light.png"))));
        }
        copyBtn->click();
        QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("Pass\\w;ord\"9!"));

        // Lock clears SVG and secrets immediately
        preview->clear();
        QCoreApplication::processEvents();
        QVERIFY(!host->isWifiQrVisible());
        QVERIFY(!host->hasLoadedWifiQr());
        QVERIFY(!qrWidget->renderer()->isValid());
        QVERIFY(passValue->text().isEmpty());
        QVERIFY(!qrToggle->isChecked());
        QVERIFY(!revealBtn->isChecked());
    }

    void testApiKeyCardEnvSnippetAndLock()
    {
        auto db = makeDatabase();
        auto* api = makeEntry(db->rootGroup(), QStringLiteral("Qafl Staging Token"), "api-key");
        api->attributes()->set(QStringLiteral("Key ID"), QStringLiteral("kid_live_42"), false);
        api->setPassword(QStringLiteral("sk_secret_987654"));
        auto timeInfo = api->timeInfo();
        timeInfo.setExpires(true);
        timeInfo.setExpiryTime(QDateTime::currentDateTimeUtc().addDays(14));
        api->setTimeInfo(timeInfo);

        DatabaseWidget widget(db);
        widget.resize(1100, 720);
        widget.show();
        QCoreApplication::processEvents();

        auto* preview = widget.findChild<EntryPreviewWidget*>();
        QVERIFY(preview);
        preview->setEntry(api);
        QCoreApplication::processEvents();

        auto* fieldsCard = preview->findChild<QWidget*>(QStringLiteral("qaflFieldsCard"));
        auto* attrBlock = preview->findChild<QWidget*>(QStringLiteral("qaflAttributesBlock"));
        QVERIFY(fieldsCard && fieldsCard->isHidden());
        QVERIFY(attrBlock && attrBlock->isHidden());

        auto* host = preview->findChild<TypeCards::VisualHost*>(QStringLiteral("qaflTypeCardsHost"));
        QVERIFY(host && !host->isHidden());
        QCOMPARE(host->currentTypeId(), QStringLiteral("api-key"));

        auto* keyIdValue = host->findChild<QLabel*>(QStringLiteral("qaflApiKeyIdValue"));
        auto* expiryBadge = host->findChild<QLabel*>(QStringLiteral("qaflApiExpiryBadge"));
        auto* secretValue = host->findChild<QLabel*>(QStringLiteral("qaflApiSecretValue"));
        auto* envPreview = host->findChild<QLabel*>(QStringLiteral("qaflApiEnvPreview"));
        auto* envCopy = host->findChild<QToolButton*>(QStringLiteral("qaflApiEnvCopy"));
        QVERIFY(keyIdValue && expiryBadge && secretValue && envPreview && envCopy);

        QCOMPARE(keyIdValue->text(), QStringLiteral("kid_live_42"));
        QVERIFY(!expiryBadge->isHidden());
        QVERIFY(!secretValue->text().contains(QStringLiteral("sk_secret_987654")));

        // .env preview NEVER exposes the raw secret
        QCOMPARE(envPreview->text(), QStringLiteral("QAFL_STAGING_TOKEN=\"\u2022\u2022\u2022\u2022\u2022\u2022\u2022\u2022\""));
        QVERIFY(!envPreview->text().contains(QStringLiteral("sk_secret_987654")));

        // Clicking Copy .env copies the real assignment via Clipboard::instance()->setText(...)
        envCopy->click();
        QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("QAFL_STAGING_TOKEN=\"sk_secret_987654\""));

        // Lock clears all secrets
        preview->clear();
        QCoreApplication::processEvents();
        QVERIFY(secretValue->text().isEmpty());
        QVERIFY(envPreview->text().isEmpty());
    }

    void testSecureNoteAndTemplates()
    {
        auto db = makeDatabase();
        auto* note = makeEntry(db->rootGroup(), QStringLiteral("Recovery Codes"), "secure-note");
        note->setNotes(QStringLiteral("Keep offline in a safe place."));

        auto* bank = makeEntry(db->rootGroup(), QStringLiteral("Checking Account"), "bank-account");
        bank->attributes()->set(QStringLiteral("Account holder"), QStringLiteral("Alex Morgan"), false);
        bank->attributes()->set(QStringLiteral("Account number"), QStringLiteral("00192837465"), true);
        bank->attributes()->set(QStringLiteral("IBAN"), QStringLiteral("DE89370400440532013000"), false);

        auto* login = makeEntry(db->rootGroup(), QStringLiteral("Example Login"));
        login->setUsername(QStringLiteral("alex@example.com"));
        login->setPassword(QStringLiteral("StrongPass!99"));

        DatabaseWidget widget(db);
        widget.resize(1100, 720);
        widget.show();
        QCoreApplication::processEvents();

        auto* preview = widget.findChild<EntryPreviewWidget*>();
        QVERIFY(preview);

        auto* fieldsCard = preview->findChild<QWidget*>(QStringLiteral("qaflFieldsCard"));
        auto* notesBlock = preview->findChild<QWidget*>(QStringLiteral("qaflNotesBlock"));
        auto* attrBlock = preview->findChild<QWidget*>(QStringLiteral("qaflAttributesBlock"));
        auto* host = preview->findChild<TypeCards::VisualHost*>(QStringLiteral("qaflTypeCardsHost"));
        QVERIFY(fieldsCard && notesBlock && attrBlock && host);

        // Secure Note hides empty Login fields completely and shows Notes
        preview->setEntry(note);
        QCoreApplication::processEvents();
        QVERIFY(fieldsCard->isHidden());
        QVERIFY(host->isHidden());
        QVERIFY(!notesBlock->isHidden());

        // Bank Account renders clean template rows without showing empty Login chrome or duplicate attributes
        preview->setEntry(bank);
        QCoreApplication::processEvents();
        QVERIFY(fieldsCard->isHidden());
        QVERIFY(!host->isHidden());
        QCOMPARE(host->currentTypeId(), QStringLiteral("bank-account"));
        QVERIFY(attrBlock->isHidden());
        for (const auto* label : host->findChildren<QLabel*>()) {
            QVERIFY(!label->text().contains(QStringLiteral("00192837465")));
        }

        // Standard Login keeps Login fields visible and hides VisualHost
        preview->setEntry(login);
        QCoreApplication::processEvents();
        QVERIFY(host->isHidden());
        QVERIFY(!fieldsCard->isHidden());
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
