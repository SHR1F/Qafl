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
 */

#include "QaflScreenshotFont.h"
#include "autotype/AutoType.h"
#include "config-keepassx.h"
#include "core/Config.h"
#include "core/Entry.h"
#include "core/EntryAttributes.h"
#include "core/Group.h"
#include "core/Totp.h"
#include "crypto/Crypto.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/Application.h"
#include "gui/ApplicationSettingsWidget.h"
#include "gui/Clipboard.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/Icons.h"
#include "gui/MainWindow.h"
#include "gui/PasswordWidget.h"
#include "gui/qafl/quick/QaflQuickAccess.h"
#include "gui/qafl/quick/QaflQuickParts.h"
#include "gui/widgets/ShortcutWidget.h"
#include "keys/CompositeKey.h"
#include "keys/PasswordKey.h"

#include <QCheckBox>
#include <QClipboard>
#include <QDesktopServices>
#include <QDialog>
#include <QDir>
#include <QElapsedTimer>
#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QScrollBar>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QStackedWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QUrl>

#include <algorithm>
#include <memory>

namespace
{
    QSharedPointer<Database> makeDatabase(const QString& name)
    {
        auto database = QSharedPointer<Database>::create();
        auto key = QSharedPointer<CompositeKey>::create();
        key->addKey(QSharedPointer<PasswordKey>::create("quick-access-fixture"));
        database->setKey(key, false, false, false);
        database->metadata()->setName(name);
        database->rootGroup()->setName(name);
        return database;
    }

    Entry* addEntry(Group* group, const QString& title, const QString& username = {})
    {
        auto entry = new Entry;
        entry->setUuid(QUuid::createUuid());
        entry->setTitle(title);
        entry->setUsername(username);
        entry->setGroup(group);
        return entry;
    }

    void addAssociation(Entry* entry, const QString& window, const QString& sequence)
    {
        AutoTypeAssociations::Association association;
        association.window = window;
        association.sequence = sequence;
        entry->autoTypeAssociations()->add(association);
    }

    double medianOf(QVector<double> values)
    {
        std::sort(values.begin(), values.end());
        return values.isEmpty() ? 0.0 : values.at(values.size() / 2);
    }
} // namespace

