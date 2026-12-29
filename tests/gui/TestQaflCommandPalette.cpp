/*
 *  Copyright (C) 2026 Qafl contributors
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 2 or (at your option)
 *  version 3 of the License.
 */

#include "config-keepassx.h"
#include "core/Config.h"
#include "core/Entry.h"
#include "core/EntryAttributes.h"
#include "core/Translator.h"
#include "core/Totp.h"
#include "crypto/Crypto.h"
#include "QaflPerfBudget.h"
#include "QaflScreenshotFont.h"
#include "gui/Application.h"
#include "gui/Clipboard.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/MainWindow.h"
#include "gui/PasswordWidget.h"
#include "gui/entry/EntryView.h"
#include "gui/group/GroupView.h"
#include "gui/qafl/shell/QaflCommandPalette.h"
#include "gui/qafl/shell/QaflIsland.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "keys/CompositeKey.h"
#include "keys/PasswordKey.h"

#include <QAccessible>
#include <QAction>
#include <QClipboard>
#include <QDesktopServices>
#include <QDir>
#include <QElapsedTimer>
#include <QFrame>
#include <QGraphicsEffect>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QPainter>
#include <QPushButton>
#include <QScopeGuard>
#include <QShortcut>
#include <QSignalSpy>
#include <QStatusBar>
#include <QTemporaryDir>
#include <QTest>
#include <QTimeZone>
#include <QTranslator>
#include <QUrl>

#include <algorithm>
#include <memory>

namespace
{
    QSharedPointer<Database> makeDatabase()
    {
        auto database = QSharedPointer<Database>::create();
        auto key = QSharedPointer<CompositeKey>::create();
        key->addKey(QSharedPointer<PasswordKey>::create("palette-fixture"));
        database->setKey(key, false, false, false);
        database->rootGroup()->setName("Personal");
        return database;
    }

