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
#include "gui/widgets/ShortcutWidget.h"
#include "keys/CompositeKey.h"
#include "keys/PasswordKey.h"

#include <QCheckBox>
#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QElapsedTimer>
#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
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
        auto* mark = panel()->findChild<QWidget*>(QStringLiteral("qaflQuickBrandMark"));
        QVERIFY(mark);
        QVERIFY(mark->width() > 0 && mark->width() == mark->height());

        QImage drawn(mark->size(), QImage::Format_ARGB32_Premultiplied);
        drawn.fill(Qt::transparent);
        mark->render(&drawn, {}, {}, QWidget::DrawChildren);

        QImage expected(mark->size(), QImage::Format_ARGB32_Premultiplied);
        expected.fill(Qt::transparent);
        {
            QPainter painter(&expected);
            icons()->applicationIcon().paint(&painter, QRect(QPoint(0, 0), mark->size()));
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
        QTest::keyClick(searchEdit(), Qt::Key_Tab);
        auto* first = button(QStringLiteral("qaflQuickCopyPasswordButton"));
        auto* second = button(QStringLiteral("qaflQuickCopyUsernameButton"));
        QVERIFY(first && second);
        QTRY_COMPARE(QApplication::focusWidget(), first);
        QTest::keyClick(first, Qt::Key_Right);
        QTRY_COMPARE(QApplication::focusWidget(), second);
        QTest::keyClick(second, Qt::Key_Backtab);
        QTRY_COMPARE(QApplication::focusWidget(), first);
        QTest::keyClick(first, Qt::Key_Backtab);
        QTRY_COMPARE(QApplication::focusWidget(), searchEdit());
        QTest::keyClick(searchEdit(), Qt::Key_Escape);
        QVERIFY(!panel()->isVisible());
    }

    void bestMatchShowsCardAndFillKeycap()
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

        auto* bestTitle = label(QStringLiteral("qaflQuickBestTitle"));
        QVERIFY(bestTitle);
        QCOMPARE(bestTitle->text(), QString("GitHub"));
        auto* fill = label(QStringLiteral("qaflQuickFillKeycap"));
        QVERIFY(fill && fill->isVisible());
        QCOMPARE(fill->text(), QStringLiteral("Enter"));
        auto* subtitle = label(QStringLiteral("qaflQuickBestSubtitle"));
        QVERIFY(subtitle);
        QVERIFY(subtitle->text().contains(QStringLiteral("developer")));
        QVERIFY(subtitle->text().contains(QStringLiteral("github.com")));
        const auto sections = sectionTexts();
        QVERIFY(std::any_of(sections.cbegin(), sections.cend(), [](const QString& text) {
            return text.startsWith(QStringLiteral("Best match"));
        }));
        QVERIFY(button(QStringLiteral("qaflQuickCopyPasswordButton")));
        QVERIFY(button(QStringLiteral("qaflQuickCopyUsernameButton")));
        QVERIFY(button(QStringLiteral("qaflQuickOpenSiteButton")));
        // Each chip's keycap sits inside the chip with room above and below, so its border never
        // runs along the chip's own border (desktop audit 2026-12, finding 18).
        for (const auto* name : {"qaflQuickCopyPasswordButton", "qaflQuickCopyUsernameButton", "qaflQuickOpenSiteButton"}) {
            auto* chip = button(QLatin1String(name));
            auto* cap = chip->findChild<QLabel*>(QStringLiteral("qaflQuickKeycap"));
            QVERIFY2(cap, name);
            QVERIFY2(cap->y() >= 3 && cap->geometry().bottom() <= chip->height() - 4,
                     qPrintable(QStringLiteral("%1: keycap y %2..%3 in a %4 px chip")
                                    .arg(QLatin1String(name))
                                    .arg(cap->y())
                                    .arg(cap->geometry().bottom())
                                    .arg(chip->height())));
        }
        QVERIFY(fill->height() < fill->parentWidget()->height());
        // Every action shows its whole label (the button holds a label and a keycap).
        for (const auto* name :
             {"qaflQuickCopyPasswordButton", "qaflQuickCopyUsernameButton", "qaflQuickOpenSiteButton"}) {
            auto* action = button(QString::fromLatin1(name));
            auto* text = action->findChild<QLabel*>(QStringLiteral("qaflQuickActionLabel"));
            QVERIFY2(text && text->width() >= text->sizeHint().width(), name);
        }
        QCOMPARE(panel()->selectedEntry(), entry);
        // Review aid: QAFL_SHOT_DIR=<dir> saves the panel as it looks.
        const auto shots = qEnvironmentVariable("QAFL_SHOT_DIR");
        if (!shots.isEmpty()) {
            QVERIFY(QDir().mkpath(shots));
            QVERIFY(panel()->grab().save(QDir(shots).filePath(QStringLiteral("quick-access.png"))));
        }
    }

    void conditionalButtonsAbsentWithoutTotpAndUrl()
    {
        const auto database = makeDatabase(QStringLiteral("Personal"));
        auto* entry = addEntry(database->rootGroup(), "Plain Notes Login", "plain-user");
        entry->setPassword("fixture-password");
        addAssociation(entry, "PlainApp", "{USERNAME}{TAB}{PASSWORD}{ENTER}");
        addTab(database);

        panel()->showForWindowTitle(QStringLiteral("PlainApp - Sign in"));
        QCoreApplication::processEvents();
        QVERIFY(panel()->isVisible());
        QVERIFY(button(QStringLiteral("qaflQuickCopyPasswordButton")));
        QVERIFY(button(QStringLiteral("qaflQuickCopyUsernameButton")));
        QVERIFY(!button(QStringLiteral("qaflQuickCopyCodeButton")));
        QVERIFY(!button(QStringLiteral("qaflQuickOpenSiteButton")));
        QCOMPARE(panel()->selectedEntry(), entry);
    }

    // An item with no password or username used to offer Copy password and Copy username anyway
    // (desktop audit, round 2). Chips now follow the fields the item has.
    void copyChipsOnlyForFieldsTheItemHas()
    {
        const auto database = makeDatabase(QStringLiteral("Personal"));
        auto* entry = addEntry(database->rootGroup(), "Code Only", QString());
        addAssociation(entry, "CodeApp", "{TOTP}{ENTER}");
        addTab(database);

        panel()->showForWindowTitle(QStringLiteral("CodeApp - Verify"));
        QCoreApplication::processEvents();
        QVERIFY(panel()->isVisible());
        QCOMPARE(panel()->selectedEntry(), entry);
        QVERIFY(!button(QStringLiteral("qaflQuickCopyPasswordButton")));
        QVERIFY(!button(QStringLiteral("qaflQuickCopyUsernameButton")));
    }

    // With nothing typed and no match for the window, the list is the items used most recently,
    // under "Recently used", and a title in another script lines up with the rest of the row.
    void recentItemsAndTitleAlignment()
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
        bool heading = false;
        for (auto* label : panel()->findChildren<QLabel*>()) {
            heading = heading || label->text() == QStringLiteral("Recently used");
        }
        QVERIFY(heading);
        for (auto* title : panel()->findChildren<QLabel*>(QStringLiteral("qaflQuickResultTitle"))) {
            QVERIFY(title->alignment() & Qt::AlignAbsolute);
            QVERIFY(title->alignment() & Qt::AlignLeft);
        }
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
        auto* vaults = label(QStringLiteral("qaflQuickVaults"));
        QVERIFY(vaults);
        QCOMPARE(vaults->text(), QStringLiteral("Personal \u00b7 Work"));

        searchEdit()->setText(QStringLiteral("cedar"));
        QCOMPARE(panel()->resultTitles(), QStringList{"Cedar Bank"});
        searchEdit()->setText(QStringLiteral("acme"));
        QCOMPARE(panel()->resultTitles(), QStringList{"Acme Mail"});
        searchEdit()->setText(QStringLiteral("gardener"));
        QCOMPARE(panel()->resultTitles(), QStringList{"Garden Planner"});
        QVERIFY(sectionTexts().contains(QStringLiteral("Results")));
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
            auto* toast = label(QStringLiteral("qaflQuickToast"));
            QVERIFY(toast && toast->isVisible());
            QCOMPARE(toast->text(), toastText);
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
        auto* noResults = label(QStringLiteral("qaflQuickNoResults"));
        QVERIFY(noResults);
        QVERIFY(noResults->text().contains(query));
        auto* create = button(QStringLiteral("qaflQuickCreateButton"));
        QVERIFY(create);
        create->click();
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

    void allLockedShowsUnlock()
    {
        auto* widget = new DatabaseWidget(QFINDTESTDATA("../data/RecycleBinWithData.kdbx"), m_tabs);
        m_tabs->addDatabaseTab(widget);
        QVERIFY(widget->isLocked());
        QCoreApplication::processEvents();

        panel()->showForWindowTitle(QStringLiteral("Unrelated Window"));
        QCoreApplication::processEvents();
        QVERIFY(panel()->isVisible());
        auto* unlockLabel = label(QStringLiteral("qaflQuickUnlockLabel"));
        QVERIFY(unlockLabel && unlockLabel->isVisible());
        QCOMPARE(unlockLabel->text(), QStringLiteral("Unlock a vault to search"));
        auto* unlock = button(QStringLiteral("qaflQuickUnlockButton"));
        QVERIFY(unlock);
        unlock->click();
        QVERIFY(!panel()->isVisible());
        auto* page = widget->currentWidget();
        QVERIFY(page);
        auto* field = page->findChild<PasswordWidget*>(QStringLiteral("editPassword"));
        QVERIFY(field);
        QTRY_VERIFY(field->hasFocus() || field->focusProxy()->hasFocus());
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

    void actionChipsStayWhileTyping()
    {
        const auto database = makeDatabase(QStringLiteral("Chips"));
        for (int i = 0; i < 3; ++i) {
            auto* entry = addEntry(database->rootGroup(), QString("Chip Portal %1").arg(i), QString("chip-%1").arg(i));
            entry->setUrl(QString("https://chip-%1.example").arg(i));
            entry->setPassword(QString("chip-fixture-%1").arg(i));
        }
        auto* plain = addEntry(database->rootGroup(), "Chip Notes", "chip-notes");
        plain->setPassword("chip-notes-fixture");
        addTab(database);
        QCoreApplication::processEvents();

        panel()->showForWindowTitle(QStringLiteral("Unrelated Window"));
        QCoreApplication::processEvents();
        QVERIFY(panel()->isVisible());

        // Typing on to another item that needs the same chips keeps the chips: building and
        // polishing them again on every keystroke was most of the time a keystroke took.
        searchEdit()->setText(QStringLiteral("chip portal 0"));
        const QPointer<QPushButton> copy = button(QStringLiteral("qaflQuickCopyPasswordButton"));
        const QPointer<QPushButton> site = button(QStringLiteral("qaflQuickOpenSiteButton"));
        QVERIFY(copy);
        QVERIFY(site);
        searchEdit()->setText(QStringLiteral("chip portal 1"));
        QCOMPARE(panel()->selectedEntry()->title(), QStringLiteral("Chip Portal 1"));
        QVERIFY2(copy && button(QStringLiteral("qaflQuickCopyPasswordButton")) == copy.data(),
                 "typing built the Copy password chip again");
        QVERIFY2(site && button(QStringLiteral("qaflQuickOpenSiteButton")) == site.data(),
                 "typing built the Open site chip again");
        QVERIFY(copy->isVisibleTo(panel()));
        QCOMPARE(panel()->findChildren<QPushButton*>(QStringLiteral("qaflQuickCopyPasswordButton")).size(), 1);

        // An item that needs other chips gets its own, with none left over from the last item.
        searchEdit()->setText(QStringLiteral("chip notes"));
        QCOMPARE(panel()->selectedEntry(), plain);
        QVERIFY(button(QStringLiteral("qaflQuickCopyPasswordButton")));
        QVERIFY(!button(QStringLiteral("qaflQuickOpenSiteButton")));
        QVERIFY(!site);
        QCOMPARE(panel()->findChildren<QPushButton*>(QStringLiteral("qaflQuickCopyPasswordButton")).size(), 1);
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
        auto* brand = panel()->findChild<QWidget*>(QStringLiteral("qaflQuickBrandMark"));
        QVERIFY(brand);
        QVERIFY(brand->mapToGlobal(QPoint(0, 0)).x() > searchEdit()->mapToGlobal(QPoint(0, 0)).x());
        for (const auto* keycap : panel()->findChildren<QLabel*>()) {
            if (keycap->property("qaflKeycap").toBool()) {
                QCOMPARE(keycap->layoutDirection(), Qt::LeftToRight);
            }
        }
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
            for (const auto& title : panel()->resultTitles()) {
                for (const auto& secret : secrets) {
                    QVERIFY2(!title.contains(secret), qPrintable(title));
                }
            }
        };

        panel()->showForWindowTitle(QStringLiteral("SecretApp - Sign in"));
        QCoreApplication::processEvents();
        assertClean();
        searchEdit()->setText(entry->title());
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

    void bestCardSelectionAndEmptyUsername()
    {
        const auto database = makeDatabase(QStringLiteral("Personal"));
        auto* best = addEntry(database->rootGroup(), QStringLiteral("GitHub"), QStringLiteral("dev"));
        best->setPassword(QStringLiteral("pass-1"));
        best->setUrl(QStringLiteral("https://github.com/login"));
        addAssociation(best, QStringLiteral("GitHub"), QStringLiteral("{USERNAME}{TAB}{PASSWORD}{ENTER}"));

        auto* second = addEntry(database->rootGroup(), QStringLiteral("No Username Entry"), QString());
        second->setPassword(QStringLiteral("pass-2"));
        // Best-match mode lists only items that match the window, so the second item matches too.
        addAssociation(second, QStringLiteral("GitHub*"), QStringLiteral("{PASSWORD}{ENTER}"));
        addTab(database);

        panel()->showForWindowTitle(QStringLiteral("GitHub - Sign in"));
        QCoreApplication::processEvents();
        QVERIFY(panel()->isVisible());

        QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        auto* bestCard = panel()->findChild<QFrame*>(QStringLiteral("qaflQuickBestCard"));
        QVERIFY(bestCard);
        QCOMPARE(bestCard->property("qaflQuickSelected").toBool(), true);
        QVERIFY(label(QStringLiteral("qaflQuickFillKeycap")));

        // Empty username row omits qaflQuickResultUsername so the title stays vertically centered.
        auto* secondRow = panel()->findChild<QFrame*>(QStringLiteral("qaflQuickRow"));
        QVERIFY(secondRow);
        QVERIFY(!secondRow->findChild<QLabel*>(QStringLiteral("qaflQuickResultUsername")));
        auto* rowTitle = secondRow->findChild<QLabel*>(QStringLiteral("qaflQuickResultTitle"));
        QVERIFY(rowTitle);
        QVERIFY(qAbs(rowTitle->geometry().center().y() - secondRow->rect().center().y()) <= 2);

        // Rows follow the main list: density row height and the list icon tile size.
        QCOMPARE(secondRow->height(), Qafl::Metrics::listRowHeight());
        QCOMPARE(bestCard->height(), Qafl::Metrics::listRowHeight());
        auto* tile = secondRow->findChild<QLabel*>(QStringLiteral("qaflQuickTile"));
        QVERIFY(tile);
        QCOMPARE(tile->width(), Qafl::Metrics::listIconTileSize());
        QVERIFY(bestCard->findChild<QLabel*>(QStringLiteral("qaflQuickTotpIndicator")) == nullptr
                || best->hasValidTotp());

        // Arrowing down clears the highlight and Fill [Enter] hint on the best-match card.
        QTest::keyClick(searchEdit(), Qt::Key_Down);
        QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QCOMPARE(panel()->selectedEntry(), second);
        bestCard = panel()->findChild<QFrame*>(QStringLiteral("qaflQuickBestCard"));
        secondRow = panel()->findChild<QFrame*>(QStringLiteral("qaflQuickRow"));
        QVERIFY(bestCard && secondRow);
        QCOMPARE(bestCard->property("qaflQuickSelected").toBool(), false);
        QVERIFY(!label(QStringLiteral("qaflQuickFillKeycap")));
        QVERIFY(!label(QStringLiteral("qaflQuickFillText")));
        QCOMPARE(secondRow->property("qaflQuickSelected").toBool(), true);

        // Arrowing back up restores selection on the best-match card.
        QTest::keyClick(searchEdit(), Qt::Key_Up);
        QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QCOMPARE(panel()->selectedEntry(), best);
        bestCard = panel()->findChild<QFrame*>(QStringLiteral("qaflQuickBestCard"));
        QVERIFY(bestCard);
        QCOMPARE(bestCard->property("qaflQuickSelected").toBool(), true);
        QVERIFY(label(QStringLiteral("qaflQuickFillKeycap")));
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

    QStringList sectionTexts() const
    {
        QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        QStringList texts;
        if (!panel()) {
            return texts;
        }
        for (auto* section : panel()->findChildren<QLabel*>(QStringLiteral("qaflQuickSection"))) {
            texts.append(section->text());
        }
        return texts;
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