class TestQaflQuickAccess : public QObject
{
    Q_OBJECT

public slots:
    void captureUrl(const QUrl& url)
    {
        m_openedUrl = url;
    }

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
        // Never register a real OS hotkey from tests; registration itself is tested with a fake registrar.
        config()->set(Config::QuickAccess_Enabled, false);
        config()->set(Config::QuickAccess_Shortcut, QStringLiteral("Ctrl+Shift+Space"));
        Application::bootstrap("en_US");
        kpxcApp->applyTheme();
        m_window = std::make_unique<MainWindow>();
        m_window->resize(1160, 780);
        m_window->show();
        m_window->activateWindow();
        QApplication::setActiveWindow(m_window.get());
        m_tabs = m_window->findChild<DatabaseTabWidget*>();
        QVERIFY(m_tabs);
        QVERIFY(QTest::qWaitForWindowActive(m_window.get()));
        QVERIFY(panel());
    }

    // Quick Access shows the real app tile, not the letter typed in a font on a green square.
    void brandMarkIsTheAppTile()
    {
        // Rendered without opening the panel, so focus and the hotkey state stay as the other tests expect.
        auto* mark = panel()->findChild<Qafl::Quick::Bolt*>();
        QVERIFY(mark);
        mark->resize(200, 60);
        const auto tile = mark->tile();
        QVERIFY(tile.width() > 0 && tile.width() == tile.height());

        QImage drawn(tile.size(), QImage::Format_ARGB32_Premultiplied);
        drawn.fill(Qt::transparent);
        mark->render(&drawn, {}, tile, QWidget::DrawChildren);

        QImage expected(tile.size(), QImage::Format_ARGB32_Premultiplied);
        expected.fill(Qt::transparent);
        {
            QPainter painter(&expected);
            icons()->applicationIcon().paint(&painter, QRect(QPoint(0, 0), tile.size()));
        }
        QCOMPARE(drawn, expected);
    }

    void cleanup()
    {
        if (panel() && panel()->isVisible()) {
            panel()->hidePanel();
        }
        while (m_tabs->count() > 0) {
            auto* database = qobject_cast<DatabaseWidget*>(m_tabs->widget(0));
            if (database->isEntryEditActive() || database->isGroupEditActive()) {
                QMetaObject::invokeMethod(database->currentWidget(), "cancel", Qt::DirectConnection);
            }
            database->database()->markAsClean();
            QVERIFY(m_tabs->closeDatabaseTab(0));
        }
        clipboard()->clearCopiedText();
        config()->set(Config::QuickAccess_Enabled, false);
        config()->set(Config::QuickAccess_Shortcut, QStringLiteral("Ctrl+Shift+Space"));
        config()->set(Config::AutoTypeHideExpiredEntry, false);
        config()->set(Config::GUI_HideUsernames, false);
    }

    void keysEscapeTabAndArrows()
    {
        const auto database = makeDatabase(QStringLiteral("Personal"));
        addEntry(database->rootGroup(), "Keyboard Fixture", "key-user")->setPassword("keyboard-fixture-pass");
        addTab(database);
        // Let the tab-add window activation settle before showing the panel, as a
        // real hotkey press would arrive after the main window activation finished.
        QTest::qWait(50);

        panel()->showForWindowTitle(QStringLiteral("Unrelated Window"));
        QCoreApplication::processEvents();
        QVERIFY(panel()->isVisible());
        QTRY_COMPARE(QApplication::focusWidget(), searchEdit());
        QTest::keyClick(searchEdit(), Qt::Key_Escape);
        QVERIFY(!panel()->isVisible());
        // Let the focus-restore activation settle before reopening, as a second
        // hotkey press would arrive after the first close had completed.
        QTest::qWait(50);

        panel()->showForWindowTitle(QStringLiteral("Unrelated Window"));
        QCoreApplication::processEvents();
        QTRY_COMPARE(QApplication::focusWidget(), searchEdit());
        // Tab opens everything that can be done with the item; the arrows walk through it.
        QTest::keyClick(searchEdit(), Qt::Key_Tab);
        QVERIFY(panel()->isShowingActions());
        const auto actions = shownActions();
        QCOMPARE(names(actions),
                 QStringList({"qaflQuickFillButton", "qaflQuickCopyPasswordButton", "qaflQuickCopyUsernameButton",
                              "qaflQuickShowButton"}));
        QTRY_COMPARE(QApplication::focusWidget(), actions.at(0));
        QTest::keyClick(actions.at(0), Qt::Key_Up);
        QCOMPARE(QApplication::focusWidget(), actions.at(0));
        QTest::keyClick(actions.at(0), Qt::Key_Down);
        QCOMPARE(QApplication::focusWidget(), actions.at(1));
        QTest::keyClick(actions.at(1), Qt::Key_Tab);
        QCOMPARE(QApplication::focusWidget(), actions.at(2));
        QTest::keyClick(actions.at(2), Qt::Key_Backtab);
        QCOMPARE(QApplication::focusWidget(), actions.at(1));
        // Esc goes one step back, then closes.
        QTest::keyClick(actions.at(1), Qt::Key_Escape);
        QVERIFY(panel()->isVisible());
        QVERIFY(!panel()->isShowingActions());
        QCOMPARE(QApplication::focusWidget(), searchEdit());
        // So does Shift+Tab on the first one.
        QTest::keyClick(searchEdit(), Qt::Key_Tab);
        QTest::keyClick(panel()->focusWidget(), Qt::Key_Backtab);
        QVERIFY(!panel()->isShowingActions());
        // Typing on the actions page looks for something else.
        QTest::keyClick(searchEdit(), Qt::Key_Tab);
        QTest::keyClick(panel()->focusWidget(), Qt::Key_K);
        QVERIFY(!panel()->isShowingActions());
        QCOMPARE(searchEdit()->text(), QStringLiteral("k"));
        QCOMPARE(QApplication::focusWidget(), searchEdit());
        QTest::keyClick(searchEdit(), Qt::Key_Escape);
        QVERIFY(!panel()->isVisible());
    }

    void matchForTheWindowBehind()
    {
        const auto database = makeDatabase(QStringLiteral("Personal"));
        auto* entry = addEntry(database->rootGroup(), "GitHub", "developer");
        entry->setPassword("fixture-password");
        entry->setUrl("https://github.com/login");
        addAssociation(entry, "GitHub", "{USERNAME}{TAB}{PASSWORD}{ENTER}");
        addEntry(database->rootGroup(), "Other Service", "someone");
        addTab(database);

        panel()->showForWindowTitle(QStringLiteral("GitHub \u00b7 Sign in - Browser"));
        QCoreApplication::processEvents();
        QVERIFY(panel()->isVisible());
        // Only what belongs to that window, and whose window it is.
        QCOMPARE(panel()->resultTitles(), QStringList{"GitHub"});
        QCOMPARE(panel()->selectedEntry(), entry);
        QVERIFY(label(QStringLiteral("qaflQuickContext"))->text().contains(QStringLiteral("Browser")));
        const auto* row = results()->chosenRow();
        QVERIFY(row);
        QCOMPARE(row->username, QStringLiteral("developer"));
        QCOMPARE(row->host, QStringLiteral("github.com"));
        QCOMPARE(row->sequence, QStringLiteral("{USERNAME}{TAB}{PASSWORD}{ENTER}"));
        // The panel is as high as what it shows, and everything lies inside it.
        QCOMPARE(results()->verticalScrollBar()->maximum(), 0);
        for (const auto* name : {"qaflQuickActionsHint", "qaflQuickCopyHint", "qaflQuickCloseHint"}) {
            auto* hint = button(QLatin1String(name));
            QVERIFY2(hint && hint->isVisible(), name);
            QVERIFY2(hint->width() >= hint->sizeHint().width(), name);
            QVERIFY2(hint->parentWidget()->rect().contains(hint->geometry()), name);
        }
        QVERIFY(button(QStringLiteral("qaflQuickBackHint"))->isHidden());
        // Review aid: QAFL_SHOT_DIR=<dir> saves the panel as it looks.
        const auto shots = qEnvironmentVariable("QAFL_SHOT_DIR");
        if (!shots.isEmpty()) {
            QVERIFY(QDir().mkpath(shots));
            QVERIFY(panel()->grab().save(QDir(shots).filePath(QStringLiteral("quick-access.png"))));
        }
    }

    // Only what the item has can be copied or opened.
    void actionsFollowTheItem()
    {
        const auto database = makeDatabase(QStringLiteral("Personal"));
        auto* plain = addEntry(database->rootGroup(), "Plain Login", "plain-user");
        plain->setPassword("fixture-password");
        auto* codeOnly = addEntry(database->rootGroup(), "Code Only", QString());
        codeOnly->setTotp(Totp::createSettings("JBSWY3DPEHPK3PXP"));
        auto* full = addEntry(database->rootGroup(), "Everything", "full-user");
        full->setPassword("fixture-password");
        full->setUrl("https://full.example");
        full->setTotp(Totp::createSettings("JBSWY3DPEHPK3PXP"));
        addTab(database);

        panel()->showForWindowTitle(QStringLiteral("Unrelated Window"));
        QCoreApplication::processEvents();
        const auto actionsOf = [&](const Entry* entry) {
            searchEdit()->setText(entry->title());
            QTest::keyClick(searchEdit(), Qt::Key_Tab);
            const auto shown = names(shownActions());
            QTest::keyClick(panel()->focusWidget(), Qt::Key_Escape);
            return shown;
        };
        QCOMPARE(actionsOf(plain),
                 QStringList({"qaflQuickFillButton", "qaflQuickCopyPasswordButton", "qaflQuickCopyUsernameButton",
                              "qaflQuickShowButton"}));
        QCOMPARE(actionsOf(codeOnly),
                 QStringList({"qaflQuickFillButton", "qaflQuickCopyCodeButton", "qaflQuickShowButton"}));
        QVERIFY(button(QStringLiteral("qaflQuickCopyHint"))->isHidden());
        QCOMPARE(actionsOf(full),
                 QStringList({"qaflQuickFillButton", "qaflQuickCopyPasswordButton", "qaflQuickCopyUsernameButton",
                              "qaflQuickCopyCodeButton", "qaflQuickOpenSiteButton", "qaflQuickShowButton"}));
        QVERIFY(button(QStringLiteral("qaflQuickCopyHint"))->isVisible());

        // The page is as wide as the panel, and its rows follow each other without a gap or an overlap.
        QTest::keyClick(searchEdit(), Qt::Key_Tab);
        int bottom = button(QStringLiteral("qaflQuickBack"))->geometry().bottom();
        for (const auto* action : shownActions()) {
            QCOMPARE(action->geometry().top(), bottom + 1);
            bottom = action->geometry().bottom();
        }
        QCOMPARE(button(QStringLiteral("qaflQuickBack"))->parentWidget()->height(), bottom + 1);
    }

    // With nothing typed and no match for the window, the list is the items used most recently.
    void recentItems()
    {
        const auto database = makeDatabase(QStringLiteral("Personal"));
        auto* older = addEntry(database->rootGroup(), "Older Login", "older-user");
        auto* newer = addEntry(database->rootGroup(), QString::fromUtf8("\u0627\u0644\u0628\u0631\u064a\u062f"), "newer-user");
        auto olderTimes = older->timeInfo();
        olderTimes.setLastAccessTime(QDateTime::currentDateTimeUtc().addDays(-30));
        older->setTimeInfo(olderTimes);
        auto newerTimes = newer->timeInfo();
        newerTimes.setLastAccessTime(QDateTime::currentDateTimeUtc());
        newer->setTimeInfo(newerTimes);
        addTab(database);

        panel()->showForWindowTitle(QStringLiteral("Unrelated Window"));
        QCoreApplication::processEvents();
        QVERIFY(panel()->isVisible());
        QCOMPARE(panel()->selectedEntry(), newer);
        QCOMPARE(panel()->resultTitles(), QStringList({newer->title(), older->title()}));
        QTest::keyClick(searchEdit(), Qt::Key_Down);
        QCOMPARE(panel()->selectedEntry(), older);
        QTest::keyClick(searchEdit(), Qt::Key_Down);
        QCOMPARE(panel()->selectedEntry(), older);
    }

    void searchAcrossTwoDatabasesAndVaultNames()
    {
        const auto personal = makeDatabase(QStringLiteral("Personal"));
        addEntry(personal->rootGroup(), "Cedar Bank", "cedar-user");
        const auto work = makeDatabase(QStringLiteral("Work"));
        addEntry(work->rootGroup(), "Acme Mail", "acme-user");
        addEntry(work->rootGroup(), "Garden Planner", "gardener");
        addTab(personal);
        addTab(work);

        panel()->showForWindowTitle(QStringLiteral("Unrelated Window"));
        QCoreApplication::processEvents();
        QVERIFY(panel()->isVisible());
        auto* vaults = label(QStringLiteral("qaflQuickContext"));
        QVERIFY(vaults);
        QCOMPARE(vaults->text(), QStringLiteral("Personal \u00b7 Work"));

        searchEdit()->setText(QStringLiteral("cedar"));
        QCOMPARE(panel()->resultTitles(), QStringList{"Cedar Bank"});
        searchEdit()->setText(QStringLiteral("acme"));
        QCOMPARE(panel()->resultTitles(), QStringList{"Acme Mail"});
        searchEdit()->setText(QStringLiteral("gardener"));
        QCOMPARE(panel()->resultTitles(), QStringList{"Garden Planner"});
    }

    void copyActionsAndOpenUrl()
    {
        const auto database = makeDatabase(QStringLiteral("Personal"));
        auto* entry = addEntry(database->rootGroup(), "Copy Fixture", "fixture-user");
        entry->setPassword("fixture-copy-password");
        entry->setUrl("https://quick.example/login");
        entry->setTotp(Totp::createSettings("JBSWY3DPEHPK3PXP"));
        QVERIFY(entry->hasValidTotp());
        addTab(database);
        config()->set(Config::Security_ClearClipboard, true);
        config()->set(Config::Security_ClearClipboardTimeout, 10);
        QSignalSpy countdown(clipboard(), &Clipboard::updateCountdown);

        const auto verifyCopy = [&](Qt::Key key, const QString& expected, const QString& toastText) {
            panel()->showForWindowTitle(QStringLiteral("Unrelated Window"));
            QCoreApplication::processEvents();
            QVERIFY(panel()->isVisible());
            searchEdit()->setText(entry->title());
            QCOMPARE(panel()->selectedEntry(), entry);
            const int previous = countdown.size();
            QTest::keyClick(searchEdit(), key, Qt::ControlModifier);
            if (QGuiApplication::platformName() == QStringLiteral("offscreen")) {
                QCOMPARE(QApplication::clipboard()->text(), expected);
            }
            QVERIFY(countdown.size() > previous);
            QCOMPARE(clipboard()->secondsToClear(), 10);
            auto* bolt = panel()->findChild<Qafl::Quick::Bolt*>();
            QVERIFY(bolt && bolt->isVisible());
            QCOMPARE(bolt->text(), toastText);
            QTRY_VERIFY_WITH_TIMEOUT(!panel()->isVisible(), 2500);
            clipboard()->clearCopiedText();
        };
        verifyCopy(Qt::Key_C, entry->password(), QStringLiteral("Password copied · clears in 10 s"));
        verifyCopy(Qt::Key_B, entry->username(), QStringLiteral("Username copied · clears in 10 s"));
        verifyCopy(Qt::Key_T, entry->totp(), QStringLiteral("One-time code copied · clears in 10 s"));

        QDesktopServices::setUrlHandler("https", this, "captureUrl");
        const auto restoreHandler = qScopeGuard([] { QDesktopServices::unsetUrlHandler("https"); });
        panel()->showForWindowTitle(QStringLiteral("Unrelated Window"));
        QCoreApplication::processEvents();
        searchEdit()->setText(entry->title());
        QTest::keyClick(searchEdit(), Qt::Key_O, Qt::ControlModifier);
        QVERIFY(!panel()->isVisible());
        QTRY_COMPARE(m_openedUrl, QUrl(entry->url()));

        // A saved address with a port and no "https://" opens too.
        entry->setUrl("nas.local:5001/photos");
        panel()->showForWindowTitle(QStringLiteral("Unrelated Window"));
        QCoreApplication::processEvents();
        searchEdit()->setText(entry->title());
        QTest::keyClick(searchEdit(), Qt::Key_O, Qt::ControlModifier);
        QTRY_COMPARE(m_openedUrl, QUrl(QStringLiteral("https://nas.local:5001/photos")));
    }

    void openingACommandAsksFirst()
    {
        const auto database = makeDatabase(QStringLiteral("Personal"));
        auto* entry = addEntry(database->rootGroup(), "Command Fixture", "fixture-user");
        entry->setUrl("cmd://qafl-test-command-that-does-not-exist");
        addTab(database);
        panel()->showForWindowTitle(QStringLiteral("Unrelated Window"));
        QCoreApplication::processEvents();
        searchEdit()->setText(entry->title());
        bool asked = false;
        QTimer closer;
        connect(&closer, &QTimer::timeout, this, [&asked] {
            if (auto* box = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                asked = true;
                box->button(QMessageBox::No)->click();
            }
        });
        closer.start(20);
        QTest::keyClick(searchEdit(), Qt::Key_O, Qt::ControlModifier);
        QTRY_VERIFY(asked);
        QVERIFY(!panel()->isVisible());
    }

    void emptyResultShowsCreateItem()
    {
        const auto database = makeDatabase(QStringLiteral("Personal"));
        addEntry(database->rootGroup(), "Existing Item", "existing-user");
        auto* widget = addTab(database);

        panel()->showForWindowTitle(QStringLiteral("Unrelated Window"));
        QCoreApplication::processEvents();
        const QString query = QStringLiteral("Brand New Login XYZ");
        searchEdit()->setText(query);
        using Kind = Qafl::Quick::Row::Kind;
        QCOMPARE(results()->rows().size(), 2);
        QCOMPARE(results()->rows().at(0).kind, Kind::Nothing);
        QVERIFY(results()->rows().at(0).title.contains(query));
        QCOMPARE(results()->rows().at(1).kind, Kind::Command);
        QVERIFY(!panel()->selectedEntry());
        // There is nothing to act on, so Tab stays where it is.
        QTest::keyClick(searchEdit(), Qt::Key_Tab);
        QVERIFY(!panel()->isShowingActions());
        QTest::keyClick(searchEdit(), Qt::Key_Return);
        QVERIFY(!panel()->isVisible());
        QTRY_VERIFY(widget->isEntryEditActive());
        auto* titleEdit = widget->findChild<QLineEdit*>(QStringLiteral("qaflEditTitle"));
        QVERIFY(titleEdit);
        QCOMPARE(titleEdit->text(), query);
        auto* cancel = widget->findChild<QPushButton*>(QStringLiteral("qaflEditCancel"));
        QVERIFY(cancel);
        cancel->click();
        QTRY_VERIFY(!widget->isEntryEditActive());
    }

    // Every vault is locked: the small unlock window comes first, and the panel right after the right password.
    void lockedVaultIsUnlockedOnTheWay()
    {
        QTemporaryDir directory;
        const auto path = directory.filePath(QStringLiteral("locked.kdbx"));
        {
            const auto database = makeDatabase(QStringLiteral("Personal"));
            addEntry(database->rootGroup(), "Cedar Bank", "cedar-user");
            database->setFilePath(path);
            QString error;
            QVERIFY2(database->save(Database::Atomic, {}, &error), qPrintable(error));
        }
        auto* widget = new DatabaseWidget(path, m_tabs);
        m_tabs->addDatabaseTab(widget);
        QVERIFY(widget->isLocked());
        QCoreApplication::processEvents();

        panel()->showForWindowTitle(QStringLiteral("Unrelated Window"));
        QCoreApplication::processEvents();
        QVERIFY(!panel()->isVisible());
        QPointer<QDialog> question = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        QVERIFY(question);
        // Closing it closes the whole thing.
        question->reject();
        QCoreApplication::processEvents();
        QVERIFY(!panel()->isVisible());

        panel()->showForWindowTitle(QStringLiteral("Unrelated Window"));
        question = qobject_cast<QDialog*>(QApplication::activeModalWidget());
        QVERIFY(question);
        auto* field = question->findChild<PasswordWidget*>(QStringLiteral("editPassword"));
        QVERIFY(field);
        field->setText(QStringLiteral("quick-access-fixture"));
        QTest::keyClick(field->findChild<QLineEdit*>(), Qt::Key_Return);
        QTRY_VERIFY_WITH_TIMEOUT(panel()->isVisible(), 20000);
        QVERIFY(!widget->isLocked());
        QCOMPARE(panel()->resultTitles(), QStringList{"Cedar Bank"});

        // The vault locks behind the open panel: nothing of it stays on the screen or in the panel.
        QVERIFY(widget->lock());
        QVERIFY(!panel()->isVisible());
        QVERIFY(panel()->resultTitles().isEmpty());
        QVERIFY(results()->rows().isEmpty());
    }

    void noVaultOpen()
    {
        panel()->showForWindowTitle(QStringLiteral("Unrelated Window"));
        QCoreApplication::processEvents();
        QVERIFY(panel()->isVisible());
        QCOMPARE(results()->rows().size(), 2);
        QCOMPARE(results()->rows().at(0).title, QStringLiteral("No vault is open"));
        QTest::keyClick(searchEdit(), Qt::Key_Return);
        QVERIFY(!panel()->isVisible());
    }

    void otherKeyboardLayout()
    {
        const auto database = makeDatabase(QStringLiteral("Personal"));
        addEntry(database->rootGroup(), "Lumen Bank", "sara");
        addTab(database);
        panel()->showForWindowTitle(QStringLiteral("Unrelated Window"));
        QCoreApplication::processEvents();
        using Kind = Qafl::Quick::Row::Kind;

        searchEdit()->setText(QStringLiteral("lumen"));
        QCOMPARE(results()->rows().first().kind, Kind::Item);
        const auto typed = QStringLiteral("\u0645\u0639\u0629\u062b\u0649"); // the keys of "lumen" on an Arabic keyboard
        searchEdit()->setText(typed);
        QCOMPARE(results()->rows().first().kind, Kind::Note);
        QVERIFY(results()->rows().first().title.contains(typed));
        QCOMPARE(panel()->resultTitles(), QStringList{"Lumen Bank"});
        QVERIFY(panel()->selectedEntry());
    }

    void showInTheWindow()
    {
        const auto database = makeDatabase(QStringLiteral("Personal"));
        auto* group = new Group;
        group->setName("Banks");
        group->setParent(database->rootGroup());
        auto* entry = addEntry(group, "Cedar Bank", "cedar-user");
        addEntry(database->rootGroup(), "Other", "other-user");
        auto* widget = addTab(database);
        panel()->showForWindowTitle(QStringLiteral("Unrelated Window"));
        QCoreApplication::processEvents();
        searchEdit()->setText(QStringLiteral("cedar"));
        QTest::keyClick(searchEdit(), Qt::Key_Tab);
        button(QStringLiteral("qaflQuickShowButton"))->click();
        QVERIFY(!panel()->isVisible());
        QTRY_COMPARE(widget->currentSelectedEntry(), entry);
        QCOMPARE(widget->currentGroup(), group);
    }

    // An item that must not be filled says so instead of closing without a word.
    void fillingTurnedOff()
    {
        const auto database = makeDatabase(QStringLiteral("Personal"));
        auto* entry = addEntry(database->rootGroup(), "Never Typed", "user");
        entry->setPassword("fixture-password");
        entry->setAutoTypeEnabled(false);
        addTab(database);
        panel()->showForWindowTitle(QStringLiteral("Unrelated Window"));
        QCoreApplication::processEvents();
        QTest::keyClick(searchEdit(), Qt::Key_Return);
        QVERIFY(panel()->isVisible());
        QVERIFY(!panel()->findChild<Qafl::Quick::Bolt*>()->text().isEmpty());
    }

    void mouseChoosesAndRuns()
    {
        const auto database = makeDatabase(QStringLiteral("Personal"));
        auto* first = addEntry(database->rootGroup(), "Mouse One", "one");
        auto* second = addEntry(database->rootGroup(), "Mouse Two", "two");
        addTab(database);
        panel()->showForWindowTitle(QStringLiteral("Unrelated Window"));
        QCoreApplication::processEvents();
        searchEdit()->setText(QStringLiteral("mouse"));
        QCOMPARE(panel()->selectedEntry(), first);
        auto* list = results();
        const auto row = list->visualRect(list->model()->index(1, 0));
        // A press on the row chooses it and nothing more.
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, row.center());
        QCOMPARE(panel()->selectedEntry(), second);
        QVERIFY(panel()->isVisible());
        // A press on the word at its end does what Enter does.
        QTest::mouseClick(list->viewport(), Qt::LeftButton, {}, QPoint(row.right() - 30, row.center().y()));
        QVERIFY(!panel()->isVisible());

        // The window is larger than the panel that is seen: a press beside the panel closes it.
        panel()->showForWindowTitle(QStringLiteral("Unrelated Window"));
        QCoreApplication::processEvents();
        QVERIFY(panel()->isVisible());
        QTest::mouseClick(panel(), Qt::LeftButton, {}, QPoint(2, panel()->height() - 2));
        QVERIFY(!panel()->isVisible());
    }

    void matchesForWindowTitleRefactor()
    {
        const auto database = makeDatabase(QStringLiteral("Personal"));
        auto* group = database->rootGroup();
        auto* first = addEntry(group, "First", "myuser");
        first->setPassword("mypass");
        addAssociation(first, "custom window", "{username}association{password}");

        auto* disabled = addEntry(group, "Disabled", "off-user");
        disabled->setPassword("offpass");
        addAssociation(disabled, "disabled window", "{PASSWORD}");
        disabled->setAutoTypeEnabled(false);

        auto* expired = addEntry(group, "Stale Item", "old-user");
        expired->setPassword("oldpass");
        addAssociation(expired, "expired window", "{PASSWORD}");
        expired->setExpires(true);
        auto timeInfo = expired->timeInfo();
        timeInfo.setExpiryTime(QDateTime(QDate(2020, 1, 1), QTime(0, 0), Qt::UTC));
        expired->setTimeInfo(timeInfo);

        const QList<QSharedPointer<Database>> databases{database};
        auto matches = autoType()->matchesForWindowTitle(databases, QStringLiteral("custom window"));
        QCOMPARE(matches.size(), 1);
        QCOMPARE(matches.first().first.data(), first);
        QCOMPARE(matches.first().second, QStringLiteral("{username}association{password}"));

        QVERIFY(autoType()->matchesForWindowTitle(databases, QString()).isEmpty());
        QVERIFY(autoType()->matchesForWindowTitle(databases, QStringLiteral("disabled window")).isEmpty());
        QVERIFY(autoType()->matchesForWindowTitle(databases, QStringLiteral("expired window")).size() == 1);
        config()->set(Config::AutoTypeHideExpiredEntry, true);
        QVERIFY(autoType()->matchesForWindowTitle(databases, QStringLiteral("expired window")).isEmpty());
    }

    void searchPerformance10k()
    {
        const auto database = makeDatabase(QStringLiteral("Big"));
        auto* group = database->rootGroup();
        for (int i = 0; i < 10000; ++i) {
            const QString title = (i % 2 == 0 ? QString("Cedar Cloud Portal %1") : QString("Acme Workspace %1")).arg(i);
            auto* entry = addEntry(group, title, QString("member-%1").arg(i));
            entry->setUrl(QString("https://store-%1.example/dashboard").arg(i));
            entry->setTags(i % 3 == 0 ? "Work; Cloud" : "Personal; Web");
        }
        addTab(database);
        QCoreApplication::processEvents();

        panel()->showForWindowTitle(QStringLiteral("Unrelated Window"));
        QCoreApplication::processEvents();
        QVERIFY(panel()->isVisible());

        const QStringList queries{"ced",         "acm",       "work",        "sto",       "zz",
                                  "cedar cloud", "member-42", "portal 999",  "web",       "acme workspace 123",
                                  "c",           "a",         "store-7",     "cloud",     "ced",
                                  "acm",         "nope",      "member-9999", "workspace", "portal"};
        for (const auto& query : queries) {
            searchEdit()->setText(query);
        }
        // Three rounds of the same keystrokes, so one slow moment on a shared CI machine moves the
        // median less. The budget stays 8 ms.
        QVector<double> samples;
        samples.reserve(queries.size() * 3);
        for (int round = 0; round < 3; ++round) {
            for (const auto& query : queries) {
                QElapsedTimer timer;
                timer.start();
                searchEdit()->setText(query);
                samples.append(timer.nsecsElapsed() / 1000000.0);
            }
        }
        const double median = medianOf(samples);
        // Formatted by QString: on the Windows runners the printf-style form printed "%.3f" as is.
        qInfo("%s",
              qPrintable(QStringLiteral("10,000 entries, quick access keystroke median %1 ms").arg(median, 0, 'f', 3)));
        searchEdit()->setText(QStringLiteral("ced"));
        QVERIFY(panel()->resultTitles().first().startsWith(QStringLiteral("Cedar")));
        QVERIFY2(median < 8.0, qPrintable(QStringLiteral("median keystroke %1 ms exceeds 8 ms budget").arg(median, 0, 'f', 3)));
    }

    // While the panel is open its window stays the same, and nothing is built for a keystroke.
    void typingBuildsAndMovesNothing()
    {
        const auto database = makeDatabase(QStringLiteral("Steady"));
        for (int i = 0; i < 9; ++i) {
            addEntry(database->rootGroup(), QString("Steady Portal %1").arg(i), QString("steady-%1").arg(i));
        }
        addTab(database);
        QCoreApplication::processEvents();
        panel()->showForWindowTitle(QStringLiteral("Unrelated Window"));
        QCoreApplication::processEvents();
        const auto window = panel()->geometry();
        const auto field = searchEdit()->geometry();
        const auto widgets = panel()->findChildren<QWidget*>();
        int highest = 0;
        for (const auto* query : {"s", "steady", "steady portal 1", "nothing at all", ""}) {
            searchEdit()->setText(QLatin1String(query));
            QCOMPARE(panel()->geometry(), window);
            QCOMPARE(searchEdit()->geometry(), field);
            QCOMPARE(panel()->findChildren<QWidget*>(), widgets);
            QCOMPARE(results()->verticalScrollBar()->maximum(), 0);
            highest = qMax(highest, results()->geometry().bottom());
        }
        QVERIFY(highest < panel()->height());
        QCOMPARE(panel()->resultTitles().size(), 6);
    }

    void rtlMirrors()
    {
        const auto restore = qScopeGuard([this] {
            m_window->setLayoutDirection(Qt::LeftToRight);
            if (panel() && panel()->isVisible()) {
                panel()->hidePanel();
            }
        });
        const auto database = makeDatabase(QStringLiteral("Personal"));
        addEntry(database->rootGroup(), "RTL Fixture", "rtl-user");
        addTab(database);
        QCoreApplication::processEvents();

        m_window->setLayoutDirection(Qt::RightToLeft);
        panel()->showForWindowTitle(QStringLiteral("Unrelated Window"));
        QCoreApplication::processEvents();
        QVERIFY(panel()->isVisible());
        QCOMPARE(panel()->layoutDirection(), Qt::RightToLeft);
        const auto* brand = panel()->findChild<Qafl::Quick::Bolt*>();
        QVERIFY(brand);
        QVERIFY(brand->mapTo(panel(), brand->tile().topLeft()).x() > searchEdit()->geometry().right());
        QVERIFY(searchEdit()->geometry().left() > label(QStringLiteral("qaflQuickContext"))->geometry().right());
        QVERIFY(searchEdit()->alignment().testFlag(Qt::AlignRight));
        QVERIFY(button(QStringLiteral("qaflQuickActionsHint"))->x() > button(QStringLiteral("qaflQuickCloseHint"))->x());
        // The arrow back to the results points the other way.
        QTest::keyClick(searchEdit(), Qt::Key_Tab);
        QVERIFY(panel()->isShowingActions());
        QTest::keyClick(panel()->focusWidget(), Qt::Key_Right);
        QVERIFY(!panel()->isShowingActions());
    }

    void secretsNotExposed()
    {
        const auto database = makeDatabase(QStringLiteral("Personal"));
        auto* entry = addEntry(database->rootGroup(), "Secret Fixture", "fixture-user");
        const QString password = QStringLiteral("s3cr3t-password-48151623");
        const QString note = QStringLiteral("s3cr3t-note-2342");
        entry->setPassword(password);
        entry->setNotes(note);
        entry->setUrl("https://secret.example/login");
        entry->setTotp(Totp::createSettings("JBSWY3DPEHPK3PXP"));
        const QString totpCode = entry->totp();
        QVERIFY(!totpCode.isEmpty());
        addAssociation(entry, "SecretApp", "{USERNAME}{TAB}{PASSWORD}{ENTER}");
        addTab(database);

        const QStringList secrets{password, note, totpCode, QStringLiteral("JBSWY3DPEHPK3PXP")};
        const auto assertClean = [&] {
            for (const QWidget* widget : panel()->findChildren<QWidget*>()) {
                QStringList shown;
                if (const auto* labelWidget = qobject_cast<const QLabel*>(widget)) {
                    shown.append(labelWidget->text());
                }
                if (const auto* buttonWidget = qobject_cast<const QPushButton*>(widget)) {
                    shown.append(buttonWidget->text());
                }
                if (const auto* edit = qobject_cast<const QLineEdit*>(widget)) {
                    shown.append(edit->text());
                }
                shown << widget->toolTip() << widget->accessibleName() << widget->accessibleDescription();
                for (const auto& text : shown) {
                    for (const auto& secret : secrets) {
                        QVERIFY2(!text.contains(secret), qPrintable(text));
                    }
                }
            }
            for (const auto& row : results()->rows()) {
                for (const auto& text : {row.title, row.username, row.host, row.detail}) {
                    for (const auto& secret : secrets) {
                        QVERIFY2(!text.contains(secret), qPrintable(text));
                    }
                }
            }
        };

        panel()->showForWindowTitle(QStringLiteral("SecretApp - Sign in"));
        QCoreApplication::processEvents();
        assertClean();
        searchEdit()->setText(entry->title());
        assertClean();
        QTest::keyClick(searchEdit(), Qt::Key_Tab);
        QVERIFY(panel()->isShowingActions());
        assertClean();
    }

    void protectedFieldsAndHideUsernames()
    {
        const auto database = makeDatabase(QStringLiteral("Protected"));
        auto* group = database->rootGroup();

        const QString secretUser = QStringLiteral("zz-hidden-user-4091");
        const QString secretHost = QStringLiteral("zz-hidden-host-4092.example");
        const QString secretPass = QStringLiteral("zz-ref-pass-4093");

        auto* protectedFields = addEntry(group, QStringLiteral("Guarded Item"));
        protectedFields->attributes()->set(EntryAttributes::UserNameKey, secretUser, true);
        protectedFields->attributes()->set(EntryAttributes::URLKey, QStringLiteral("https://") + secretHost, true);
        protectedFields->setPassword(secretPass);
        addAssociation(protectedFields, QStringLiteral("GuardedApp"), QStringLiteral("{USERNAME}{TAB}{PASSWORD}{ENTER}"));

        auto* refHolder = addEntry(group, QStringLiteral("Ref Holder"), QStringLiteral("plain-user-4094"));
        refHolder->setUuid(QUuid(QStringLiteral("{cccccccc-cccc-4ccc-8ccc-cccccccccccc}")));
        refHolder->setPassword(secretPass);
        refHolder->setUrl(QStringLiteral("https://userinfo4095@visible-host.example/secretpath4096?apikey=secretquery4097"));

        auto* refEntry = addEntry(
            group,
            QStringLiteral("Linked Entry"),
            QStringLiteral("{REF:P@I:%1}").arg(refHolder->uuid().toString(QUuid::Id128)));
        refEntry->setPassword(QStringLiteral("other-pass"));

        addTab(database);

        const auto allLabelTexts = [this] {
            QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            QStringList texts;
            for (const auto* lbl : panel()->findChildren<QLabel*>()) {
                if (!lbl->isHidden()) {
                    texts.append(lbl->text());
                }
            }
            for (const auto& row : results()->rows()) {
                texts << row.title << row.username << row.host;
            }
            return texts;
        };

        // 1. Per-entry protected username & URL + placeholder reference + URL userinfo/path/query.
        panel()->showForWindowTitle(QStringLiteral("GuardedApp - Sign in"));
        QCoreApplication::processEvents();
        QVERIFY(panel()->isVisible());
        for (const auto& text : allLabelTexts()) {
            QVERIFY2(!text.contains(secretUser), qPrintable(text));
            QVERIFY2(!text.contains(secretHost), qPrintable(text));
            QVERIFY2(!text.contains(secretPass), qPrintable(text));
        }
        for (const auto& forbidden : {secretUser,
                                      secretHost,
                                      secretPass,
                                      QStringLiteral("userinfo4095"),
                                      QStringLiteral("secretpath4096"),
                                      QStringLiteral("secretquery4097")}) {
            searchEdit()->setText(forbidden);
            QVERIFY2(panel()->resultTitles().isEmpty(), qPrintable(forbidden));
        }
        // Unprotected host is still searchable.
        searchEdit()->setText(QStringLiteral("visible-host"));
        QCOMPARE(panel()->resultTitles(), QStringList{QStringLiteral("Ref Holder")});
        panel()->hidePanel();

        // 2. Vault-level protectUsername and protectUrl.
        database->metadata()->setProtectUsername(true);
        database->metadata()->setProtectUrl(true);
        panel()->showForWindowTitle(QStringLiteral("Unrelated Window"));
        QCoreApplication::processEvents();
        searchEdit()->setText(QStringLiteral("plain-user-4094"));
        QVERIFY(panel()->resultTitles().isEmpty());
        searchEdit()->setText(QStringLiteral("visible-host"));
        QVERIFY(panel()->resultTitles().isEmpty());
        searchEdit()->setText(QStringLiteral("Ref Holder"));
        QCOMPARE(panel()->resultTitles(), QStringList{QStringLiteral("Ref Holder")});
        for (const auto& text : allLabelTexts()) {
            QVERIFY2(!text.contains(QStringLiteral("plain-user-4094")), qPrintable(text));
            QVERIFY2(!text.contains(QStringLiteral("visible-host")), qPrintable(text));
        }
        panel()->hidePanel();
        database->metadata()->setProtectUsername(false);
        database->metadata()->setProtectUrl(false);

        // 3. Global GUI_HideUsernames hides usernames from both search and display.
        config()->set(Config::GUI_HideUsernames, true);
        const auto restoreHide = qScopeGuard([] { config()->set(Config::GUI_HideUsernames, false); });
        panel()->showForWindowTitle(QStringLiteral("Unrelated Window"));
        QCoreApplication::processEvents();
        searchEdit()->setText(QStringLiteral("plain-user-4094"));
        QVERIFY(panel()->resultTitles().isEmpty());
        searchEdit()->setText(QStringLiteral("Ref Holder"));
        QCOMPARE(panel()->resultTitles(), QStringList{QStringLiteral("Ref Holder")});
        for (const auto& text : allLabelTexts()) {
            QVERIFY2(!text.contains(QStringLiteral("plain-user-4094")), qPrintable(text));
        }
    }

    void severalMatchesForTheWindow()
    {
        const auto database = makeDatabase(QStringLiteral("Personal"));
        for (int i = 0; i < 11; ++i) {
            auto* entry = addEntry(database->rootGroup(), QString("GitHub %1").arg(i), QString("dev-%1").arg(i));
            entry->setPassword(QStringLiteral("fixture"));
            addAssociation(entry, QStringLiteral("GitHub*"), QString("{USERNAME}%1").arg(i));
        }
        addEntry(database->rootGroup(), "Somewhere else", "other");
        addTab(database);
        panel()->showForWindowTitle(QStringLiteral("GitHub - Sign in"));
        QCoreApplication::processEvents();
        QVERIFY(panel()->isVisible());
        // Up to nine accounts of one site; six are seen at once, whole, and the others by moving on.
        QCOMPARE(panel()->resultTitles().size(), 9);
        QVERIFY(!panel()->resultTitles().contains(QStringLiteral("Somewhere else")));
        const auto height = results()->visualRect(results()->model()->index(0, 0)).height();
        QCOMPARE(results()->height(), 6 * height);
        for (int i = 0; i < 8; ++i) {
            QTest::keyClick(searchEdit(), Qt::Key_Down);
        }
        QVERIFY(results()->viewport()->rect().contains(results()->visualRect(results()->currentIndex())));
        QCOMPARE(results()->chosenRow()->sequence,
                 QString(results()->chosenRow()->username).replace(QStringLiteral("dev-"), QStringLiteral("{USERNAME}")));
        QTest::keyClick(searchEdit(), Qt::Key_PageUp);
        QCOMPARE(results()->currentIndex().row(), 2);
    }

    void settingsRegistration()
    {
        struct Call
        {
            QKeySequence sequence;
            bool registerShortcut = false;
        };
        QList<Call> calls;
        QStringList failing;
        panel()->setGlobalShortcutRegistrar(
            [&calls, &failing](const QString&, const QKeySequence& sequence, bool reg, QString* error) {
                calls.append({sequence, reg});
                if (reg && failing.contains(sequence.toString())) {
                    if (error) {
                        *error = QStringLiteral("Shortcut is already in use");
                    }
                    return false;
                }
                return true;
            });
        const auto restoreRegistrar = qScopeGuard([this] {
            panel()->setGlobalShortcutRegistrar(
                [](const QString&, const QKeySequence&, bool, QString*) { return true; });
        });

        config()->set(Config::QuickAccess_Shortcut, QStringLiteral("Ctrl+Shift+Space"));
        config()->set(Config::QuickAccess_Enabled, false);
        calls.clear();

        ApplicationSettingsWidget settings;
        settings.loadSettings();
        settings.resize(900, 720);
        settings.show();
        QCoreApplication::processEvents();

        auto* enabled = settings.findChild<QCheckBox*>(QStringLiteral("qaflQuickAccessEnabled"));
        auto* shortcut = settings.findChild<ShortcutWidget*>(QStringLiteral("qaflQuickAccessShortcut"));
        auto* errorLabel = settings.findChild<QLabel*>(QStringLiteral("qaflQuickAccessError"));
        QVERIFY(enabled && shortcut && errorLabel);
        QVERIFY(settings.findChild<QWidget*>(QStringLiteral("qaflSectionQuickAccess"))->isAncestorOf(enabled));
        QVERIFY(settings.findChild<QWidget*>(QStringLiteral("qaflSectionQuickAccess"))->isAncestorOf(shortcut));
        QVERIFY(!enabled->isChecked());

        enabled->setChecked(true);
        QVERIFY(config()->get(Config::QuickAccess_Enabled).toBool());
        QVERIFY(std::any_of(calls.cbegin(), calls.cend(), [](const Call& call) {
            return call.registerShortcut && call.sequence == QKeySequence(QStringLiteral("Ctrl+Shift+Space"));
        }));

        enabled->setChecked(false);
        QVERIFY(!config()->get(Config::QuickAccess_Enabled).toBool());
        QVERIFY(std::any_of(calls.cbegin(), calls.cend(), [](const Call& call) { return !call.registerShortcut; }));

        failing << QStringLiteral("Ctrl+Shift+X");
        settings.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&settings));
        shortcut->setFocus();
        QTRY_VERIFY(shortcut->hasFocus());
        QTest::keyClick(shortcut, Qt::Key_X, Qt::ControlModifier | Qt::ShiftModifier);
        QTRY_VERIFY(errorLabel->isVisible());
        QCOMPARE(errorLabel->text(), QStringLiteral("Shortcut is already in use"));
        QCOMPARE(config()->get(Config::QuickAccess_Shortcut).toString(), QStringLiteral("Ctrl+Shift+Space"));
        QCOMPARE(shortcut->text(), QKeySequence(QStringLiteral("Ctrl+Shift+Space")).toString(QKeySequence::NativeText));

        failing << QStringLiteral("Ctrl+Shift+Space");
        enabled->setChecked(true);
        QTRY_VERIFY(errorLabel->isVisible());
        QVERIFY(!enabled->isChecked());
        QVERIFY(!config()->get(Config::QuickAccess_Enabled).toBool());

        failing.clear();
        enabled->setChecked(true);
        QVERIFY(config()->get(Config::QuickAccess_Enabled).toBool());
        QVERIFY(!errorLabel->isVisible());
        enabled->setChecked(false);
        settings.hide();
    }

    void cleanupTestCase()
    {
        if (panel() && panel()->isVisible()) {
            panel()->hidePanel();
        }
        if (m_window) {
            m_window->hide();
            delete m_window->findChild<MainWindowEventFilter*>(QString(), Qt::FindDirectChildrenOnly);
        }
        QCoreApplication::processEvents();
        m_window.reset();
    }

