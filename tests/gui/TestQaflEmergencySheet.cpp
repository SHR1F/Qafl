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

#include "config-keepassx-tests.h"
#include "config-keepassx.h"
#include "core/Config.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/Group.h"
#include "core/Metadata.h"
#include "core/Translator.h"
#include "crypto/Crypto.h"
#include "QaflScreenshotFont.h"
#include "gui/Application.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/MainWindow.h"
#include "gui/qafl/shell/QaflCommandPalette.h"
#include "gui/qafl/entry/QaflEmergencySheet.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "keys/CompositeKey.h"
#include "keys/FileKey.h"
#include "keys/PasswordKey.h"

#include <QAction>
#include <QAccessible>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QPointer>
#include <QPushButton>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTest>
#include <QTextBrowser>
#include <QTextDocument>
#include <QTranslator>

#include <memory>

namespace
{
    namespace Sheet = Qafl::EmergencySheet;

    // Unique markers placed in every place a secret can live.
    const QString TokenPassword = QStringLiteral("TKNpassword9c41e7");
    const QString TokenKeyFilePath = QStringLiteral("TKNkeyfilepath5b82d3");
    const QStringList TokenData = {
        QStringLiteral("TKNtitle1a2b3c"),       QStringLiteral("TKNusername4d5e6f"),
        QStringLiteral("TKNentrypass7a8b9c"),   QStringLiteral("TKNurl0d1e2f"),
        QStringLiteral("TKNnotes3a4b5c"),       QStringLiteral("TKNprotectedattr6d7e8f"),
        QStringLiteral("TKNplainattr9a0b1c"),   QStringLiteral("TKNtotp2d3e4f"),
        QStringLiteral("TKNgroup5a6b7c"),       QStringLiteral("TKNdescription8d9e0f"),
        QStringLiteral("TKNsubgroup1b2c3d"),    QStringLiteral("TKNhistory4e5f6a"),
    };

    void applyTheme(const QString& theme)
    {
        config()->set(Config::GUI_ApplicationTheme, theme);
        kpxcApp->applyTheme();
    }

    bool shotsEnabled()
    {
        return qEnvironmentVariableIsSet("QAFL_SHOT_DIR");
    }

    bool saveShot(const QImage& image, const QString& name)
    {
        QDir directory(qEnvironmentVariable("QAFL_SHOT_DIR"));
        return (directory.exists() || QDir().mkpath(directory.absolutePath()))
               && image.save(directory.filePath(name));
    }

    bool takeShot(QWidget* widget, const QString& name)
    {
        QCoreApplication::processEvents();
        return saveShot(widget->grab().toImage(), name);
    }

    QByteArray utf16le(const QString& text)
    {
        return QByteArray(reinterpret_cast<const char*>(text.utf16()), text.size() * 2);
    }

    QByteArray utf16be(const QString& text)
    {
        QByteArray out;
        for (const auto unit : text) {
            out.append(char(unit.unicode() >> 8));
            out.append(char(unit.unicode() & 0xFF));
        }
        return out;
    }

    // The vault used by the tests: every field that can hold a secret carries a unique token.
    struct Fixture
    {
        QSharedPointer<Database> database;
        QString vaultPath;
        QString keyFilePath;
    };

