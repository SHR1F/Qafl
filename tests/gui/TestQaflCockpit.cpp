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
#include "core/Clock.h"
#include "core/Config.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/EntryAttributes.h"
#include "core/Group.h"
#include "core/Metadata.h"
#include "core/Totp.h"
#include "crypto/Crypto.h"
#include "gui/Application.h"
#include "gui/Clipboard.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/EntryPreviewWidget.h"
#include "gui/MainWindow.h"
#include "gui/PasswordGeneratorWidget.h"
#include "gui/entry/EntryView.h"
#include "gui/qafl/shell/QaflCockpit.h"
#include "gui/qafl/shell/QaflIsland.h"
#include "gui/qafl/entry/QaflEdit.h"
#include "gui/styles/qafl/QaflCode.h"
#include "gui/styles/qafl/QaflFieldRow.h"
#include "gui/styles/qafl/QaflNote.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflRows.h"
#include "gui/qafl/safety/QaflChange.h"
#include "gui/qafl/safety/QaflSafetySummary.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "keys/CompositeKey.h"
#include "keys/PasswordKey.h"

#include <QCheckBox>
#include <QClipboard>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QGroupBox>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QScopeGuard>
#include <QSpinBox>
#include <QStatusBar>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QToolButton>

#include <memory>

namespace
{
    QSharedPointer<Database> makeDatabase()
    {
        auto db = QSharedPointer<Database>::create();
        db->rootGroup()->setName(QStringLiteral("Passwords"));
        db->metadata()->setRecycleBinEnabled(true);
        auto key = QSharedPointer<CompositeKey>::create();
        key->addKey(QSharedPointer<PasswordKey>::create(QStringLiteral("cockpit-test")));
        db->setKey(key, false, false, false);
        db->setEmitModified(true);
        return db;
    }

    Entry* addEntry(const QSharedPointer<Database>& db,
                    const QString& title,
                    const QString& password,
                    const QString& url = {},
                    const QString& username = QStringLiteral("sam@example.com"))
    {
        auto* entry = new Entry;
        entry->setUuid(QUuid::createUuid());
        entry->setGroup(db->rootGroup());
        entry->setTitle(title);
        entry->setUsername(username);
        entry->setPassword(password);
        entry->setUrl(url);
        return entry;
    }

    bool imageHasColor(const QImage& image, QRgb targetRgb)
    {
        const QColor target(targetRgb);
        for (int y = 0; y < image.height(); ++y) {
            for (int x = 0; x < image.width(); ++x) {
                const QColor px = image.pixelColor(x, y);
                if (qAbs(px.red() - target.red()) <= 18 && qAbs(px.green() - target.green()) <= 18
                    && qAbs(px.blue() - target.blue()) <= 18) {
                    return true;
                }
            }
        }
        return false;
    }
} // namespace