private:
    DatabaseWidget* addTab(const QSharedPointer<Database>& database)
    {
        database->markAsClean();
        const auto widget = new DatabaseWidget(database, m_tabs);
        m_tabs->addDatabaseTab(widget);
        return widget;
    }

    Qafl::QaflQuickAccess* panel() const
    {
        return m_window ? m_window->findChild<Qafl::QaflQuickAccess*>(QStringLiteral("qaflQuickAccess")) : nullptr;
    }

    QLineEdit* searchEdit() const
    {
        return panel() ? panel()->findChild<QLineEdit*>(QStringLiteral("qaflQuickSearch")) : nullptr;
    }

    QLabel* label(const QString& objectName) const
    {
        // Flush deferred deletions from the previous rebuild so lookups never return stale widgets.
        QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        return panel() ? panel()->findChild<QLabel*>(objectName) : nullptr;
    }

    QPushButton* button(const QString& objectName) const
    {
        QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        return panel() ? panel()->findChild<QPushButton*>(objectName) : nullptr;
    }

    Qafl::Quick::ResultList* results() const
    {
        return panel() ? panel()->findChild<Qafl::Quick::ResultList*>() : nullptr;
    }

    QList<Qafl::Quick::ActionRow*> shownActions() const
    {
        QList<Qafl::Quick::ActionRow*> shown;
        for (auto* row : panel()->findChildren<Qafl::Quick::ActionRow*>()) {
            if (row->isVisible()) {
                shown.append(row);
            }
        }
        return shown;
    }

    static QStringList names(const QList<Qafl::Quick::ActionRow*>& actions)
    {
        QStringList names;
        for (const auto* action : actions) {
            names.append(action->objectName());
        }
        return names;
    }

    QTemporaryDir m_configDir;
    std::unique_ptr<MainWindow> m_window;
    DatabaseTabWidget* m_tabs = nullptr;
    QUrl m_openedUrl;
};

int main(int argc, char** argv)
{
    Application app(argc, argv);
    Qafl::Test::applyScreenshotFont();
    app.setQuitOnLastWindowClosed(false);
    QLocale::setDefault(QLocale::c());
    TestQaflQuickAccess test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "TestQaflQuickAccess.moc"