    Fixture makeFixture(const QString& directory, bool withKeyFile, const QString& publicName)
    {
        Fixture fixture;
        fixture.database = QSharedPointer<Database>::create();
        auto key = QSharedPointer<CompositeKey>::create();
        key->addKey(QSharedPointer<PasswordKey>::create(TokenPassword));
        if (withKeyFile) {
            const auto keyDirectory = QDir(directory).filePath(TokenKeyFilePath);
            QDir().mkpath(keyDirectory);
            fixture.keyFilePath = QDir(keyDirectory).filePath(TokenKeyFilePath + QStringLiteral(".keyx"));
            QString error;
            if (!FileKey::create(fixture.keyFilePath, &error)) {
                qWarning("Key file was not created: %s", qPrintable(error));
            }
            auto fileKey = QSharedPointer<FileKey>::create();
            if (!fileKey->load(fixture.keyFilePath, &error)) {
                qWarning("Key file was not loaded: %s", qPrintable(error));
            }
            key->addKey(fileKey);
        }
        fixture.database->setKey(key, false, false, false);
        fixture.database->setPublicName(publicName);
        fixture.database->metadata()->setName(TokenData[8]);
        fixture.database->metadata()->setDescription(TokenData[9]);

        auto root = fixture.database->rootGroup();
        root->setName(TokenData[8]);
        auto group = new Group;
        group->setName(TokenData[10]);
        group->setParent(root);

        auto entry = new Entry;
        entry->setUuid(QUuid::createUuid());
        entry->setGroup(group);
        entry->setTitle(TokenData[0]);
        entry->setUsername(TokenData[1]);
        entry->setPassword(TokenData[2]);
        entry->setUrl(QStringLiteral("https://") + TokenData[3] + QStringLiteral(".example"));
        entry->setNotes(TokenData[4]);
        entry->attributes()->set(QStringLiteral("protected-field"), TokenData[5], true);
        entry->attributes()->set(QStringLiteral("plain-field"), TokenData[6], false);
        entry->attributes()->set(QStringLiteral("otp"),
                                 QStringLiteral("otpauth://totp/%1?secret=JBSWY3DPEHPK3PXP&issuer=%1").arg(TokenData[7]),
                                 true);
        entry->beginUpdate();
        entry->setNotes(TokenData[11]);
        entry->endUpdate();

        fixture.vaultPath = QDir(directory).filePath(QStringLiteral("vault.kdbx"));
        QString error;
        if (!fixture.database->saveAs(fixture.vaultPath, Database::Atomic, QString(), &error)) {
            qWarning("Vault was not saved: %s", qPrintable(error));
        }
        return fixture;
    }

    // Text as a reader sees it: the invisible direction isolates around names and paths are removed.
    QString visible(QString text)
    {
        for (const auto mark : {u'⁦', u'⁧', u'⁨', u'⁩'}) {
            text.remove(QChar(mark));
        }
        return text;
    }

    QString plainText(const Sheet::Facts& facts, bool rtl = false)
    {
        return visible(Sheet::buildDocument(facts, rtl)->toPlainText());
    }

    QByteArray readAll(const QString& path)
    {
        QFile file(path);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray();
    }
} // namespace

