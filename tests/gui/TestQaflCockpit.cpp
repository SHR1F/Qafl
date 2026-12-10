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
#include "gui/qafl/entry/QaflEdit.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/qafl/safety/QaflSafetySummary.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "keys/CompositeKey.h"
#include "keys/PasswordKey.h"

#include <QCheckBox>
#include <QClipboard>
#include <QDialog>
#include <QDialogButtonBox>
#include <QGroupBox>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QScopeGuard>
#include <QSpinBox>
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

        auto* label = preview->findChild<QLabel*>("entryPasswordLabel");
        auto* eye = preview->findChild<QToolButton*>("togglePasswordButton");
        QVERIFY(label && eye);
        QCOMPARE(label->text(), QString(QChar(0x25cf)).repeated(6));
        eye->click();
        QCOMPARE(label->textFormat(), Qt::RichText);
        QVERIFY(label->text().contains(QColor(colors.pwDigit).name()));
        QVERIFY(label->text().contains(QColor(colors.pwSymbol).name()));

        preview->clear();
        QVERIFY(label->text().isEmpty());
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
        auto* largeBtn = preview->findChild<QToolButton*>("qaflLargeTypePassword");
        QVERIFY(largeBtn);

        preview->setEntry(noPw);
        QVERIFY(!largeBtn->isVisible());

        preview->setEntry(withPw);
        QVERIFY(!largeBtn->isVisible());

        auto* largeAction = preview->findChild<QAction*>("qaflMoreLargeType");
        QVERIFY(largeAction);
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

    void liveClipboardCountdownPill()
    {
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

        DatabaseWidget widget(db);
        widget.resize(1100, 700);
        widget.show();
        widget.entryView()->setCurrentEntry(entry);
        auto* preview = widget.findChild<EntryPreviewWidget*>();
        auto* copyPw = preview->findChild<QToolButton*>("qaflCopyPassword");
        auto* pill = preview->findChild<QToolButton*>("qaflClipboardCountdown");
        QVERIFY(copyPw && pill);
        auto* passwordRow = preview->findChild<QWidget*>("qaflPasswordRow");
        QVERIFY(passwordRow);
        for (int i = 0; i < 100 && !copyPw->isVisible(); ++i) {
            QTest::mouseMove(passwordRow, QPoint(8, 8));
            passwordRow->setFocus();
            QCoreApplication::processEvents();
            QTest::qWait(20);
        }
        QVERIFY(copyPw->isVisible());
        QVERIFY(!pill->isVisible());

        copyPw->click();
        QTRY_VERIFY(pill->isVisible());
        QCOMPARE(pill->text(), QStringLiteral("Copied · 15s · Clear"));
        QCOMPARE(QApplication::clipboard()->text(), QStringLiteral("Zq7!vR2#mK9$"));

        pill->click();
        QTRY_VERIFY(!pill->isVisible());
        QVERIFY(QApplication::clipboard()->text().isEmpty());

        copyPw->click();
        QTRY_VERIFY(pill->isVisible());
        emit widget.databaseLockRequested();
        QTRY_VERIFY(!pill->isVisible());
    }

    void totpNextCodeAndAmberRing()
    {
        auto db = makeDatabase();
        auto* entry = addEntry(db, QStringLiteral("GitHub"), QStringLiteral("Zq7!vR2#mK9$"), QStringLiteral("https://github.com"));
        const auto settings = Totp::createSettings(QStringLiteral("JBSWY3DPEHPK3PXP"));
        entry->setTotp(settings);
        config()->set(Config::Security_HideTotpPreviewPanel, true);

        DatabaseWidget widget(db);
        widget.resize(1100, 700);
        widget.show();
        auto* preview = widget.findChild<EntryPreviewWidget*>();
        preview->setEntry(entry);

        auto* eye = preview->findChild<QToolButton*>("entryTotpButton");
        auto* nextLabel = preview->findChild<QLabel*>("qaflTotpNext");
        auto* progress = preview->findChild<QProgressBar*>("entryTotpProgress");
        QVERIFY(eye && nextLabel && progress);
        QVERIFY(!nextLabel->isVisible());
        QVERIFY(nextLabel->text().isEmpty());

        bool validBefore = false;
        auto expectedBefore = Totp::generateTotp(settings, &validBefore, Clock::currentSecondsSinceEpoch() + settings->step);
        QVERIFY(validBefore);
        expectedBefore.insert(expectedBefore.size() / 2, QLatin1Char(' '));
        eye->click();
        QTRY_VERIFY(nextLabel->isVisible());
        bool validAfter = false;
        auto expectedAfter = Totp::generateTotp(settings, &validAfter, Clock::currentSecondsSinceEpoch() + settings->step);
        QVERIFY(validAfter);
        expectedAfter.insert(expectedAfter.size() / 2, QLatin1Char(' '));
        QVERIFY(nextLabel->text() == QStringLiteral("Next: \u2066%1\u2069").arg(expectedBefore)
                || nextLabel->text() == QStringLiteral("Next: \u2066%1\u2069").arg(expectedAfter));

        // Verify amber ring when remaining seconds <= 6 and accent ring when > 6.
        progress->setMaximum(30);
        progress->setValue(5);
        const QImage amberImg = progress->grab().toImage();
        QVERIFY(imageHasColor(amberImg, Qafl::current().warningIcon));

        progress->setValue(22);
        const QImage accentImg = progress->grab().toImage();
        QVERIFY(imageHasColor(accentImg, Qafl::current().accent));

        // Masking immediately clears next code.
        eye->click();
        QVERIFY(!nextLabel->isVisible());
        QVERIFY(nextLabel->text().isEmpty());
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
        auto* row = preview->findChild<QWidget*>("qaflPasskeyRow");
        auto* detail = preview->findChild<QLabel*>("qaflPasskeyDetailLabel");
        auto* badge = preview->findChild<QLabel*>("qaflPasskeyBadge");
        QVERIFY(row && detail && badge);

        preview->setEntry(plain);
        QVERIFY(!row->isVisible());

        preview->setEntry(passkey);
        QTRY_VERIFY(row->isVisible());
        QVERIFY(detail->text().contains(QStringLiteral("github.com")));
        QVERIFY(detail->text().contains(QStringLiteral("octocat")));
        QCOMPARE(badge->text(), QStringLiteral("Site-bound"));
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

        // One safety row for the weak password; the "Last edited" line carries history,
        // and the date is not repeated in a second footer line.
        auto* footerMeta = preview->findChild<QLabel*>("qaflFooterMeta");
        auto* lastEdited = preview->findChild<QToolButton*>("qaflLastEditedToggle");
        auto* historyLink = preview->findChild<QPushButton*>("qaflHistoryLink");
        auto* actionBtn = preview->findChild<QPushButton*>("qaflSafetyAction");
        QVERIFY(footerMeta && !footerMeta->isVisible());
        QVERIFY(lastEdited && lastEdited->isVisible());
        QVERIFY(historyLink && historyLink->parentWidget() == lastEdited->parentWidget());
        QVERIFY(historyLink && !historyLink->isVisible());
        QCOMPARE(preview->findChild<QLabel*>("qaflSafetyText")->text(),
                 QStringLiteral("Replace this password with a stronger one."));
        QVERIFY(actionBtn && actionBtn->isVisible());
        QCOMPARE(actionBtn->text(), QStringLiteral("Change password"));

        // Click Guided Rotate -> inline 3-step bar pinned above fields card.
        actionBtn->click();
        auto* bar = preview->findChild<QWidget*>("qaflGuidedRotation");
        auto* fieldsCard = preview->findChild<QWidget*>("qaflFieldsCard");
        QVERIFY(bar && bar->isVisible() && fieldsCard);
        QVERIFY(bar->mapTo(preview, QPoint()).y() < fieldsCard->mapTo(preview, QPoint()).y());

        auto* staged = bar->findChild<QLabel*>("qaflRotateStaged");
        auto* regen = bar->findChild<QPushButton*>("qaflRotateRegenerate");
        auto* copyNew = bar->findChild<QPushButton*>("qaflRotateCopyNew");
        auto* save = bar->findChild<QPushButton*>("qaflRotateSave");
        auto* cancel = bar->findChild<QPushButton*>("qaflRotateCancel");
        QVERIFY(staged && regen && copyNew && save && cancel);
        QVERIFY(!staged->text().isEmpty());
        QVERIFY(!save->isEnabled());
        QCOMPARE(weak->password(), originalPassword);

        const QString firstStagedHtml = staged->text();
        regen->click();
        QVERIFY(staged->text() != firstStagedHtml);
        QVERIFY(!save->isEnabled());

        // Cancel wipes without modifying entry.
        cancel->click();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY(!preview->findChild<QWidget*>("qaflGuidedRotation"));
        QCOMPARE(weak->password(), originalPassword);

        // Lock wipes without modifying entry.
        actionBtn->click();
        QPointer<QWidget> lockBar = preview->findChild<QWidget*>("qaflGuidedRotation");
        QVERIFY(lockBar && lockBar->isVisible());
        emit widget.databaseLockRequested();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY(lockBar.isNull() || !lockBar->isVisible());
        QCOMPARE(weak->password(), originalPassword);

        // Full 3-step save archives old password in KDBX History.
        actionBtn->click();
        bar = preview->findChild<QWidget*>("qaflGuidedRotation");
        QVERIFY(bar && bar->isVisible());
        copyNew = bar->findChild<QPushButton*>("qaflRotateCopyNew");
        save = bar->findChild<QPushButton*>("qaflRotateSave");
        copyNew->click();
        QVERIFY(save->isEnabled());
        QCOMPARE(weak->password(), originalPassword);
        const QString copiedNew = QApplication::clipboard()->text();
        QVERIFY(!copiedNew.isEmpty() && copiedNew != originalPassword);

        save->click();
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QVERIFY(!preview->findChild<QWidget*>("qaflGuidedRotation"));
        QCOMPARE(weak->password(), copiedNew);
        QCOMPARE(weak->historyItems().size(), 1);
        QCOMPARE(weak->historyItems().constLast()->password(), originalPassword);
        QTRY_VERIFY(historyLink->isVisible());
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
            QCOMPARE(discardBtn->text(), QStringLiteral("Don't save"));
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
        QCOMPARE(full->findChild<QLabel*>("urlLabel")->text(), QStringLiteral("&Website:"));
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