    Group* addGroup(Group* parent, const QString& name)
    {
        auto group = new Group;
        group->setName(name);
        group->setParent(parent);
        return group;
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

    void setModified(Entry* entry, int day)
    {
        auto time = entry->timeInfo();
        time.setLastModificationTime(QDateTime(QDate(2026, 1, day), QTime(12, 0), QTimeZone::utc()));
        entry->setTimeInfo(time);
    }
} // namespace

class TestQaflCommandPalette : public QObject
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
        Application::bootstrap("en_US");
        kpxcApp->applyTheme();
        Qafl::Settings::setListStyle(Qafl::Settings::ListStyle::Cards);
        m_window = std::make_unique<MainWindow>();
        if (qEnvironmentVariableIsSet("QAFL_SHOT_DIR")) {
            m_window->setAllowScreenCapture(true);
        }
        m_window->resize(1160, 780);
        m_window->show();
        m_window->activateWindow();
        QApplication::setActiveWindow(m_window.get());
        m_tabs = m_window->findChild<DatabaseTabWidget*>();
        QVERIFY(m_tabs);
        QVERIFY(QTest::qWaitForWindowActive(m_window.get()));
    }

    void cleanup()
    {
        if (palette() && palette()->isVisible()) {
            QTest::keyClick(search(), Qt::Key_Escape);
        }
        if (search() && !search()->text().isEmpty()) {
            QTest::keyClick(search(), Qt::Key_Escape);
            search()->clear();
        }
        while (m_tabs->count() > 0) {
            auto database = qobject_cast<DatabaseWidget*>(m_tabs->widget(0));
            if (database->isEntryEditActive() || database->isGroupEditActive()) {
                QMetaObject::invokeMethod(database->currentWidget(), "cancel", Qt::DirectConnection);
            }
            database->database()->markAsClean();
            QVERIFY(m_tabs->closeDatabaseTab(0));
        }
        clipboard()->clearCopiedText();
        m_window->statusBar()->clearMessage();
    }

    void shortcutAndFocus()
    {
        auto widget = addTab(makeDatabase());
        addEntry(widget->database()->rootGroup(), "Cedar Health Portal", "alex.morgan");
        widget->groupView()->setFocus();
        QCOMPARE(QApplication::focusWidget(), widget->groupView());

        // Ctrl+F focuses the top-bar search field without popping open while empty.
        QTest::keyClick(widget->groupView(), Qt::Key_F, Qt::ControlModifier);
        QTRY_COMPARE(QApplication::focusWidget(), search());
        QVERIFY(palette());
        QVERIFY(!palette()->isVisible());

        // Typing opens the popover directly under the search field, same width, no QGraphicsDropShadowEffect.
        QTest::keyClicks(search(), "ced");
        QVERIFY(palette()->isVisible());
        QVERIFY(!palette()->graphicsEffect());
        QVERIFY(card() && !card()->graphicsEffect());
        QCOMPARE(card()->width(), search()->width());
        QCOMPARE(card()->mapToGlobal(QPoint(0, 0)).x(), search()->mapToGlobal(QPoint(0, 0)).x());
        QVERIFY(card()->mapToGlobal(QPoint(0, 0)).y() >= search()->mapToGlobal(QPoint(0, search()->height())).y());
        QVERIFY(!search()->accessibleName().isEmpty());
        QVERIFY(!results()->accessibleName().isEmpty());

        // First Esc closes the popover while keeping the query and focus in the field.
        QTest::keyClick(search(), Qt::Key_Escape);
        QVERIFY(!palette()->isVisible());
        QCOMPARE(search()->text(), QString("ced"));
        QCOMPARE(QApplication::focusWidget(), search());
        QCOMPARE(results()->model()->rowCount(), 0);

        // Second Esc clears the field.
        QTest::keyClick(search(), Qt::Key_Escape);
        QVERIFY(!palette()->isVisible());
        QVERIFY(search()->text().isEmpty());

        // Ctrl+K focuses the top-bar field and opens the popover with Favorites/Recent when empty.
        widget->groupView()->setFocus();
        QVERIFY(openPalette());
        QTRY_COMPARE(QApplication::focusWidget(), search());
        QCOMPARE(card()->width(), search()->width());

        // Clicking outside dismisses the popover.
        QTest::mouseClick(m_window.get(), Qt::LeftButton, Qt::NoModifier, QPoint(4, 60));
        QVERIFY(!palette()->isVisible());

        // Second Ctrl+K toggles the popover closed.
        QVERIFY(openPalette());
        QTest::keyClick(search(), Qt::Key_K, Qt::ControlModifier);
        QVERIFY(!palette()->isVisible());

        const auto shortcut = m_window->findChild<QShortcut*>("qaflCommandPaletteShortcut");
        QVERIFY(shortcut);
        QCOMPARE(shortcut->context(), Qt::ApplicationShortcut);
        QCOMPARE(shortcut->key(), QKeySequence(Qt::CTRL | Qt::Key_K));
        auto settings = m_window->findChild<QAction*>("actionSettings");
        const auto assigned = settings->shortcuts();
        settings->setShortcut(shortcut->key());
        QVERIFY(!shortcut->isEnabled());
        settings->setShortcuts(assigned);
        QVERIFY(shortcut->isEnabled());
        QTest::keyClick(widget->groupView(), Qt::Key_Space, Qt::ControlModifier);
        QVERIFY(!palette()->isVisible());

        {
            QWidget otherWindow;
            otherWindow.show();
            otherWindow.activateWindow();
            QApplication::setActiveWindow(&otherWindow);
            QTest::keyClick(&otherWindow, Qt::Key_K, Qt::ControlModifier);
            QVERIFY(!palette()->isVisible());
            otherWindow.hide();
        }
        QCoreApplication::processEvents();
        activateMainWindow();
    }

    void rankingAndSecretRoles()
    {
        const auto database = makeDatabase();
        auto group = addGroup(database->rootGroup(), "Work");
        addEntry(group, "Graph Hub");
        auto github = addEntry(group, "GitHub", "developer");
        github->setUrl("https://github.com/qafl/repo");
        addEntry(group, QStringLiteral("Caf\u00e9"));
        const auto arabic = QStringLiteral("\u0623\u064e\u062d\u0652\u0645\u064e\u062f");
        addEntry(group, arabic);
        const auto variant = QStringLiteral("\u0622\u0644\u0649\u0629 \u0625\u0633\u0645");
        addEntry(group, variant);
        auto host = addEntry(group, "Portal");
        // Keep the referenced UUID deterministic so random hex digits cannot match test queries like "cafe" or totpCode.
        host->setUuid(QUuid(QStringLiteral("{bbbbbbbb-bbbb-4bbb-8bbb-bbbbbbbbbbbb}")));
        host->setUrl("https://userinfo@granite.example/pathonly?apikey=queryonly");
        host->setTags("Operations; Green");
        const QString privateToken = "zz-private-only-81402";
        host->setPassword(privateToken);
        host->setNotes(privateToken);
        host->attributes()->set("Private", privateToken, true);
        const QString protectedDefault = "zz-default-visible-92513";
        auto protectedEntry = addEntry(group, "Vault item");
        protectedEntry->attributes()->set(EntryAttributes::TitleKey, protectedDefault, true);
        protectedEntry->attributes()->set(EntryAttributes::UserNameKey, protectedDefault, true);
        protectedEntry->attributes()->set(EntryAttributes::URLKey, "https://" + protectedDefault + ".example", true);
        const auto totpSeed = QStringLiteral("JBSWY3DPEHPK3PXP");
        host->setTotp(Totp::createSettings(totpSeed));
        const auto totpCode = host->totp();
        QVERIFY(!totpCode.isEmpty());
        const auto reference = QStringLiteral("{REF:P@I:%1}").arg(host->uuid().toString(QUuid::Id128));
        addEntry(group, "Linked item", reference);
        const auto recycleItem = addEntry(addGroup(database->rootGroup(), "Deleted group"), "recycled-pony");
        database->recycleGroup(recycleItem->group());
        const auto other = makeDatabase();
        addEntry(other->rootGroup(), "other-tab-only");
        addTab(other);
        addTab(database);
        QVERIFY(openPalette());

        search()->setText("GH");
        auto* resultView = results();
        QVERIFY(resultView);
        QCOMPARE(itemTitles(), QStringList({"GitHub", "Graph Hub"}));
        QCOMPARE(titles(), QStringList({"GitHub", "Graph Hub", "Emergency sheet…",
                                        QStringLiteral("New item named “GH”"), "Show all 2 matching items"}));
        auto model = resultView->model();
        for (int row = 0; row < model->rowCount(); ++row) {
            const auto index = model->index(row, 0);
            if (index.flags().testFlag(Qt::ItemIsSelectable)) {
                const auto decoration = index.data(Qt::DecorationRole);
                QVERIFY2(!decoration.value<QIcon>().isNull() || !decoration.value<QPixmap>().isNull(),
                         qPrintable(index.data().toString()));
            }
        }
        const auto firstResult = resultView->currentIndex();
        QCOMPARE(firstResult.data(Qt::AccessibleTextRole).toString(), QString("GitHub, developer, github.com"));
        auto accessible = QAccessible::queryAccessibleInterface(resultView);
        QVERIFY(accessible);
        QCOMPARE(accessible->role(), QAccessible::List);
        QVERIFY(accessible->tableInterface());
        auto resultAccessible = accessible->tableInterface()->cellAt(firstResult.row(), 0);
        QVERIFY(resultAccessible);
        QCOMPARE(resultAccessible->role(), QAccessible::ListItem);
        QCOMPARE(resultAccessible->text(QAccessible::Name), firstResult.data(Qt::AccessibleTextRole).toString());
        QVERIFY(!model->flags(model->index(0, 0)).testFlag(Qt::ItemIsSelectable));

        search()->setText("cafe");
        QCOMPARE(itemTitles(), QStringList({QStringLiteral("Caf\u00e9")}));
        search()->setText(QStringLiteral("\u0627\u062d\u0645\u062f"));
        QCOMPARE(itemTitles(), QStringList({arabic}));
        search()->setText(QStringLiteral("\u0627\u0644\u064a\u0647 \u0627\u0633\u0645"));
        QCOMPARE(itemTitles(), QStringList({variant}));
        for (const auto& query : {"granite", "operations", "developer"}) {
            search()->setText(query);
            QCOMPARE(itemTitles(), QStringList({query == QByteArrayLiteral("developer") ? "GitHub" : "Portal"}));
        }

        const QStringList secrets{privateToken, protectedDefault, totpSeed, totpCode};
        const auto assertNoSecretsInPopover = [&] {
            for (int row = 0; row < model->rowCount(); ++row) {
                const auto index = model->index(row, 0);
                for (int role = Qt::DisplayRole; role <= Qt::UserRole + 255; ++role) {
                    const auto value = index.data(role).toString();
                    for (const auto& secret : secrets) {
                        QVERIFY2(!value.contains(secret), qPrintable(value));
                    }
                }
            }
            for (const QWidget* widget : palette()->findChildren<QWidget*>()) {
                for (const auto& secret : secrets) {
                    QVERIFY(!widget->toolTip().contains(secret));
                    QVERIFY(!widget->accessibleName().contains(secret));
                    if (const auto* label = qobject_cast<const QLabel*>(widget)) {
                        QVERIFY(!label->text().contains(secret));
                    }
                }
            }
        };

        // Matching the entry that owns every planted secret must never leak any secret.
        search()->setText("Portal");
        QCOMPARE(itemTitles(), QStringList({"Portal"}));
        assertNoSecretsInPopover();

        // None of the forbidden tokens may match any item.
        for (const auto& forbidden : {privateToken, protectedDefault, totpSeed, totpCode, QString("pathonly"),
                                      QString("userinfo"), QString("queryonly"), QString("recycled-pony"),
                                      QString("other-tab-only"), QString("Personal / Work")}) {
            search()->setText(forbidden);
            QVERIFY2(itemTitles().isEmpty(), qPrintable(forbidden));
        }

        search()->clear();
        assertNoSecretsInPopover();
        for (int row = 0; row < model->rowCount(); ++row) {
            const auto index = model->index(row, 0);
            if (index.flags().testFlag(Qt::ItemIsSelectable)) {
                const auto decoration = index.data(Qt::DecorationRole);
                QVERIFY2(!decoration.value<QIcon>().isNull() || !decoration.value<QPixmap>().isNull(),
                         qPrintable(index.data().toString()));
            }
        }

        m_tabs->setCurrentIndex(0);
        QVERIFY(!palette()->isVisible());
        QCOMPARE(model->rowCount(), 0);
        QVERIFY(openPalette());
        search()->setText("other-tab-only");
        QCOMPARE(itemTitles(), QStringList({"other-tab-only"}));

        QTest::keyClick(search(), Qt::Key_Escape);
        other->metadata()->setProtectTitle(true);
        QVERIFY(openPalette());
        search()->setText("other-tab-only");
        QVERIFY(itemTitles().isEmpty());
    }

    void newItemNamedAndShowAll()
    {
        auto database = makeDatabase();
        auto group = addGroup(database->rootGroup(), "Accounts");
        for (int i = 1; i <= 8; ++i) {
            auto entry = addEntry(group, QString("Cedar Service %1").arg(i), QString("user%1").arg(i));
            entry->setUrl(QString("https://cedar%1.example").arg(i));
            setModified(entry, i);
        }
        auto widget = addTab(database);
        QTest::keyClick(widget->groupView(), Qt::Key_F, Qt::ControlModifier);
        QTRY_COMPARE(QApplication::focusWidget(), search());

        QTest::keyClicks(search(), "Cedar");
        QVERIFY(palette()->isVisible());
        // Up to 6 rows in "Items", plus "New item named ..." in "Actions" and "Show all 8 matching items".
        QCOMPARE(itemTitles().size(), 6);
        QVERIFY(titles().contains(QStringLiteral("New item named “Cedar”")));
        QVERIFY(titles().contains(QStringLiteral("Show all 8 matching items")));

        // Pressing Enter on "Show all 8 matching items" applies the normal list search.
        QTest::keyClick(search(), Qt::Key_End);
        QCOMPARE(results()->currentIndex().data().toString(), QStringLiteral("Show all 8 matching items"));
        QTest::keyClick(search(), Qt::Key_Return);
        QVERIFY(!palette()->isVisible());
        QVERIFY(widget->isSearchActive());
        QCOMPARE(widget->getCurrentSearch(), QString("Cedar"));
        QCOMPARE(widget->entryView()->model()->rowCount(), 8);

        // Esc clears the applied list search.
        QTest::keyClick(search(), Qt::Key_Escape);
        QVERIFY(!widget->isSearchActive());
        QVERIFY(search()->text().isEmpty());

        // Pressing Return when the popover is closed applies the normal list search.
        QTest::keyClicks(search(), "title:Cedar");
        QVERIFY(palette()->isVisible());
        QTest::keyClick(search(), Qt::Key_Escape);
        QVERIFY(!palette()->isVisible());
        QTest::keyClick(search(), Qt::Key_Return);
        QVERIFY(widget->isSearchActive());
        QCOMPARE(widget->getCurrentSearch(), QString("title:Cedar"));
        QCOMPARE(widget->entryView()->model()->rowCount(), 8);
        QTest::keyClick(search(), Qt::Key_Escape);
        QVERIFY(!widget->isSearchActive());
        QVERIFY(search()->text().isEmpty());

        // "New item named "<query>"" opens the inline new-entry card with the title prefilled.
        QTest::keyClicks(search(), "Brand New Login");
        QVERIFY(palette()->isVisible());
        QVERIFY(itemTitles().isEmpty());
        QCOMPARE(results()->currentIndex().data().toString(), QStringLiteral("New item named “Brand New Login”"));
        QTest::keyClick(search(), Qt::Key_Return);
        QVERIFY(!palette()->isVisible());
        QTRY_VERIFY(widget->isEntryEditActive());
        QCOMPARE(widget->currentMode(), DatabaseWidget::Mode::ViewMode);
        auto* titleEdit = widget->findChild<QLineEdit*>("qaflEditTitle");
        auto* cancelButton = widget->findChild<QPushButton*>("qaflEditCancel");
        QVERIFY(titleEdit && cancelButton);
        QCOMPARE(titleEdit->text(), QStringLiteral("Brand New Login"));
        cancelButton->click();
        QTRY_VERIFY(!widget->isEntryEditActive());
        QCOMPARE(widget->currentMode(), DatabaseWidget::Mode::ViewMode);
    }

    void recentAndKeyboard()
    {
        auto database = makeDatabase();
        auto group = addGroup(database->rootGroup(), "Work");
        auto favorite = addEntry(group, "Pinned credential");
        favorite->setTags("fAvOrItE");
        setModified(favorite, 1);
        for (int i = 2; i <= 12; ++i) {
            auto entry = addEntry(group, QString("Credential %1").arg(i, 2, 10, QLatin1Char('0')));
            setModified(entry, i);
        }
        auto widget = addTab(database);
        widget->search("Credential");
        QVERIFY(widget->isSearchActive());
        search()->clear();
        QVERIFY(openPalette());
        QCOMPARE(titles().mid(0, 9), QStringList({"Pinned credential", "Credential 12", "Credential 11",
                                                  "Credential 10", "Credential 09", "Credential 08",
                                                  "Credential 07", "Credential 06", "Credential 05"}));
        QVERIFY(!titles().contains("Credential 04"));
        auto current = [this] { return results()->currentIndex().data().toString(); };
        QCOMPARE(current(), QString("Pinned credential"));
        QTest::keyClick(search(), Qt::Key_Down);
        QCOMPARE(current(), QString("Credential 12"));
        QTest::keyClick(search(), Qt::Key_Up);
        QCOMPARE(current(), QString("Pinned credential"));
        QTest::keyClick(search(), Qt::Key_End);
        QCOMPARE(current(), QString("Switch list style to Columns"));
        QTest::keyClick(search(), Qt::Key_Home);
        QCOMPARE(current(), QString("Pinned credential"));
        QTest::keyClick(search(), Qt::Key_Return);
        QVERIFY(!palette()->isVisible());
        QVERIFY(!widget->isSearchActive());
        QCOMPARE(widget->currentGroup(), group);
        QCOMPARE(widget->currentSelectedEntry(), favorite);
        QCOMPARE(QApplication::focusWidget(), widget->entryView());
    }

    void copyAndOpenUrl()
    {
        const auto database = makeDatabase();
        auto group = addGroup(database->rootGroup(), "Accounts");
        auto entry = addEntry(group, "Sample login", "fixture-user");
        entry->setPassword("fixture-copy-password");
        entry->setUrl("https://palette.example/");
        auto withoutTotp = addEntry(group, "No token configured");
        entry->setTotp(Totp::createSettings("JBSWY3DPEHPK3PXP", 6, 86400));
        QVERIFY(entry->hasValidTotp());
        auto widget = addTab(database);
        config()->set(Config::Security_ClearClipboard, true);
        config()->set(Config::Security_ClearClipboardTimeout, 10);
        QSignalSpy countdown(clipboard(), &Clipboard::updateCountdown);
        QVERIFY(openPalette());
        search()->setText(withoutTotp->title());
        QTest::keyClick(search(), Qt::Key_T, Qt::ControlModifier);
        QVERIFY(palette()->isVisible());
        QVERIFY(countdown.isEmpty());

        const auto verifyCopy = [&](Qt::Key key, const QString& expected, const QString& message)
        {
            QVERIFY(palette()->isVisible() || openPalette());
            search()->setText(entry->title());
            const int previous = countdown.size();
            QTest::keyClick(search(), key, Qt::ControlModifier);
            QVERIFY(!palette()->isVisible());
            QCOMPARE(widget->currentSelectedEntry(), entry);
            QVERIFY(countdown.size() > previous);
            QCOMPARE(clipboard()->secondsToClear(), 10);
            // The message slides out of the logo, not over the list; how long it stays is the bar under it.
            const auto island = m_window->findChild<Qafl::Shell::Island*>("qaflIsland");
            QVERIFY(island && island->isTalking());
            QCOMPARE(island->kind(), Qafl::Shell::Island::Kind::Copied);
            QCOMPARE(island->text(), message);
            const auto toast = m_window->findChild<QLabel*>("qaflToast");
            QVERIFY(!toast || !toast->isVisible());
            if (QGuiApplication::platformName() == "offscreen") {
                // Windows native clipboard content can be inaccessible to test processes in the sandbox.
                QVERIFY(QApplication::clipboard()->text() == expected);
            }
        };
        verifyCopy(Qt::Key_B, entry->username(), QStringLiteral("Username copied"));
        verifyCopy(Qt::Key_C, entry->password(), QStringLiteral("Password copied"));
        verifyCopy(Qt::Key_U, entry->url(), QStringLiteral("Website copied"));
        verifyCopy(Qt::Key_T, entry->totp(), QStringLiteral("One-time code copied"));

        QDesktopServices::setUrlHandler("https", this, "captureUrl");
        const auto restore = qScopeGuard([] { QDesktopServices::unsetUrlHandler("https"); });
        QSignalSpy triggered(m_window->findChild<QAction*>("actionEntryOpenUrl"), &QAction::triggered);
        QVERIFY(openPalette());
        search()->setText(entry->title());
        QTest::keyClick(search(), Qt::Key_Return, Qt::ShiftModifier);
        QVERIFY(!palette()->isVisible());
        QCOMPARE(triggered.size(), 1);
        QCOMPARE(m_openedUrl, QUrl(entry->url()));
    }

    void inlineCopyActions()
    {
        const auto database = makeDatabase();
        auto* entry = addEntry(database->rootGroup(), "Inline copy fixture");
        entry->setPassword("fixture-inline-copy");
        entry->setTotp(Totp::createSettings("JBSWY3DPEHPK3PXP"));
        addTab(database);
        config()->set(Config::Security_ClearClipboard, true);
        config()->set(Config::Security_ClearClipboardTimeout, 10);

        const auto verifyClick = [&](int trailingInset, const QString& text) {
            QVERIFY(openPalette());
            search()->setText(entry->title());
            auto* view = results();
            const auto item = view->currentIndex();
            QCOMPARE(item.data().toString(), entry->title());
            const auto row = view->visualRect(item);
            const QPoint target(row.right() - trailingInset, row.center().y());
            QVERIFY(view->viewport()->rect().contains(target));
            QTest::mouseClick(view->viewport(), Qt::LeftButton, Qt::NoModifier, target);
            QVERIFY(!palette()->isVisible());
            QCOMPARE(clipboard()->secondsToClear(), 10);
            if (QGuiApplication::platformName() == "offscreen") {
                QCOMPARE(QApplication::clipboard()->text(), text);
            }
            clipboard()->clearCopiedText();
        };
        verifyClick(62, entry->password());
        verifyClick(30, entry->totp());
    }

    void smartPasteAndCommandKeywords()
    {
        const auto database = makeDatabase();
        auto* entry = addEntry(database->rootGroup(), "Paste target");
        auto* widget = addTab(database);
        QVERIFY(openPalette());
        for (const auto* keyword : {"safety", "theme", "arabic", "backup", "lock", "gen"}) {
            search()->setText(QLatin1String(keyword));
            QVERIFY(results()->currentIndex().isValid());
            QVERIFY(!results()->currentIndex().data().toString().startsWith("New item named"));
        }

        search()->setText("otpauth://totp/Fixture?secret=JBSWY3DPEHPK3PXP");
        QVERIFY(search()->text().isEmpty());
        QCOMPARE(results()->model()->index(0, 0).data().toString(), QStringLiteral("Attach one-time code to an item…"));
        QTest::keyClick(search(), Qt::Key_Return);
        QCOMPARE(results()->currentIndex().data().toString(), entry->title());
        QTest::keyClick(search(), Qt::Key_Return);
        QVERIFY(entry->hasValidTotp());
        QVERIFY(!palette()->isVisible());

        QVERIFY(openPalette());
        search()->setText("https://example.test/login");
        QCOMPARE(results()->model()->index(0, 0).data().toString(), QStringLiteral("Create login for example.test"));
        QTest::keyClick(search(), Qt::Key_Return);
        QTRY_VERIFY(widget->isEntryEditActive());
        auto* title = widget->findChild<QLineEdit*>("qaflEditTitle");
        auto* cancelButton = widget->findChild<QPushButton*>("qaflEditCancel");
        QVERIFY(title && cancelButton);
        QCOMPARE(title->text(), QStringLiteral("example.test"));
        cancelButton->click();
        QTRY_VERIFY(!widget->isEntryEditActive());
    }

    void everyActionReachable()
    {
        // Spec 2.2: every action is reachable from the palette with its shortcut shown.
        const auto database = makeDatabase();
        addEntry(database->rootGroup(), "Github");
        addTab(database);
        QVERIFY(openPalette());

        const auto shortcutFor = [this](const QString& title) {
            const auto model = results()->model();
            for (int row = 0; row < model->rowCount(); ++row) {
                const auto index = model->index(row, 0);
                if (index.data().toString() == title) {
                    return index.data(Qt::UserRole + 3).toString();
                }
            }
            return QStringLiteral("<missing>");
        };

        search()->setText("export");
        QVERIFY(titles().contains(QStringLiteral("Export as CSV…")));
        QVERIFY(titles().contains(QStringLiteral("Export as XML…")));

        search()->setText("save");
        const auto saveAction = m_window->findChild<QAction*>("actionDatabaseSave");
        QVERIFY(saveAction);
        if (saveAction->isEnabled()) {
            QCOMPARE(shortcutFor(QStringLiteral("Save vault")), saveAction->shortcut().toString(QKeySequence::NativeText));
        }

        search()->setText("new folder");
        QVERIFY(titles().contains(QStringLiteral("New folder")));

        search()->setText("zoom");
        QVERIFY(!shortcutFor(QStringLiteral("Zoom 110%")).isEmpty());
        QVERIFY(shortcutFor(QStringLiteral("Zoom 110%")) != QStringLiteral("<missing>"));

        // Loose subsequence hits from the long tail stay out of a plain item search.
        search()->setText("gb");
        for (const auto& title : titles()) {
            QVERIFY2(!title.startsWith(QStringLiteral("Merge")) && !title.startsWith(QStringLiteral("Empty")),
                     qPrintable(title));
        }
        // Command mode still matches them loosely.
        search()->setText(">mrgvlt");
        QVERIFY(titles().contains(QStringLiteral("Merge from another vault…")));
        QTest::keyClick(search(), Qt::Key_Escape);
    }

    void actionsAndLockedDatabase()
    {
        QVERIFY(!search()->isVisible());
        QVERIFY(openPalette());
        QTRY_VERIFY(search()->hasFocus());
        QStringList expected{"Password generator", "Settings", "Open vault", "Import…",
                             "Keyboard shortcuts", "Focus mode"};
        if (const auto* capture = m_window->findChild<QAction*>("actionAllowScreenCapture");
            capture && capture->isVisible() && capture->isEnabled()) {
            expected << QStringLiteral("Allow screen capture");
        }
        expected << QStringLiteral("Switch list style to Columns");
        QCOMPARE(titles(), expected);
        QVERIFY(!palette()->findChild<QLabel*>("qaflCommandHint")->isHidden());
        QTest::keyClick(search(), Qt::Key_End);
        QTest::keyClick(search(), Qt::Key_Return);
        QCOMPARE(Qafl::Settings::listStyle(), Qafl::Settings::ListStyle::Columns);
        QVERIFY(!search()->isVisible());
        Qafl::Settings::setListStyle(Qafl::Settings::ListStyle::Cards);

        auto widget = new DatabaseWidget(QFINDTESTDATA("../data/RecycleBinWithData.kdbx"), m_tabs);
        m_tabs->addDatabaseTab(widget);
        QVERIFY(widget->isLocked());
        QCoreApplication::processEvents();
        QVERIFY(!search()->isVisible());
        QVERIFY(openPalette());
        QTRY_VERIFY(search()->hasFocus());
        QStringList expectedLocked = expected;
        expectedLocked.prepend(QStringLiteral("Unlock vault"));
        QCOMPARE(titles(), expectedLocked);
        const auto hint = palette()->findChild<QLabel*>("qaflCommandHint");
        QCOMPARE(hint->text(), QString("Unlock this vault to search its items."));
        QCOMPARE(results()->model()->index(0, 0).data().toString(), QString("Actions"));
        if (qEnvironmentVariableIsSet("QAFL_SHOT_DIR")) {
            QVERIFY(takeShot("palette-locked-light.png"));
        }
        QTest::keyClick(search(), Qt::Key_Return);
        QVERIFY(!palette()->isVisible());
        QVERIFY(!search()->isVisible());
        auto password = widget->findChild<PasswordWidget*>("editPassword");
        QVERIFY(password && password->focusProxy()->hasFocus());

        auto generator = m_window->findChild<QAction*>("actionPasswordGenerator");
        QSignalSpy triggered(generator, &QAction::triggered);
        QVERIFY(openPalette());
        search()->setText("psgen");
        QCOMPARE(titles(), QStringList({"Password generator"}));
        QTest::keyClick(search(), Qt::Key_Return);
        QVERIFY(!palette()->isVisible());
        QCOMPARE(triggered.size(), 1);
        QVERIFY(generator->isChecked());
        generator->trigger();

        // Typing "imp" finds "Import…", and disabling actionImport filters it out like other commands.
        auto* importAction = m_window->findChild<QAction*>("actionImport");
        QVERIFY(importAction);
        const bool wasImportEnabled = importAction->isEnabled();
        const auto restoreImport = qScopeGuard([importAction, wasImportEnabled] {
            importAction->setEnabled(wasImportEnabled);
        });
        QVERIFY(openPalette());
        search()->setText("imp");
        QCOMPARE(titles(), QStringList({"Import…"}));
        const auto importIcon = results()->model()->index(1, 0).data(Qt::DecorationRole).value<QIcon>();
        QVERIFY(!importIcon.isNull());
        QTest::keyClick(search(), Qt::Key_Escape);
        search()->clear();

        importAction->setEnabled(false);
        QVERIFY(openPalette());
        QVERIFY(!titles().contains("Import…"));
        search()->setText("imp");
        QVERIFY(titles().isEmpty());
        QTest::keyClick(search(), Qt::Key_Escape);
        search()->clear();
    }

    // The footer only offers Ctrl C (copy password) while items are listed; with actions alone
    // the shortcut does nothing, so the hint must not promise it.
    void footerHintMatchesRows()
    {
        auto widget = addTab(makeDatabase());
        addEntry(widget->database()->rootGroup(), "Cedar Health Portal", "alex.morgan");
        QVERIFY(openPalette());
        QTRY_VERIFY(search()->hasFocus());
        auto* footer = palette()->findChild<QLabel*>("qaflCommandFooter");
        QVERIFY(footer);

        QTest::keyClicks(search(), "Cedar");
        QTRY_VERIFY(!titles().filter("Cedar Health Portal").isEmpty());
        if (footer->isVisible()) {
            QVERIFY2(footer->text().contains("Ctrl C"), qPrintable(footer->text()));
        }

        search()->clear();
        QTest::keyClicks(search(), "generator");
        QTRY_VERIFY(!titles().filter("Password generator").isEmpty());
        QVERIFY(titles().filter("Cedar").isEmpty());
        QVERIFY(footer->isVisible());
        QVERIFY2(!footer->text().contains("Ctrl C"), qPrintable(footer->text()));
    }

    void keystrokePerformance()
    {
        auto database = makeDatabase();
        auto group = addGroup(database->rootGroup(), "Accounts");
        for (int i = 0; i < 5000; ++i) {
            const auto title = (i % 2 == 0 ? QString("Cedar Cloud Portal %1") : QString("Acme Workspace %1")).arg(i);
            auto entry = addEntry(group, title, QString("member-%1").arg(i));
            entry->setUrl(QString("https://store-%1.example/dashboard").arg(i));
            entry->setTags(i % 3 == 0 ? "Work; Cloud" : "Personal; Web");
        }
        addTab(database);
        QCoreApplication::processEvents();
        QVERIFY(openPalette());
        auto input = search();
        const QStringList queries{"c", "ce", "ced", "cedr", "c", "a", "ac", "acm", "m", "st", "sto",
                                  "work", "wsp", "web", "z", "zz", "Cedar Cl", ""};
        // Warm up with one untimed pass over every query, then measure five repeats.
        for (const auto& query : queries) {
            input->setText(query);
        }
        bool queriesOk = true;
        const auto sample =
            QaflPerf::withinBudget(QStringLiteral("Command palette keystroke (5,000 entries)"), 16.0, [&, this] {
                queriesOk = true;
                QVector<double> samples;
                samples.reserve(5 * queries.size());
                for (int repeat = 0; repeat < 5; ++repeat) {
                    for (const auto& query : queries) {
                        QElapsedTimer timer;
                        timer.start();
                        input->setText(query);
                        samples.append(timer.nsecsElapsed() / 1000000.0);
                        if (query == "c") {
                            queriesOk &= itemTitles().size() == 6
                                         && titles().contains(QStringLiteral("Show all 5000 matching items"));
                        }
                    }
                }
                return samples;
            });
        QVERIFY(palette()->isVisible());
        QVERIFY2(queriesOk, "Palette results for query \"c\" were wrong during measurement");
        qInfo("%s",
              qPrintable(QStringLiteral("5,000 entries, keystroke p50 %1 ms, p95 %2 ms, max %3 ms")
                             .arg(sample.p50, 0, 'f', 3)
                             .arg(sample.p95, 0, 'f', 3)
                             .arg(sample.max, 0, 'f', 3)));
        QVERIFY2(sample.p95 <= 16.0,
                 qPrintable(QStringLiteral("Command palette keystroke p50=%1 p95=%2 max=%3 budget=16.00 ms")
                                .arg(sample.p50, 0, 'f', 2)
                                .arg(sample.p95, 0, 'f', 2)
                                .arg(sample.max, 0, 'f', 2)));
    }

    void rtlPopoverMirroring()
    {
        const auto previous = qApp->findChildren<QTranslator*>(QString(), Qt::FindDirectChildrenOnly);
        Translator::installTranslators("ar");
        m_window->setLayoutDirection(Qt::RightToLeft);
        const auto restoreLocale = qScopeGuard([&] {
            for (auto translator : qApp->findChildren<QTranslator*>(QString(), Qt::FindDirectChildrenOnly)) {
                if (!previous.contains(translator)) {
                    delete translator;
                }
            }
            m_window->setLayoutDirection(Qt::LeftToRight);
        });

        const auto database = makeDatabase();
        auto arabicGroup = addGroup(database->rootGroup(), QStringLiteral("\u0627\u0644\u062d\u0633\u0627\u0628\u0627\u062a"));
        const auto arabicTitle = QStringLiteral("\u0623\u062d\u0645\u062f \u0627\u0644\u0634\u062e\u0635\u064a");
        auto* entry = addEntry(arabicGroup, arabicTitle, "ahmad");
        entry->setUrl("https://ahmad.example");
        addTab(database)->groupView()->setCurrentGroup(arabicGroup);
        QCoreApplication::processEvents();

        activateMainWindow();
        search()->setFocus();
        QTRY_COMPARE(QApplication::focusWidget(), search());
        search()->setText(QStringLiteral("\u0627\u062d\u0645\u062f"));
        QVERIFY(palette()->isVisible());
        QCOMPARE(palette()->layoutDirection(), Qt::RightToLeft);
        QCOMPARE(results()->layoutDirection(), Qt::RightToLeft);
        QCOMPARE(card()->width(), search()->width());
        QCOMPARE(card()->mapToGlobal(QPoint(0, 0)).x(), search()->mapToGlobal(QPoint(0, 0)).x());
        QVERIFY(card()->mapToGlobal(QPoint(0, 0)).y() >= search()->mapToGlobal(QPoint(0, search()->height())).y());
        QCOMPARE(itemTitles(), QStringList({arabicTitle}));
        QCOMPARE(results()->model()->index(0, 0).data().toString(), QStringLiteral("العناصر"));
        QVERIFY(titles().contains(QStringLiteral("عنصر جديد باسم «\u2068احمد\u2069»")));
        QVERIFY(titles().contains(QStringLiteral("عرض العنصر المطابق")));
    }

    void screenshots()
    {
        if (!qEnvironmentVariableIsSet("QAFL_SHOT_DIR")) {
            return;
        }
        const auto database = makeDatabase();
        auto group = addGroup(database->rootGroup(), "Work");
        auto cedar = addEntry(group, "Cedar Health Portal", "alex.morgan");
        cedar->setUrl("https://cedar.example");
        cedar->setTags("Favorite");
        addEntry(group, "GitHub", "alex-dev")->setTags("Favorite");
        addEntry(group, "Acme Workspace", "alex@acme.example");
        auto arabicGroup = addGroup(database->rootGroup(), QStringLiteral("\u0627\u0644\u062d\u0633\u0627\u0628\u0627\u062a"));
        const auto arabicTitle = QStringLiteral("\u0623\u062d\u0645\u062f \u0627\u0644\u0634\u062e\u0635\u064a");
        addEntry(arabicGroup, arabicTitle, "ahmad");
        addTab(database)->groupView()->setCurrentGroup(group);
        QCoreApplication::processEvents();
        QVERIFY(openPalette());
        QVERIFY(takeShot("palette-light.png"));
        QTest::keyClick(search(), Qt::Key_Escape);

        config()->set(Config::GUI_ApplicationTheme, "dark");
        kpxcApp->applyTheme();
        const auto restoreTheme = qScopeGuard([] {
            config()->set(Config::GUI_ApplicationTheme, "light");
            kpxcApp->applyTheme();
        });
        QVERIFY(openPalette());
        QTest::keyClicks(search(), "ce");
        QVERIFY(itemTitles().contains("Cedar Health Portal"));
        QVERIFY(takeShot("palette-dark.png"));
        QTest::keyClick(search(), Qt::Key_Escape);
        QTest::keyClick(search(), Qt::Key_Escape);

        const auto previous = qApp->findChildren<QTranslator*>(QString(), Qt::FindDirectChildrenOnly);
        Translator::installTranslators("ar");
        m_window->setLayoutDirection(Qt::RightToLeft);
        const auto restoreLocale = qScopeGuard([&] {
            for (auto translator : qApp->findChildren<QTranslator*>(QString(), Qt::FindDirectChildrenOnly)) {
                if (!previous.contains(translator)) {
                    delete translator;
                }
            }
            m_window->setLayoutDirection(Qt::LeftToRight);
        });
        QVERIFY(openPalette());
        search()->setText(QStringLiteral("\u0627\u062d\u0645\u062f"));
        QCOMPARE(results()->layoutDirection(), Qt::RightToLeft);
        QCOMPARE(itemTitles(), QStringList({arabicTitle}));
        QCOMPARE(results()->model()->index(0, 0).data().toString(),
                 QStringLiteral("\u0627\u0644\u0639\u0646\u0627\u0635\u0631"));
        QVERIFY(takeShot("palette-rtl.png"));
        QTest::keyClick(search(), Qt::Key_Escape);
        QTest::keyClick(search(), Qt::Key_Escape);
    }

    void classicHasNoPalette()
    {
        m_window->hide();
        config()->set(Config::GUI_ApplicationTheme, "classic");
        kpxcApp->applyTheme();
        m_classic = std::make_unique<MainWindow>();
        m_classic->show();
        QApplication::setActiveWindow(m_classic.get());
        QVERIFY(m_classic->isActiveWindow());
        QVERIFY(!m_classic->findChild<QShortcut*>("qaflCommandPaletteShortcut"));
        QTest::keyClick(m_classic.get(), Qt::Key_K, Qt::ControlModifier);
        QVERIFY(!m_classic->findChild<Qafl::QaflCommandPalette*>());
        m_classic->hide();
    }

    void cleanupTestCase()
    {
        // Hide visible windows first so SearchWidget::lostFocus does not fire after MainWindow::m_ui is destroyed,
        // and remove MainWindowEventFilter before child destruction.
        for (auto* window : {m_window.get(), m_classic.get()}) {
            if (window) {
                window->hide();
                delete window->findChild<MainWindowEventFilter*>(QString(), Qt::FindDirectChildrenOnly);
            }
        }
        QCoreApplication::processEvents();
        m_window.reset();
        m_classic.reset();
    }

    void captureUrl(const QUrl& url)
    {
        m_openedUrl = url;
    }