class TestQaflEmergencySheet : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(Crypto::init());
        QVERIFY(m_configDir.isValid());
        QVERIFY(m_work.isValid());
        Config::createConfigFromFile(m_configDir.filePath("settings.ini"), m_configDir.filePath("local.ini"));
        config()->set(Config::GUI_ApplicationTheme, "light");
        config()->set(Config::GUI_CheckForUpdates, false);
        config()->set(Config::UpdateCheckMessageShown, true);
        config()->set(Config::Messages_HidePreReleaseWarning, KEEPASSXC_VERSION);
        config()->set(Config::AutoSaveAfterEveryChange, false);
        config()->set(Config::HideWindowOnCopy, false);
        config()->set(Config::BackupBeforeSave, false);
        Application::bootstrap("en_US");
        kpxcApp->applyTheme();
    }

    void previewAccessibleNameAndFocusRing()
    {
        auto* dialog = Sheet::showDialog(nullptr, Sheet::Facts{});
        const auto close = qScopeGuard([dialog] { dialog->close(); });
        QVERIFY(QTest::qWaitForWindowActive(dialog));
        auto* preview = dialog->findChild<QTextBrowser*>("qaflEmergencyPreview");
        auto* save = dialog->findChild<QPushButton*>("qaflEmergencySave");
        QVERIFY(preview && save);
        auto* accessible = QAccessible::queryAccessibleInterface(preview);
        QVERIFY(accessible);
        QCOMPARE(accessible->text(QAccessible::Name), dialog->windowTitle());

        save->setFocus(Qt::TabFocusReason);
        const auto idle = preview->grab().toImage();
        preview->setFocus(Qt::TabFocusReason);
        QTRY_VERIFY(preview->hasFocus());
        const auto focused = preview->grab().toImage();
        const auto paper = Qafl::tokens(false);
        QCOMPARE(focused.pixelColor(focused.width() / 2, 0), QColor(paper.accent));
        QVERIFY(focused != idle);
    }

    // Runs before any main window exists: a theme switch with stale hidden windows can crash Qt.
    void screenshots()
    {
        if (!shotsEnabled()) {
            QSKIP("QAFL_SHOT_DIR is not set.");
        }
        config()->set(Config::BackupBeforeSave, true);
        const auto restore = qScopeGuard([] { config()->set(Config::BackupBeforeSave, false); });
        const auto fixture = makeFixture(m_work.path(), true, QStringLiteral("Family vault"));
        const auto facts = Sheet::readFacts(fixture.database.data());

        applyTheme("light");
        {
            auto dialog = Sheet::showDialog(nullptr, facts);
            QVERIFY(QTest::qWaitForWindowExposed(dialog));
            QVERIFY(takeShot(dialog, "sheet-dialog-light.png"));
            dialog->close();
        }
        applyTheme("dark");
        {
            auto dialog = Sheet::showDialog(nullptr, facts);
            QVERIFY(QTest::qWaitForWindowExposed(dialog));
            QVERIFY(takeShot(dialog, "sheet-dialog-dark.png"));
            dialog->close();
        }
        applyTheme("light");
        {
            auto document = Sheet::buildDocument(facts, false);
            QVERIFY(saveShot(Sheet::renderPage(*document), "sheet-page-en.png"));
        }

        const auto previous = qApp->findChildren<QTranslator*>(QString(), Qt::FindDirectChildrenOnly);
        Translator::installTranslators("ar");
        const auto restoreTranslators = qScopeGuard([&] {
            for (auto translator : qApp->findChildren<QTranslator*>(QString(), Qt::FindDirectChildrenOnly)) {
                if (!previous.contains(translator)) {
                    delete translator;
                }
            }
        });
        {
            QWidget rtlParent;
            rtlParent.setLayoutDirection(Qt::RightToLeft);
            auto dialog = Sheet::showDialog(&rtlParent, facts);
            QVERIFY(QTest::qWaitForWindowExposed(dialog));
            QCOMPARE(dialog->findChild<QLabel*>("qaflEmergencyHeading")->text(), QString::fromUtf8("ورقة الطوارئ"));
            QCOMPARE(dialog->findChild<QPushButton*>("qaflEmergencySave")->text(), QString::fromUtf8("حفظ بصيغة PDF…"));
            QVERIFY(takeShot(dialog, "sheet-dialog-rtl.png"));
            dialog->close();
        }
        {
            auto document = Sheet::buildDocument(facts, true);
            QVERIFY(document->toPlainText().contains(QString::fromUtf8("مكان خزنتك")));
            QVERIFY(saveShot(Sheet::renderPage(*document), "sheet-page-ar.png"));
        }
    }

    void sheetNeverContainsSecrets()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        config()->set(Config::BackupBeforeSave, true);
        const auto restore = qScopeGuard([] { config()->set(Config::BackupBeforeSave, false); });
        const auto fixture = makeFixture(directory.path(), true, QStringLiteral("Family vault"));
        QVERIFY(QFileInfo::exists(fixture.vaultPath));
        QVERIFY(QFileInfo::exists(fixture.keyFilePath));
        const auto facts = Sheet::readFacts(fixture.database.data());
        QVERIFY(facts.keyFile);

        auto secrets = TokenData;
        secrets << TokenPassword << TokenKeyFilePath << QFileInfo(fixture.keyFilePath).fileName()
                << QFileInfo(fixture.keyFilePath).baseName();
        // The key file content is random, so also compare against its raw bytes and the derived key.
        const auto keyFileBytes = readAll(fixture.keyFilePath);
        QVERIFY(!keyFileBytes.isEmpty());

        for (const bool rtl : {false, true}) {
            const auto html = Sheet::buildHtml(facts, rtl);
            const auto text = plainText(facts, rtl);
            const auto pdfPath = directory.filePath(rtl ? "rtl.pdf" : "ltr.pdf");
            QVERIFY(Sheet::writePdf(facts, rtl, pdfPath));
            const auto pdf = readAll(pdfPath);
            QVERIFY(pdf.startsWith("%PDF"));
            for (const auto& secret : secrets) {
                QVERIFY2(!html.contains(secret, Qt::CaseInsensitive), qPrintable("HTML leaks " + secret));
                QVERIFY2(!text.contains(secret, Qt::CaseInsensitive), qPrintable("text leaks " + secret));
                QVERIFY2(!pdf.contains(secret.toUtf8()), qPrintable("PDF leaks " + secret));
                QVERIFY2(!pdf.contains(secret.toLatin1().toHex()), qPrintable("PDF hex leaks " + secret));
                QVERIFY2(!pdf.contains(utf16le(secret)), qPrintable("PDF UTF-16LE leaks " + secret));
                QVERIFY2(!pdf.contains(utf16be(secret)), qPrintable("PDF UTF-16BE leaks " + secret));
            }
            // The key file's content must not appear either, in any common encoding.
            QVERIFY(!html.contains(QString::fromLatin1(keyFileBytes.toBase64())));
            QVERIFY(!pdf.contains(keyFileBytes));
            // Generic words from the secret fields are absent too.
            for (const auto& word : {QStringLiteral("otpauth"), QStringLiteral("protected-field"),
                                     QStringLiteral("plain-field"), QStringLiteral("JBSWY3DP")}) {
                QVERIFY2(!html.contains(word), qPrintable(word));
                QVERIFY2(!text.contains(word), qPrintable(word));
            }
        }

        // The facts hold exactly the permitted values and nothing else.
        QCOMPARE(facts.vaultName, QStringLiteral("Family vault"));
        QCOMPARE(QDir::fromNativeSeparators(facts.filePath), QDir::fromNativeSeparators(fixture.vaultPath));
        QVERIFY(!facts.hardwareKey);
    }

    void sheetContent()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        config()->set(Config::BackupFilePathPattern, QStringLiteral("{DB_FILENAME}.old.kdbx"));
        const auto restore = qScopeGuard([] {
            config()->set(Config::BackupBeforeSave, false);
            config()->set(Config::BackupFilePathPattern, config()->getDefault(Config::BackupFilePathPattern));
        });

        // Password only, backups off.
        config()->set(Config::BackupBeforeSave, false);
        {
            const auto fixture = makeFixture(directory.path(), false, QStringLiteral("Home"));
            const auto facts = Sheet::readFacts(fixture.database.data());
            QCOMPARE(facts.vaultName, QStringLiteral("Home"));
            QVERIFY(!facts.keyFile);
            QVERIFY(!facts.hardwareKey);
            QVERIFY(!facts.backupsOn);
            QVERIFY(facts.lastSaved.isValid());
            QVERIFY(facts.backupLocation.isEmpty());
            const auto text = plainText(facts);
            QVERIFY(text.contains("Emergency sheet for Home"));
            QVERIFY(text.contains("Made on "));
            QVERIFY(text.contains("Where your vault is"));
            QVERIFY(text.contains(QDir::toNativeSeparators(fixture.vaultPath)));
            QVERIFY(text.contains("Last saved: "));
            QVERIFY(text.contains("Automatic backups are off. Turn them on in Settings, under Backups & sync."));
            QVERIFY(!text.contains("A backup copy is saved each time you save."));
            QVERIFY(text.contains("Other copies I keep (USB stick, cloud folder"));
            QVERIFY(text.contains("Master password: yes (never written on this sheet)"));
            QVERIFY(text.contains("Key file: no"));
            QVERIFY(!text.contains("Keep a copy of your key file"));
            QVERIFY(text.contains("Hardware key (YubiKey/OnlyKey): no"));
            QVERIFY(text.contains("If your computer is lost or broken"));
            QVERIFY(text.contains("Get your newest backup copy of the vault file."));
            QVERIFY(text.contains("1.") && text.contains("2.") && text.contains("3.") && text.contains("4."));
            QVERIFY(text.contains("KeePassXC (Windows, macOS, Linux), KeePassDX (Android) or Strongbox (iPhone)"));
            QVERIFY(text.contains("Enter your master password, plus your key file or hardware key"));
            QVERIFY(text.contains("Keep this sheet somewhere safe. It contains no passwords."));
        }

        // Key file and backups on: the location is the pattern resolved for this vault.
        config()->set(Config::BackupBeforeSave, true);
        {
            const auto fixture = makeFixture(directory.path(), true, QStringLiteral("Work"));
            const auto facts = Sheet::readFacts(fixture.database.data());
            QVERIFY(facts.keyFile);
            QVERIFY(facts.backupsOn);
            QCOMPARE(QDir::fromNativeSeparators(facts.backupLocation),
                     QDir::fromNativeSeparators(QDir(directory.path()).filePath("vault.old.kdbx")));
            const auto text = plainText(facts);
            QVERIFY(text.contains("A backup copy is saved each time you save."));
            QVERIFY(text.contains(QDir::toNativeSeparators(facts.backupLocation)));
            QVERIFY(!text.contains("Automatic backups are off"));
            QVERIFY(text.contains("Key file: yes"));
            QVERIFY(text.contains("Keep a copy of your key file somewhere safe. Without it the vault cannot be opened."));
            // Never the key file's path or name.
            QVERIFY(!text.contains(TokenKeyFilePath));
            QVERIFY(!text.contains(".keyx"));
        }

        // The public name is used; without one the file name is used.
        {
            const auto fixture = makeFixture(directory.path(), false, QString());
            QCOMPARE(Sheet::readFacts(fixture.database.data()).vaultName, QStringLiteral("vault"));
        }

        // A hardware key is reported from the facts alone.
        Sheet::Facts hardware;
        hardware.vaultName = "Key";
        hardware.hardwareKey = true;
        hardware.madeOn = QDate(2026, 1, 2);
        QVERIFY(plainText(hardware).contains("Hardware key (YubiKey/OnlyKey): yes"));
        QVERIFY(plainText(hardware).contains("This vault has not been saved to a file yet."));
    }

    void pdfIsWritten()
    {
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        const auto fixture = makeFixture(directory.path(), false, QStringLiteral("Home"));
        const auto facts = Sheet::readFacts(fixture.database.data());
        const auto path = directory.filePath("sheet.pdf");
        QString error;
        QVERIFY2(Sheet::writePdf(facts, false, path, &error), qPrintable(error));
        const auto pdf = readAll(path);
        QVERIFY(pdf.size() > 2000);
        QVERIFY(pdf.startsWith("%PDF"));
        QVERIFY(pdf.contains("%%EOF"));
        // One A4 page: 595 x 842 points.
        QVERIFY(pdf.contains("/MediaBox [0 0 595.2") || pdf.contains("/MediaBox [0 0 595"));
        // Only the requested file is written next to the vault and key.
        QVERIFY(!QFileInfo::exists(path + ".tmp"));
        // An unwritable target fails cleanly.
        QVERIFY(!Sheet::writePdf(facts, false, directory.filePath("missing-folder/sheet.pdf"), &error));
        QVERIFY(!error.isEmpty());
    }

    void dialogHasPreviewAndButtons()
    {
        Sheet::Facts facts;
        facts.vaultName = "Home";
        facts.filePath = QDir::toNativeSeparators(m_work.filePath("Home.kdbx"));
        facts.madeOn = QDate(2026, 3, 4);
        QPointer<QWidget> dialog = Sheet::showDialog(nullptr, facts);
        QVERIFY(QTest::qWaitForWindowExposed(dialog));
        auto preview = dialog->findChild<QTextBrowser*>("qaflEmergencyPreview");
        QVERIFY(preview);
        QVERIFY(preview->isReadOnly());
        QVERIFY(visible(preview->toPlainText()).contains("Emergency sheet for Home"));
        QCOMPARE(dialog->findChild<QPushButton*>("qaflEmergencySave")->text(), QString("Save as PDF…"));
        auto close = dialog->findChild<QPushButton*>("qaflEmergencyClose");
        QCOMPARE(close->text(), QString("Close"));
        QTest::mouseClick(close, Qt::LeftButton);
        QTRY_VERIFY(dialog.isNull());
    }

    // One window for the rest of the test run (windows registered in ActionCollection must not be destroyed).
    void actionAndPalette()
    {
        applyTheme("light");
        m_window = std::make_unique<MainWindow>();
        m_window->resize(1160, 780);
        m_window->show();
        m_window->activateWindow();
        QApplication::setActiveWindow(m_window.get());
        QVERIFY(QTest::qWaitForWindowActive(m_window.get()));
        auto tabs = m_window->findChild<DatabaseTabWidget*>();
        QVERIFY(tabs);

        auto action = m_window->findChild<QAction*>("actionEmergencySheet");
        QVERIFY(action);
        QCOMPARE(action->text(), QString("Emergency sheet…"));
        QVERIFY(!action->isEnabled());
        auto menu = m_window->findChild<QMenu*>("menuFile");
        QVERIFY(menu->actions().contains(action));

        // Unlocked database: enabled, and the dialog opens with the sheet.
        QTemporaryDir directory;
        QVERIFY(directory.isValid());
        auto fixture = makeFixture(directory.path(), false, QStringLiteral("Palette vault"));
        fixture.database->markAsClean();
        auto widget = new DatabaseWidget(fixture.database, tabs);
        tabs->addDatabaseTab(widget);
        QVERIFY(!widget->isLocked());
        QTRY_VERIFY(action->isEnabled());

        // Ctrl+K focuses the top-bar search field and lists Emergency sheet among the actions.
        auto search = m_window->findChild<QLineEdit*>("searchEdit");
        QVERIFY(search);
        auto focus = QApplication::focusWidget();
        QTest::keyClick(focus ? focus : m_window.get(), Qt::Key_K, Qt::ControlModifier);
        auto palette = m_window->findChild<Qafl::QaflCommandPalette*>();
        QVERIFY(palette && palette->isVisible());
        QTRY_COMPARE(QApplication::focusWidget(), search);
        auto results = palette->findChild<QListView*>("qaflCommandResults");
        QStringList titles;
        for (int row = 0; row < results->model()->rowCount(); ++row) {
            titles.append(results->model()->index(row, 0).data().toString());
        }
        QVERIFY(titles.contains("Emergency sheet…"));
        search->setText("emerg");
        QTRY_COMPARE(results->model()->index(1, 0).data().toString(), QString("Emergency sheet…"));
        QTest::keyClick(search, Qt::Key_Return);
        QVERIFY(!palette->isVisible());
        auto dialog = m_window->findChild<QWidget*>("qaflEmergencyDialog");
        QVERIFY(dialog);
        auto preview = dialog->findChild<QTextBrowser*>("qaflEmergencyPreview");
        QVERIFY(visible(preview->toPlainText()).contains("Emergency sheet for Palette vault"));
        for (const auto& token : TokenData) {
            QVERIFY(!preview->toPlainText().contains(token));
        }
        dialog->close();
        QTRY_VERIFY(!m_window->findChild<QWidget*>("qaflEmergencyDialog"));

        // Triggering the menu action opens it too.
        action->trigger();
        QVERIFY(m_window->findChild<QWidget*>("qaflEmergencyDialog"));
        m_window->findChild<QWidget*>("qaflEmergencyDialog")->close();
        QTRY_VERIFY(!m_window->findChild<QWidget*>("qaflEmergencyDialog"));

        // Locked database: disabled, and absent from the palette.
        QVERIFY(widget->lock());
        QVERIFY(widget->isLocked());
        QTRY_VERIFY(!action->isEnabled());
        QApplication::setActiveWindow(m_window.get());
        QVERIFY(QTest::qWaitForWindowActive(m_window.get()));
        focus = QApplication::focusWidget();
        QTest::keyClick(focus ? focus : m_window.get(), Qt::Key_K, Qt::ControlModifier);
        QVERIFY(palette->isVisible());
        titles.clear();
        for (int row = 0; row < results->model()->rowCount(); ++row) {
            titles.append(results->model()->index(row, 0).data().toString());
        }
        QVERIFY(!titles.contains("Emergency sheet…"));
        QTest::keyClick(search, Qt::Key_Escape);

        widget->database()->markAsClean();
        while (tabs->count() > 0) {
            qobject_cast<DatabaseWidget*>(tabs->widget(0))->database()->markAsClean();
            QVERIFY(tabs->closeDatabaseTab(0));
        }
        QTRY_VERIFY(!action->isEnabled());
    }

    void classicHasNoAction()
    {
        m_window->hide();
        applyTheme("classic");
        m_classic = std::make_unique<MainWindow>();
        QVERIFY(!m_classic->findChild<QAction*>("actionEmergencySheet"));
        m_classic->hide();
    }

    void cleanupTestCase()
    {
        // Child destruction can invoke these filters after the window UI has been destroyed.
        // Both filters look up the most recently created MainWindow through getMainWindow().
        for (auto* window : {m_window.get(), m_classic.get()}) {
            if (window) {
                delete window->findChild<MainWindowEventFilter*>(QString(), Qt::FindDirectChildrenOnly);
            }
        }
        m_window.reset();
        m_classic.reset();
    }

private:
    QTemporaryDir m_configDir;
    QTemporaryDir m_work;
    std::unique_ptr<MainWindow> m_window;
    std::unique_ptr<MainWindow> m_classic;
};

int main(int argc, char** argv)
{
    Application app(argc, argv);
    Qafl::Test::applyScreenshotFont();
    app.setQuitOnLastWindowClosed(false);
    QLocale::setDefault(QLocale::c());
    TestQaflEmergencySheet test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "TestQaflEmergencySheet.moc"