class TestQaflCockpit : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(Crypto::init());
        QVERIFY(m_configDir.isValid());
        Config::createConfigFromFile(m_configDir.filePath("settings.ini"), m_configDir.filePath("local.ini"));
        config()->set(Config::GUI_ApplicationTheme, "light");
        config()->set(Config::GUI_CheckForUpdates, false);
        config()->set(Config::UpdateCheckMessageShown, true);
        config()->set(Config::Messages_HidePreReleaseWarning, KEEPASSXC_VERSION);
        config()->set(Config::AutoSaveAfterEveryChange, false);
        config()->set(Config::HideWindowOnCopy, false);
        config()->set(Config::BackupBeforeSave, false);
        config()->set(Config::GUI_HidePreviewPanel, false);
        config()->set(Config::Security_HidePasswordPreviewPanel, true);
        config()->set(Config::Security_HideTotpPreviewPanel, true);
        Application::bootstrap("en_US");
        kpxcApp->applyTheme();
        Qafl::Settings::setListStyle(Qafl::Settings::ListStyle::Cards);
        m_window = std::make_unique<MainWindow>();
    }

    void syntaxColoredPasswordHtml()
    {
        QVERIFY(Qafl::Cockpit::formatSyntaxPasswordHtml({}).isEmpty());
        const auto colors = Qafl::current();
        const QString html = Qafl::Cockpit::formatSyntaxPasswordHtml(QStringLiteral("K9#<>&"));
        QVERIFY(html.contains(QStringLiteral("dir=\"ltr\"")));
        QVERIFY(html.contains(QColor(colors.pwLetter).name()));
        QVERIFY(html.contains(QColor(colors.pwDigit).name()));
        QVERIFY(html.contains(QColor(colors.pwSymbol).name()));
        QVERIFY(html.contains(QStringLiteral("&lt;")));
        QVERIFY(html.contains(QStringLiteral("&gt;")));
        QVERIFY(html.contains(QStringLiteral("&amp;")));

        auto db = makeDatabase();
        auto* entry = addEntry(db, QStringLiteral("Mail"), QStringLiteral("Ab7#"));
        DatabaseWidget widget(db);
        widget.resize(1100, 700);
        widget.show();
        auto* preview = widget.findChild<EntryPreviewWidget*>();
        preview->setEntry(entry);

        auto* value = preview->findChild<Qafl::ValueText*>("qaflPasswordValue");
        auto* eye = preview->findChild<QToolButton*>("togglePasswordButton");
        QVERIFY(value && eye);
        QVERIFY(value->isMasked());
        eye->click();
        QVERIFY(!value->isMasked());
        QCOMPARE(value->text(), QStringLiteral("Ab7#"));
        const auto shown = value->grab().toImage();
        QVERIFY(imageHasColor(shown, colors.pwDigit));
        QVERIFY(imageHasColor(shown, colors.pwSymbol));

        preview->clear();
        QVERIFY(value->text().isEmpty());
    }

    void largeTypeModalAndLockWipe()
    {
        auto db = makeDatabase();
        auto* withPw = addEntry(db, QStringLiteral("Router"), QStringLiteral("K9#m"));
        auto* noPw = addEntry(db, QStringLiteral("Note"), {});

        DatabaseWidget widget(db);
        widget.resize(1100, 700);
        widget.show();
        auto* preview = widget.findChild<EntryPreviewWidget*>();
        auto* largeAction = preview->findChild<QAction*>("qaflMoreLargeType");
        QVERIFY(largeAction);
        preview->setEntry(noPw);
        largeAction->trigger();
        QVERIFY(!QApplication::activeModalWidget());

        preview->setEntry(withPw);
        largeAction->trigger();
        QPointer<QDialog> dialog = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        QVERIFY(dialog && dialog->objectName() == QStringLiteral("qaflLargeTypeDialog"));
        const auto tiles = dialog->findChildren<QWidget*>("qaflLargeTypeTile");
        QCOMPARE(tiles.size(), 4);
        const auto indices = dialog->findChildren<QLabel*>("qaflLargeTypeIndex");
        const auto chars = dialog->findChildren<QLabel*>("qaflLargeTypeChar");
        QCOMPARE(indices.size(), 4);
        QCOMPARE(chars.size(), 4);
        QCOMPARE(indices.at(0)->text(), QStringLiteral("1"));
        QCOMPARE(chars.at(0)->text(), QStringLiteral("K"));
        QCOMPARE(indices.at(1)->text(), QStringLiteral("2"));
        QCOMPARE(chars.at(1)->text(), QStringLiteral("9"));
        QCOMPARE(indices.at(2)->text(), QStringLiteral("3"));
        QCOMPARE(chars.at(2)->text(), QStringLiteral("#"));

        emit widget.databaseLockRequested();
        QCoreApplication::processEvents();
        if (dialog) {
            QVERIFY(!dialog->isVisible());
            for (auto* c : dialog->findChildren<QLabel*>("qaflLargeTypeChar")) {
                QVERIFY(c->text().isEmpty());
            }
        }
    }

    // A copied password counts down beside the logo, in one place, and goes when asked or when the vault locks.
    void clipboardCountdownAndClear()
    {
        using Island = Qafl::Shell::Island;
        const auto oldClear = config()->get(Config::Security_ClearClipboard);
        const auto oldTimeout = config()->get(Config::Security_ClearClipboardTimeout);
        const auto restore = qScopeGuard([&] {
            clipboard()->clearCopiedText();
            config()->set(Config::Security_ClearClipboard, oldClear);
            config()->set(Config::Security_ClearClipboardTimeout, oldTimeout);
        });
        config()->set(Config::Security_ClearClipboard, true);
        config()->set(Config::Security_ClearClipboardTimeout, 15);

        auto db = makeDatabase();
        auto* entry = addEntry(db, QStringLiteral("Bank"), QStringLiteral("Zq7!vR2#mK9$"));
        auto* tabs = m_window->findChild<DatabaseTabWidget*>();
        auto widget = std::make_unique<DatabaseWidget>(db);
        tabs->addDatabaseTab(widget.get());
        const auto removeTab = qScopeGuard([&] {
            tabs->removeTab(tabs->indexOf(widget.get()));
            m_window->hide();
        });
        m_window->resize(1200, 800);
        m_window->show();
        widget->entryView()->setCurrentEntry(entry);
        QCoreApplication::processEvents();
        auto* preview = widget->findChild<EntryPreviewWidget*>();
        auto* row = preview->findChild<Qafl::FieldRow*>("qaflPasswordRow");
        auto* island = m_window->findChild<Island*>("qaflIsland");
        QVERIFY(row && island);

        QVERIFY(row->copy());
        QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("Zq7!vR2#mK9$"));
        QTRY_COMPARE(island->kind(), Island::Kind::Copied);
        QCOMPARE(island->actionText(), QStringLiteral("Clear"));
        // Upstream's bar in the status line would say the same thing a second time.
        for (auto* bar : m_window->statusBar()->findChildren<QProgressBar*>()) {
            QVERIFY(!bar->isVisible());
        }

        QVERIFY(island->handlePress());
        QVERIFY(QApplication::clipboard()->text().isEmpty());
        QTRY_VERIFY(!island->isTalking());
    }

    void codeRunsOut()
    {
        auto db = makeDatabase();
        auto* entry = addEntry(db, QStringLiteral("GitHub"), QStringLiteral("Zq7!vR2#mK9$"), QStringLiteral("https://github.com"));
        // A code of ten seconds is always about to run out, one of an hour (nearly) never is.
        const auto quick = Totp::createSettings(QStringLiteral("JBSWY3DPEHPK3PXP"), 6, 10);
        entry->setTotp(quick);
        auto* slow = addEntry(db, QStringLiteral("Slow"), QStringLiteral("Zq7!vR2#mK9$"));
        slow->setTotp(Totp::createSettings(QStringLiteral("JBSWY3DPEHPK3PXP"), 6, 86400));
        config()->set(Config::Security_HideTotpPreviewPanel, true);
        const auto restore = qScopeGuard([] { config()->set(Config::Security_HideTotpPreviewPanel, true); });

        DatabaseWidget widget(db);
        widget.resize(1100, 700);
        widget.show();
        auto* preview = widget.findChild<EntryPreviewWidget*>();
        preview->setEntry(entry);

        auto* eye = preview->findChild<QToolButton*>("entryTotpButton");
        auto* nextLabel = preview->findChild<QLabel*>("qaflTotpNext");
        auto* bar = preview->findChild<Qafl::TimeBar*>("qaflTotpBar");
        QVERIFY(eye && nextLabel && bar);
        // The setting that hides codes hides the next one too, and brings the eye.
        QVERIFY(eye->isVisible());
        QVERIFY(!nextLabel->isVisible());
        QVERIFY(nextLabel->text().isEmpty());

        const auto expected = [&quick] {
            bool valid = false;
            auto code = Totp::generateTotp(quick, &valid, Clock::currentSecondsSinceEpoch() + quick->step);
            code.insert(code.size() / 2, QLatin1Char(' '));
            return QStringLiteral("Next: \u2066%1\u2069").arg(code);
        };
        const auto before = expected();
        eye->click();
        QTRY_VERIFY(nextLabel->isVisible());
        QVERIFY(nextLabel->text() == before || nextLabel->text() == expected());
        QCOMPARE(bar->period(), 10);
        QVERIFY(bar->secondsLeft() <= 10);
        eye->click();
        QVERIFY(!nextLabel->isVisible());
        QVERIFY(nextLabel->text().isEmpty());

        // Without the setting the code is simply there, and there is nothing to uncover.
        config()->set(Config::Security_HideTotpPreviewPanel, false);
        preview->clear();
        preview->setEntry(slow);
        QTRY_VERIFY(!preview->findChild<QLabel*>("qaflTotpValue")->text().isEmpty());
        QVERIFY(!eye->isVisible());
        QVERIFY(!nextLabel->isVisible());
        QCOMPARE(bar->period(), 86400);

        // Amber for the last seconds, the accent before.
        const auto drawn = [](bool urgent) {
            QImage image(200, 6, QImage::Format_ARGB32_Premultiplied);
            image.fill(Qt::white);
            QPainter painter(&image);
            Qafl::TimeBar::paint(painter, QRectF(0, 1, 200, 3), 0.5, urgent, false);
            return image;
        };
        QVERIFY(imageHasColor(drawn(true), Qafl::current().warningIcon));
        QVERIFY(!imageHasColor(drawn(true), Qafl::current().accent));
        QVERIFY(imageHasColor(drawn(false), Qafl::current().accent));
    }

    void passkeyStrip()
    {
        auto db = makeDatabase();
        auto* plain = addEntry(db, QStringLiteral("Plain"), QStringLiteral("Zq7!vR2#mK9$"));
        auto* passkey = addEntry(db, QStringLiteral("GitHub"), QStringLiteral("Zq7!vR2#mK9$"), QStringLiteral("https://github.com"));
        passkey->attributes()->set(EntryAttributes::PasskeyAttribute, QStringLiteral("cred-data"), true);
        passkey->attributes()->set(EntryAttributes::KPEX_PASSKEY_RELYING_PARTY, QStringLiteral("github.com"));
        passkey->attributes()->set(EntryAttributes::KPEX_PASSKEY_USERNAME, QStringLiteral("octocat"));
        QVERIFY(passkey->hasPasskey());

        DatabaseWidget widget(db);
        widget.resize(1100, 700);
        widget.show();
        auto* preview = widget.findChild<EntryPreviewWidget*>();
        auto* row = preview->findChild<Qafl::ListRow*>("qaflPasskeyRow");
        QVERIFY(row);

        preview->setEntry(plain);
        QVERIFY(!row->isVisible());

        preview->setEntry(passkey);
        QTRY_VERIFY(row->isVisible());
        QCOMPARE(row->text(), QStringLiteral("Passkey"));
        QVERIFY(row->detail().contains(QStringLiteral("github.com")));
        // Where the passkey works is told by the row, so the page does not repeat the same website.
        QVERIFY(!row->focusPolicy());
    }

    void guidedRotationFromDetailCockpit()
    {
        const auto restoreClipboard = qScopeGuard([] { clipboard()->clearCopiedText(); });
        auto db = makeDatabase();
        auto* weak = addEntry(db, QStringLiteral("Stream"), QStringLiteral("password"), QStringLiteral("https://github.com"));
        const QString originalPassword = weak->password();

        DatabaseWidget widget(db);
        widget.resize(1100, 740);
        widget.show();
        widget.entryView()->setCurrentEntry(weak);
        auto* preview = widget.findChild<EntryPreviewWidget*>();
        QTRY_VERIFY(preview->isVisible());

        // One note for the weak password, and one row that tells when the item changed.
        auto* history = preview->findChild<Qafl::ListRow*>("qaflHistoryRow");
        auto* actionBtn = preview->findChild<QPushButton*>("qaflSafetyAction");
        QVERIFY(history && history->isVisible());
        QVERIFY2(!history->detail().contains(QStringLiteral("earlier")), qPrintable(history->detail()));
        QCOMPARE(preview->findChild<QLabel*>("qaflNoteTitle")->text(),
                 QStringLiteral("This password is very easy to guess"));
        QVERIFY(actionBtn && actionBtn->isVisible());
        QCOMPARE(actionBtn->text(), QStringLiteral("Change it"));

        // "Change it" opens the guided change on top of the item.
        actionBtn->click();
        const auto window = [&widget] { return widget.findChild<QDialog*>("qaflChange"); };
        const auto press = [&window](const char* name) {
            auto* button = window()->findChild<QPushButton*>(QLatin1String(name));
            QVERIFY2(button && button->isVisible() && button->isEnabled(), name);
            button->click();
        };
        const auto shown = [&window] { return window()->findChild<QLabel*>("qaflChangePassword")->text(); };
        const auto gone = [&window] {
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            return !window();
        };
        QVERIFY(window() && window()->isVisible());
        QVERIFY(!shown().isEmpty());
        QVERIFY(!window()->findChild<QPushButton*>("qaflChangeCopy")->isVisible());

        // Three kinds of password, round and round, so one that a site already took can be found again.
        const auto first = shown();
        press("qaflChangeOther");
        QVERIFY(shown() != first);
        press("qaflChangeOther");
        press("qaflChangeOther");
        QCOMPARE(shown(), first);

        // "Not now" leaves nothing behind.
        press("qaflChangeSecond");
        QVERIFY(gone());
        QCOMPARE(weak->password(), originalPassword);
        QVERIFY(Qafl::Change::waitingPassword(weak).isEmpty());
        QVERIFY(weak->historyItems().isEmpty());

        // Off to the site: the old password is copied, the new one is in the vault. The vault then locks behind
        // the browser, and the item asks about it the next time it is on screen.
        QDesktopServices::setUrlHandler(QStringLiteral("https"), this, "ignoreAddress");
        const auto restoreHandler = qScopeGuard([] { QDesktopServices::unsetUrlHandler(QStringLiteral("https")); });
        actionBtn->click();
        press("qaflChangeMain");
        QCOMPARE(QApplication::clipboard()->text(), originalPassword);
        const auto waiting = Qafl::Change::waitingPassword(weak);
        QVERIFY(!waiting.isEmpty() && waiting != originalPassword);
        auto* question = preview->findChild<Qafl::Note*>("qaflItemChanging");
        QVERIFY(question && !question->isVisible());
        emit widget.databaseLockRequested();
        QVERIFY(gone());
        QCOMPARE(weak->password(), originalPassword);
        QCOMPARE(Qafl::Change::waitingPassword(weak), waiting);
        QTRY_VERIFY(question->isVisible());

        // It didn't work: the old one stays.
        question->otherButton()->click();
        QTRY_VERIFY(!question->isVisible());
        QVERIFY(Qafl::Change::waitingPassword(weak).isEmpty());
        QCOMPARE(weak->password(), originalPassword);

        // All three steps. The old password goes to the earlier versions.
        actionBtn->click();
        press("qaflChangeMain");
        press("qaflChangeCopy");
        const QString copiedNew = QApplication::clipboard()->text();
        QVERIFY(!copiedNew.isEmpty() && copiedNew != originalPassword);
        QCOMPARE(weak->password(), originalPassword);
        press("qaflChangeMain");
        QVERIFY(gone());
        QVERIFY(!question->isVisible());
        QCOMPARE(weak->password(), copiedNew);
        QCOMPARE(weak->historyItems().constLast()->password(), originalPassword);
        QTRY_VERIFY(history->detail().contains(QStringLiteral("1 earlier version kept.")));
    }

    void titleFirstEditorAndCalmGenerator()
    {
        auto db = makeDatabase();
        auto* emptyLogin = addEntry(db, {}, QStringLiteral("Zq7!vR2#mK9$"), {}, QStringLiteral("sam@example.com"));

        auto* tabs = m_window->findChild<DatabaseTabWidget*>();
        auto widget = std::make_unique<DatabaseWidget>(db);
        tabs->addDatabaseTab(widget.get());
        const auto removeTab = qScopeGuard([&] {
            tabs->removeTab(tabs->indexOf(widget.get()));
            m_window->hide();
        });
        m_window->resize(1200, 800);
        m_window->show();
        widget->entryView()->setCurrentEntry(emptyLogin);
        widget->switchToEntryEdit();

        auto* card = widget->findChild<QWidget*>("qaflEditCard");
        QVERIFY(card && card->isVisible());
        auto* website = card->findChild<QLineEdit*>("qaflEditWebsite");
        auto* title = card->findChild<QLineEdit*>("qaflEditTitle");
        QVERIFY(website && title);
        QCoreApplication::processEvents();
        // Title comes first; Website sits after Password.
        QVERIFY(title->mapTo(card, QPoint()).y() < website->mapTo(card, QPoint()).y());

        // Auto-suggest Title from hostname while Title is empty.
        website->setText(QStringLiteral("https://login.github.com/signin"));
        QCOMPARE(title->text(), QStringLiteral("Github"));

        // Manual edit to Title disables auto-suggestion.
        title->setFocus();
        title->setCursorPosition(title->text().size());
        QTest::keyClicks(title, QStringLiteral(" Work"));
        QCOMPARE(title->text(), QStringLiteral("Github Work"));
        website->setText(QStringLiteral("https://example.org"));
        QCOMPARE(title->text(), QStringLiteral("Github Work"));

        // Discard via qaflEditUnsavedSheet (not stock QMessageBox).
        bool verifiedSheet = false;
        QTimer::singleShot(0, this, [&] {
            auto* sheet = qobject_cast<QDialog*>(QApplication::activeModalWidget());
            QVERIFY(sheet);
            QVERIFY(!qobject_cast<QMessageBox*>(sheet));
            QCOMPARE(sheet->objectName(), QStringLiteral("qaflEditUnsavedSheet"));
            auto* saveBtn = sheet->findChild<QPushButton*>("qaflEditUnsavedSave");
            auto* discardBtn = sheet->findChild<QPushButton*>("qaflEditUnsavedDiscard");
            auto* cancelBtn = sheet->findChild<QPushButton*>("qaflEditUnsavedCancel");
            QVERIFY(saveBtn && discardBtn && cancelBtn);
            QCOMPARE(saveBtn->text(), QStringLiteral("Save"));
            QCOMPARE(discardBtn->text(), QStringLiteral("Drop them"));
            QCOMPARE(cancelBtn->text(), QStringLiteral("Keep editing"));
            verifiedSheet = true;
            discardBtn->click();
        });
        QVERIFY(Qafl::Edit::allowLeaving(widget.get()));
        QVERIFY(verifiedSheet);

        // Full editor (More options): no Apply button, unified labels.
        Qafl::Edit::openFullEditor(widget.get(), EditEntryWidget::Page::Main);
        auto* full = widget->findChild<EditEntryWidget*>("editEntryWidget");
        QVERIFY(full && full->isVisible());
        auto* buttonBox = full->findChild<QDialogButtonBox*>("buttonBox");
        QVERIFY(buttonBox && !buttonBox->button(QDialogButtonBox::Apply));
        QCOMPARE(full->findChild<QLabel*>("urlLabel")->text(), QStringLiteral("&Website"));
        QCOMPARE(full->findChild<QCheckBox*>("excludeReportsCheckBox")->text(),
                 QStringLiteral("Exclude from Safety check"));
        QCOMPARE(full->findChild<QGroupBox*>("attributesBox")->title(), QStringLiteral("Extra fields"));
        QVERIFY(QMetaObject::invokeMethod(full, "cancel"));

        // Calm Password Generator.
        PasswordGeneratorWidget generator;
        generator.setStandaloneMode(false);
        generator.setPasswordLength(20);
        auto* applyBtn = generator.findChild<QPushButton*>("buttonApply");
        auto* strengthLbl = generator.findChild<QLabel*>("strengthLabel");
        auto* advancedBtn = generator.findChild<QPushButton*>("buttonAdvancedMode");
        QVERIFY(applyBtn && strengthLbl && advancedBtn);
        QCOMPARE(applyBtn->text(), QStringLiteral("Use password"));
        QVERIFY(advancedBtn->property("qaflGeneratorPill").toBool());
        QVERIFY(strengthLbl->text().endsWith(QStringLiteral("· 20 characters")));
        QVERIFY(strengthLbl->toolTip().contains(QStringLiteral("Entropy:")));
    }

    void cleanupTestCase()
    {
        m_window.release();
    }

public slots:
    void ignoreAddress(const QUrl&)
    {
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
    TestQaflCockpit test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "TestQaflCockpit.moc"