private:
    DatabaseWidget* addTab(const QSharedPointer<Database>& database)
    {
        database->markAsClean();
        const auto widget = new DatabaseWidget(database, m_tabs);
        m_tabs->addDatabaseTab(widget);
        return widget;
    }

    void activateMainWindow()
    {
        m_window->raise();
        m_window->activateWindow();
        if (!m_window->isActiveWindow() && !QTest::qWaitForWindowActive(m_window.get(), 1000)) {
            QApplication::setActiveWindow(m_window.get());
        }
    }

    bool openPalette()
    {
        if (!m_window->isActiveWindow()) {
            activateMainWindow();
        }
        auto focus = QApplication::focusWidget();
        QWidget* target = (focus && focus->window() == m_window.get()) ? focus : m_window.get();
        QTest::keyClick(target, Qt::Key_K, Qt::ControlModifier);
        const auto* commandPalette = palette();
        return commandPalette && commandPalette->isVisible() && results();
    }

    Qafl::QaflCommandPalette* palette() const
    {
        return m_window->findChild<Qafl::QaflCommandPalette*>();
    }

    QFrame* card() const
    {
        return palette() ? palette()->findChild<QFrame*>("qaflCommandCard") : nullptr;
    }

    QLineEdit* search() const
    {
        return m_window->findChild<QLineEdit*>("searchEdit");
    }

    QListView* results() const
    {
        const auto* commandPalette = palette();
        return commandPalette ? commandPalette->findChild<QListView*>("qaflCommandResults") : nullptr;
    }

    QStringList titles() const
    {
        QStringList titles;
        const auto model = results()->model();
        for (int row = 0; row < model->rowCount(); ++row) {
            const auto index = model->index(row, 0);
            if (index.flags().testFlag(Qt::ItemIsSelectable)) {
                titles.append(index.data().toString());
            }
        }
        return titles;
    }

    QStringList itemTitles() const
    {
        QStringList items;
        const auto model = results()->model();
        bool inItems = false;
        for (int row = 0; row < model->rowCount(); ++row) {
            const auto index = model->index(row, 0);
            if (!index.flags().testFlag(Qt::ItemIsSelectable)) {
                const auto heading = index.data().toString();
                inItems = (heading == QStringLiteral("Items") || heading == QStringLiteral("العناصر"));
            } else if (inItems) {
                items.append(index.data().toString());
            }
        }
        return items;
    }

    bool takeShot(const QString& filename) const
    {
        QDir directory(qEnvironmentVariable("QAFL_SHOT_DIR"));
        if (!QDir().mkpath(directory.absolutePath())) {
            return false;
        }
        if (!palette() || !palette()->isVisible()) {
            return false;
        }
        auto screenshot = m_window->grab();
        {
            QPainter painter(&screenshot);
            painter.drawPixmap(m_window->mapFromGlobal(palette()->pos()), palette()->grab());
        }
        return palette()->isVisible() && screenshot.save(directory.filePath(filename));
    }

    QTemporaryDir m_configDir;
    std::unique_ptr<MainWindow> m_window;
    std::unique_ptr<MainWindow> m_classic;
    DatabaseTabWidget* m_tabs = nullptr;
    QUrl m_openedUrl;
};

int main(int argc, char** argv)
{
    Application app(argc, argv);
    Qafl::Test::applyScreenshotFont();
    app.setQuitOnLastWindowClosed(false);
    QLocale::setDefault(QLocale::c());
    TestQaflCommandPalette test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "TestQaflCommandPalette.moc"
