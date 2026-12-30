/*
 * Copyright (C) 2026 Qafl contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "QaflScreenshotFont.h"
#include "config-keepassx.h"
#include "core/Config.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/Group.h"
#include "core/Totp.h"
#include "core/Translator.h"
#include "crypto/Crypto.h"
#include "crypto/kdf/AesKdf.h"
#include "gui/Application.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/MainWindow.h"
#include "gui/entry/EntryView.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/styles/qafl/QaflMenus.h"
#include "gui/styles/qafl/QaflMotion.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "keys/CompositeKey.h"
#include "keys/PasswordKey.h"

#include <QDir>
#include <QGraphicsEffect>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QTranslator>
#include <QWidgetAction>

#include <memory>
#include <vector>

namespace
{
    using Strings = QStringList;

    const QString Password = QStringLiteral("Test-password-of-iridescent-turtles-7394!");
    const QString Protected = QStringLiteral("private-token-test-fixture-83402");

    const QHash<QString, Strings> Orders = {
        {"menuEntries",
         {"[Copy]", "actionEntryCopyUsername", "actionEntryCopyPassword", "actionEntryCopyURL",
          "menuEntryCopyAttribute", "[Item]", "actionEntryAutoType", "actionEntryOpenUrl", "actionEntryEdit",
          "actionEntryClone", "actionEntryNew", "actionEntryExpire", "menuEntryTotp", "menuTags", "actionEntryMoveUp",
          "actionEntryMoveDown", "actionEntryRestore",
#ifdef KPXC_FEATURE_NETWORK
          "qaflGetEntryLogo",
#else
          "actionEntryDownloadIcon",
#endif
          "[Passkeys and SSH]", "actionEntryImportPasskey", "actionEntryRemovePasskey", "actionEntryAddToAgent",
          "actionEntryRemoveFromAgent",
          "-", "actionEntryDelete"}},
        {"menuGroups",
         {"[Folder]", "actionGroupNew", "actionGroupEdit", "actionGroupClone", "actionGroupSortAsc",
          "actionGroupSortDesc", "actionGroupDownloadFavicons", "-", "actionGroupEmptyRecycleBin", "actionGroupDelete"}},
        {"menuFile",
         {"[Vault]", "actionDatabaseNew", "actionDatabaseOpen", "menuRecentDatabases", "actionDatabaseClose",
          "[Save]", "actionDatabaseSave", "actionDatabaseSaveAs", "actionDatabaseSaveBackup", "[Lock]",
          "actionLockDatabase", "actionLockAllDatabases", "[Vault settings and safety]", "actionDatabaseSettings",
          "actionDatabaseSecurity", "actionWatchtower", "actionReports", "actionEmergencySheet", "[Passkeys]",
          "actionPasskeys", "actionImportPasskey", "[Import and export]", "actionDatabaseMerge", "menuRemoteSync",
          "actionImport", "menuExport", "-", "actionQuit"}},
        {"menuView",
         {"menuTheme", "[Window]", "actionCompactMode", "actionAlwaysOnTop", "actionAllowScreenCapture", "[Panels]",
          "actionShowPreviewPanel", "actionShowGroupPanel", "actionShowMenubar", "actionShowToolbar", "[Privacy]",
          "actionHideUsernames", "actionHidePasswords"}},
        {"menuHelp",
         {"[Learn]", "actionQaflHelp", "actionWatchtower", "actionGettingStarted", "actionUserGuide", "actionKeyboardShortcutsGuide", "actionOnlineHelp",
          "[About]", "actionCheckForUpdates", "actionDonate", "actionBugReport", "actionAbout"}},
        {"menuTools", {"actionPasswordGenerator", "actionClearSSHAgent", "actionSettings"}}
    };

    QString nameOf(QAction* action)
    {
        return action->objectName().isEmpty() && action->menu() ? action->menu()->objectName()
                                                               : action->objectName();
    }

    Strings orderOf(QMenu* menu)
    {
        Strings order;
        for (auto* action : menu->actions()) {
            if (action->objectName() == QLatin1String("qaflMenuSection")) {
                order << QStringLiteral("[%1]").arg(action->text());
            } else if (action->objectName() == QLatin1String("qaflMenuDivider")) {
                order << QStringLiteral("-");
            } else if (!action->isSeparator() && !qobject_cast<QWidgetAction*>(action)) {
                order << nameOf(action);
            }
        }
        return order;
    }

    QMenu* contextMenu(MainWindow& window)
    {
        auto* remove = window.findChild<QAction*>("actionEntryDelete");
        for (auto* menu : window.findChildren<QMenu*>(QString{}, Qt::FindDirectChildrenOnly)) {
            if (menu->objectName().isEmpty() && menu->actions().contains(remove)) {
                return menu;
            }
        }
        return nullptr;
    }

    void setTheme(const QString& name)
    {
        config()->set(Config::GUI_ApplicationTheme, name);
        kpxcApp->applyTheme();
    }

    void setTimes(Entry* entry, const QDateTime& modified, const QDateTime& accessed)
    {
        auto time = entry->timeInfo();
        time.setLastModificationTime(modified);
        time.setLastAccessTime(accessed);
        entry->setTimeInfo(time);
    }

    QSharedPointer<Database> makeVault()
    {
        auto database = QSharedPointer<Database>::create();
        auto kdf = QSharedPointer<AesKdf>::create();
        kdf->setRounds(1);
        database->setKdf(kdf);
        auto key = QSharedPointer<CompositeKey>::create();
        key->addKey(QSharedPointer<PasswordKey>::create("menu-fixtures"));
        database->setKey(key, false, false, false);
        database->rootGroup()->setName("Menu fixtures");
        return database;
    }

    Entry* makeEntry(const QSharedPointer<Database>& database, bool password, bool history, bool totp)
    {
        auto* entry = new Entry;
        entry->setUuid(QUuid::createUuid());
        entry->setTitle("Example item");
        entry->setUsername("sample@example.test");
        entry->setUrl("https://example.test");
        entry->setGroup(database->rootGroup());
        entry->attributes()->set("Private token", Protected, true);
        if (password) {
            entry->setPassword(Password);
        }
        if (totp) {
            entry->setTotp(Totp::createSettings("JBSWY3DPEHPK3PXP"));
        }
        const auto now = Clock::currentDateTimeUtc();
        if (history) {
            const auto addHistory = [&](const QString& value, int months) {
                auto* version = new Entry;
                version->setUuid(entry->uuid());
                version->setPassword(value);
                setTimes(version, now.addMonths(-months).addDays(-1), now);
                entry->addHistoryItem(version);
            };
            addHistory("very-old-password", 7);
            addHistory("previous-password", 4);
            addHistory(Password, 2);
        }
        setTimes(entry, now.addMonths(-1).addDays(-1), now.addDays(-3).addSecs(-120));
        return entry;
    }

    DatabaseWidget* addVault(MainWindow& window, const QSharedPointer<Database>& database)
    {
        auto* tabs = window.findChild<DatabaseTabWidget*>("tabWidget");
        auto* widget = new DatabaseWidget(database, tabs);
        tabs->addDatabaseTab(widget);
        window.show();
        QCoreApplication::processEvents();
        return widget;
    }

    void sendText(QMenu* menu, const QString& text)
    {
        for (auto ch : text) {
            QKeyEvent key(QEvent::KeyPress, Qt::Key_unknown, Qt::NoModifier, QString(ch));
            QApplication::sendEvent(menu, &key);
        }
    }

    int countPixels(const QImage& image, const QRect& rect, QRgb color)
    {
        int count = 0;
        for (int y = rect.top(); y <= rect.bottom(); ++y) {
            for (int x = rect.left(); x <= rect.right(); ++x) {
                if (image.valid(x, y)) {
                    count += image.pixelColor(x, y).rgb() == QColor(color).rgb();
                }
            }
        }
        return count;
    }
}

class TestQaflMenus : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(Crypto::init());
        QVERIFY(m_configDir.isValid());
        Config::createConfigFromFile(m_configDir.filePath("settings.ini"), m_configDir.filePath("local.ini"));
        config()->set(Config::AutoSaveAfterEveryChange, false);
        config()->set(Config::UpdateCheckMessageShown, true);
        config()->set(Config::GUI_CheckForUpdates, false);
        config()->set(Config::Messages_HidePreReleaseWarning, KEEPASSXC_VERSION);
        Application::bootstrap("en");
    }

    void init()
    {
        Qafl::Motion::setEnabledOverride(false);
        Qafl::Settings::setNeutrals(Qafl::Settings::Neutrals::Warm);
        setTheme("light");
    }

    void sectionOrder()
    {
        auto& window = createWindow();
        for (auto it = Orders.cbegin(); it != Orders.cend(); ++it) {
            auto* menu = window.findChild<QMenu*>(it.key());
            QVERIFY(menu);
            auto expected = it.value();
            const auto actual = orderOf(menu);
            // These commands can be omitted by upstream build/platform feature guards.
            for (const auto& name : {"actionEntryImportPasskey", "actionEntryRemovePasskey", "actionEntryAddToAgent",
                                     "actionEntryRemoveFromAgent", "actionPasskeys", "actionImportPasskey",
                                     "actionClearSSHAgent", "actionCheckForUpdates"}) {
                if (!actual.contains(QLatin1String(name))) {
                    expected.removeAll(QLatin1String(name));
                }
            }
            QCOMPARE(actual, expected);
        }
        auto* entries = window.findChild<QMenu*>("menuEntries");
        auto* context = contextMenu(window);
        QVERIFY(context);
        auto expected = orderOf(entries);
        for (const auto& name : {"actionEntryImportPasskey", "actionEntryRemovePasskey"}) {
            if (!orderOf(context).contains(QLatin1String(name))) {
                expected.removeAll(QLatin1String(name));
            }
        }
        QCOMPARE(orderOf(context), expected);

        auto* view = window.findChild<QMenu*>("menuView");
        auto* extra = new QAction("Extra view action", view);
        extra->setObjectName("testUnlisted");
        view->insertAction(view->actions().constFirst(), extra);
        view->popup(QPoint(30, 30));
        QCOMPARE(view->actions().constLast(), extra);
        auto* privacy = view->findChildren<QAction*>("qaflMenuSection").constLast();
        QCOMPARE(privacy->text(), QStringLiteral("Privacy"));
        QVERIFY(privacy->isVisible());
        window.findChild<QAction*>("actionHideUsernames")->setVisible(false);
        window.findChild<QAction*>("actionHidePasswords")->setVisible(false);
        extra->setVisible(false);
        QVERIFY(!privacy->isVisible());
        extra->setVisible(true);
        QVERIFY(privacy->isVisible());
        view->hide();

        auto* help = window.findChild<QMenu*>("menuHelp");
        help->popup(QPoint(30, 30));
        const auto learn = help->findChildren<QAction*>("qaflMenuSection").constFirst();
        QCOMPARE(help->actionGeometry(learn).height(), 28);
        QCOMPARE(help->actionGeometry(window.findChild<QAction*>("actionOnlineHelp")).height(), 32);
        help->hide();

        entries->popup(QPoint(30, 30));
        auto* divider = entries->findChild<QAction*>("qaflMenuDivider");
        QVERIFY(divider && divider->isVisible());
        QCOMPARE(entries->actionGeometry(divider).height(), 9);
        entries->hide();
    }

    void vocabularyAndIcons()
    {
        auto& window = createWindow();
        for (const auto* name : {"qaflMoreMenu", "menuView", "menuEntries"}) {
            auto* menu = window.findChild<QMenu*>(name);
            QVERIFY(menu);
            for (const auto* action : menu->actions()) {
                if (!action->isSeparator() && !qobject_cast<const QWidgetAction*>(action)
                    && action->objectName() != u"qaflMenuSection" && action->isVisible()) {
                    QVERIFY2(!action->icon().isNull(), qPrintable(action->objectName()));
                }
            }
        }
        const auto* website = window.findChild<QAction*>("actionEntryOpenUrl");
        const auto* totp = window.findChild<QMenu*>("menuEntryTotp");
        auto* help = window.findChild<QMenu*>("menuHelp");
        QVERIFY(website && totp && help);
        QCOMPARE(website->text(), QStringLiteral("Open website"));
        QCOMPARE(totp->title(), QStringLiteral("One-time code"));
        const auto helpOrder = orderOf(help);
        QVERIFY(helpOrder.indexOf("actionQaflHelp") < helpOrder.indexOf("actionGettingStarted"));
    }

    void originalActionsAndClassicOrder()
    {
        setTheme("classic");
        auto& window = createWindow();
        auto* menu = window.findChild<QMenu*>("menuEntries");
        QCOMPARE(orderOf(menu).mid(0, 5),
                 Strings({"actionEntryNew", "actionEntryEdit", "actionEntryExpire", "actionEntryClone",
                          "actionEntryDelete"}));
        QVERIFY(!menu->findChild<QObject*>("qaflMenuState"));
        const auto menus = window.findChildren<QMenu*>();
        struct Snapshot
        {
            QString text;
            QKeySequence shortcut;
            bool enabled;
            bool visible;
        };
        QHash<QAction*, Snapshot> snapshots;
        QHash<QMenu*, QList<QAction*>> original;
        for (auto* existing : menus) {
            original[existing] = existing->actions();
            for (auto* action : existing->actions()) {
                snapshots.insert(action, {action->text(), action->shortcut(), action->isEnabled(), action->isVisible()});
            }
        }

        setTheme("dark");
        Qafl::Menus::install(&window, window.findChild<DatabaseTabWidget*>("tabWidget"));
        for (auto* existing : menus) {
            auto actions = existing->actions();
            for (auto* action : existing->actions()) {
                if (action->objectName().startsWith("qaflMenu")
                    || action->objectName() == QLatin1String("qaflGetEntryLogo")
                    || (existing->objectName() == u"menuHelp"
                        && (action->objectName() == u"actionQaflHelp" || action->objectName() == u"actionWatchtower"))) {
                    actions.removeAll(action);
                }
            }
            auto before = original.value(existing);
#ifdef KPXC_FEATURE_NETWORK
            if (existing->findChild<QAction*>("qaflGetEntryLogo")) {
                before.removeAll(window.findChild<QAction*>("actionEntryDownloadIcon"));
            }
#endif
            QCOMPARE(QSet<QAction*>(actions.begin(), actions.end()), QSet<QAction*>(before.begin(), before.end()));
        }
        QCOMPARE(window.findChild<QMenu*>("menuEntries")->title(), QStringLiteral("&Item"));
        QCOMPARE(window.findChild<QAction*>("actionEntryDownloadIcon")->text(), QStringLiteral("Get logo"));
        setTheme("classic");
        for (auto it = snapshots.cbegin(); it != snapshots.cend(); ++it) {
            const auto* action = it.key();
            QCOMPARE(action->text(), it->text);
            QCOMPARE(action->shortcut(), it->shortcut);
            QCOMPARE(action->isEnabled(), it->enabled);
            QCOMPARE(action->isVisible(), it->visible);
        }
        for (auto it = original.cbegin(); it != original.cend(); ++it) {
            QCOMPARE(it.key()->actions(), it.value());
        }
    }

    void itemInfo_data()
    {
        QTest::addColumn<bool>("password");
        QTest::addColumn<bool>("history");
        QTest::addColumn<bool>("totp");
        QTest::newRow("password history") << true << true << false;
        QTest::newRow("no history") << true << false << false;
        QTest::newRow("one-time code") << true << false << true;
        QTest::newRow("no password") << false << false << false;
    }

    void itemInfo()
    {
        QFETCH(bool, password);
        QFETCH(bool, history);
        QFETCH(bool, totp);
        auto& window = createWindow();
        const auto hideWindow = qScopeGuard([&] { window.hide(); });
        const auto vault = makeVault();
        auto* entry = makeEntry(vault, password, history, totp);
        auto* view = addVault(window, vault)->entryView();
        view->setCurrentEntry(entry);
        QCOMPARE(view->selectedEntries(), QList<Entry*>{entry});
        QVERIFY(QMetaObject::invokeMethod(&window, "showEntryContextMenu", Q_ARG(QPoint, QPoint(25, 20))));
        auto* menu = contextMenu(window);
        QVERIFY(menu->isVisible());
        auto* row = menu->findChild<QWidgetAction*>("qaflMenuInfoRow");
        QVERIFY(row && row->isVisible() && !row->isEnabled());
#ifdef KPXC_FEATURE_NETWORK
        auto* getLogo = menu->findChild<QAction*>("qaflGetEntryLogo");
        QVERIFY(getLogo && getLogo->isVisible() && getLogo->isEnabled());
        QCOMPARE(getLogo->text(), QStringLiteral("Get logo"));
#endif
        auto* info = row->defaultWidget();
        auto* passwordLine = info->findChild<QLabel*>("qaflMenuPassword");
        QCOMPARE(passwordLine->isVisible(), password);
        if (password) {
            QVERIFY(passwordLine->text().startsWith("Password: Excellent"));
            const auto expected = history ? QStringLiteral(" · changed 4 months ago")
                                          : QStringLiteral(" · Item changed 1 month ago");
            QVERIFY2(passwordLine->text().endsWith(expected), qPrintable(passwordLine->text()));
        }
        QCOMPARE(info->findChild<QLabel*>("qaflMenuLastUsed")->text(), QStringLiteral("Last used 3 days ago"));
        auto* code = info->findChild<QLabel*>("qaflMenuCode");
        QCOMPARE(code->isVisible(), totp);
        const auto firstCode = entry->totp();
        if (totp) {
            QVERIFY(code->text().startsWith("Code renews in "));
            const auto before = code->text();
            QTRY_VERIFY_WITH_TIMEOUT(code->text() != before, 1500);
        }
        for (auto* label : info->findChildren<QLabel*>()) {
            QVERIFY(!label->text().contains(Password));
            QVERIFY(!label->text().contains(Protected));
            if (totp) {
                QVERIFY(!label->text().contains(firstCode));
                QVERIFY(!label->text().contains(entry->totp()));
            }
        }
        menu->hide();
        const auto stopped = code->text();
        if (totp) {
            QTest::qWait(1100);
            QCOMPARE(code->text(), stopped);
        }
        view->clearSelection();
        menu->popup(QPoint(25, 20));
        QVERIFY(!row->isVisible());
        menu->hide();
        window.hide();
    }

    void filterAndKeys()
    {
        QMenu menu;
        QWidget other;
        auto* arabic = menu.addAction(QStringLiteral("أُسامة"));
        auto* exportAction = menu.addAction("Export data");
        auto* expandAction = menu.addAction("Expand folder");
        for (int i = 0; i < 8; ++i) {
            auto* action = menu.addAction(QStringLiteral("Action %1").arg(i));
            other.addAction(action);
        }
        const auto before = menu.actions();
        menu.popup(QPoint(30, 30));
        QCOMPARE(menu.windowOpacity(), 1.0);
        QVERIFY(!menu.graphicsEffect() || !menu.graphicsEffect()->isEnabled());
        sendText(&menu, "ex");
        const auto caption = [&menu] { return menu.findChild<QLabel*>("qaflMenuFilterCount")->text(); };
        QCOMPARE(caption(), QStringLiteral("2 of 11"));
        QVERIFY(menu.actions().contains(exportAction) && menu.actions().contains(expandAction));
        QTest::keyClick(&menu, Qt::Key_P);
        QTest::keyClick(&menu, Qt::Key_O);
        QCOMPARE(caption(), QStringLiteral("1 of 11"));
        QVERIFY(!menu.actions().contains(expandAction));
        for (auto* action : before) {
            QVERIFY(action->isVisible());
        }
        QCOMPARE(other.actions().size(), 8);
        QTest::keyClick(&menu, Qt::Key_Backspace);
        QCOMPARE(caption(), QStringLiteral("2 of 11"));
        QTest::keyClick(&menu, Qt::Key_Escape);
        QVERIFY(menu.isVisible());
        QCOMPARE(menu.actions(), before);
        sendText(&menu, QStringLiteral("اسامه"));
        QCOMPARE(caption(), QStringLiteral("1 of 11"));
        QVERIFY(menu.actions().contains(arabic));
        QVERIFY(!menu.actions().contains(exportAction));
        QTest::keyClick(&menu, Qt::Key_Escape);
        QTest::keyClick(&menu, Qt::Key_Escape);
        QVERIFY(!menu.isVisible());
        QCOMPARE(menu.actions(), before);
        menu.popup(QPoint(30, 30));
        sendText(&menu, "export");
        menu.hide();
        QCOMPARE(menu.actions(), before);

        QMenu shortMenu;
        auto* mnemonic = shortMenu.addAction("&Open");
        QSignalSpy invoked(mnemonic, &QAction::triggered);
        shortMenu.popup(QPoint(30, 30));
        QTest::keyClick(&shortMenu, Qt::Key_O);
        QCOMPARE(invoked.size(), 1);
        QVERIFY(!shortMenu.findChild<QWidgetAction*>("qaflMenuFilterRow"));

        Qafl::Motion::setEnabledOverride(true);
        const auto restoreMotion = qScopeGuard([] { Qafl::Motion::setEnabledOverride(false); });
        // Motion policy v2: menus open instantly, even with animations on, and never carry a
        // graphics effect (it would render the whole menu through an offscreen pixmap).
        QMenu instant;
        instant.addAction("One");
        instant.popup(QPoint(30, 30));
        QVERIFY(!instant.graphicsEffect());
        instant.hide();
    }

    void mirroredGraphics()
    {
        QMenu menu;
        auto* action = menu.addAction("Label for testing");
        action->setShortcut(QKeySequence("Ctrl+Shift+X"));
        action->setShortcutVisibleInContextMenu(true);
        auto* child = menu.addMenu("Submenu");
        child->addAction("Child");
        const auto capture = [&](Qt::LayoutDirection direction) {
            menu.setLayoutDirection(direction);
            menu.popup(QPoint(20, 20));
            const auto image = menu.grab().toImage();
            menu.hide();
            return image;
        };
        const auto ltr = capture(Qt::LeftToRight);
        const auto rtl = capture(Qt::RightToLeft);
        QCOMPARE(ltr.size(), rtl.size());
        const auto row = menu.actionGeometry(action);
        const auto sub = menu.actionGeometry(child->menuAction());
        const auto left = row.adjusted(0, 0, -row.width() / 2, 0);
        const auto right = row.adjusted(row.width() / 2, 0, 0, 0);
        const auto color = Qafl::current().textSecondary;
        QVERIFY(countPixels(ltr, right, color) > 0);
        QCOMPARE(countPixels(ltr, left, color), 0);
        QVERIFY(countPixels(rtl, left, color) > 0);
        QCOMPARE(countPixels(rtl, right, color), 0);
        const auto pixelCenter = sub.center().y();
        const auto isGlyph = [&](const QImage& image, int x, int y) {
            return image.pixelColor(x, y) != QColor(Qafl::current().bgElevated);
        };
        int matching = 0;
        int compared = 0;
        for (int x = sub.right() - 24; x <= sub.right() - 8; ++x) {
            for (int y = pixelCenter - 6; y <= pixelCenter + 6; ++y) {
                if (isGlyph(ltr, x, y)) {
                    ++compared;
                    matching += isGlyph(rtl, rtl.width() - 1 - x, y);
                }
            }
        }
        QVERIFY(compared > 0);
        QVERIFY(matching >= compared * 3 / 4);

        menu.popup(QPoint(20, 20));
        QTest::keyClick(&menu, Qt::Key_Down);
        const auto active = menu.actionGeometry(menu.activeAction());
        QVERIFY(countPixels(menu.grab().toImage(), active, Qafl::current().accent) > 0);
        QMouseEvent move(QEvent::MouseMove, QPointF(active.center()), QPointF(menu.mapToGlobal(active.center())),
                         Qt::NoButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(&menu, &move);
        QCOMPARE(countPixels(menu.grab().toImage(), active, Qafl::current().accent), 0);
    }

    void rtlSectionHeader()
    {
        QMenu menu;
        menu.setLayoutDirection(Qt::RightToLeft);
        menu.setFixedWidth(360);
        auto* header = menu.addSection(QStringLiteral("مفاتيح المرور و SSH"));
        menu.addAction(QStringLiteral("عنصر"));
        QCOMPARE(Qafl::Menus::textOption(menu.layoutDirection()).textDirection(), Qt::RightToLeft);

        menu.popup(QPoint(20, 20));
        const auto rect = menu.actionGeometry(header);
        QVERIFY(rect.isValid());
        const auto shot = menu.grab().toImage();
        const auto scale = shot.devicePixelRatio();
        const QRect pixels = QRectF(rect.x() * scale, rect.y() * scale, rect.width() * scale, rect.height() * scale)
                                 .toAlignedRect();
        const QRect right(pixels.center().x() + 1, pixels.y(), pixels.width() / 2, pixels.height());
        const QRect left(pixels.x(), pixels.y(), pixels.width() / 2, pixels.height());
        const auto textColor = Qafl::current().textSecondary;
        QCOMPARE(countPixels(shot, right, textColor) > countPixels(shot, left, textColor), true);
    }

    void zoomScaling()
    {
        auto restore = qScopeGuard([] {
            Qafl::Settings::setUiZoomPercent(Qafl::Settings::DefaultUiZoomPercent);
            QCoreApplication::processEvents();
        });
        QMenu menu;
        auto* action = menu.addAction(QStringLiteral("Zoomed item"));
        action->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+Z")));
        action->setShortcutVisibleInContextMenu(true);

        Qafl::Settings::setUiZoomPercent(100);
        QCoreApplication::processEvents();
        menu.popup(QPoint(20, 20));
        const int margin100 = menu.style()->pixelMetric(QStyle::PM_MenuHMargin, nullptr, &menu);
        const int icon100 = menu.style()->pixelMetric(QStyle::PM_SmallIconSize, nullptr, &menu);
        const int height100 = menu.actionGeometry(action).height();
        menu.hide();

        Qafl::Settings::setUiZoomPercent(150);
        QCoreApplication::processEvents();
        menu.popup(QPoint(20, 20));
        const int margin150 = menu.style()->pixelMetric(QStyle::PM_MenuHMargin, nullptr, &menu);
        const int icon150 = menu.style()->pixelMetric(QStyle::PM_SmallIconSize, nullptr, &menu);
        const int height150 = menu.actionGeometry(action).height();
        menu.hide();

        QVERIFY(margin150 > margin100);
        QVERIFY(icon150 > icon100);
        QVERIFY(height150 > height100);
    }

    void arabicPlurals_data()
    {
        QTest::addColumn<QStringList>("forms");
        const auto addForms = [](const char* source, const QStringList& forms) {
            QTest::newRow(source) << forms;
        };
        addForms("%n day(s) ago", {"الآن", "قبل يوم واحد", "قبل يومين", "قبل 3 أيام", "قبل 11 يومًا", "قبل 100 يوم"});
        addForms("%n month(s) ago", {"الآن", "قبل شهر واحد", "قبل شهرين", "قبل 3 أشهر", "قبل 11 شهرًا", "قبل 100 شهر"});
        addForms("%n year(s) ago", {"الآن", "قبل سنة واحدة", "قبل سنتين", "قبل 3 سنوات", "قبل 11 سنة", "قبل 100 سنة"});
        addForms("%n hour(s) ago", {"الآن", "قبل ساعة واحدة", "قبل ساعتين", "قبل 3 ساعات", "قبل 11 ساعةً", "قبل 100 ساعة"});
        addForms("%n minute(s) ago",
                 {"الآن", "قبل دقيقة واحدة", "قبل دقيقتين", "قبل 3 دقائق", "قبل 11 دقيقةً", "قبل 100 دقيقة"});
        addForms("Code renews in %n s",
                 {"يتجدد الرمز الآن", "يتجدد الرمز خلال ثانية واحدة", "يتجدد الرمز خلال ثانيتين",
                  "يتجدد الرمز خلال 3 ثوانٍ", "يتجدد الرمز خلال 11 ثانية", "يتجدد الرمز خلال 100 ثانية"});
        addForms("%n of %1", {"0 من 100", "1 من 100", "2 من 100", "3 من 100", "11 من 100", "100 من 100"});
    }

    // On a computer set to Arabic too, a sentence uses the 0-9 of every other number in the app.
    void arabicPlurals()
    {
        QFETCH(QStringList, forms);
        const auto translators = qApp->findChildren<QTranslator*>(QString{}, Qt::FindDirectChildrenOnly);
        const auto priorLocale = QLocale();
        const auto restore = qScopeGuard([&] {
            const auto current = qApp->findChildren<QTranslator*>(QString{}, Qt::FindDirectChildrenOnly);
            for (auto* translator : current) {
                if (!translators.contains(translator)) {
                    delete translator;
                }
            }
            QLocale::setDefault(priorLocale);
            Qafl::applyUiLayoutDirection();
        });
        Translator::installTranslators("ar");
        QLocale::setDefault(QLocale(QLocale::Arabic, QLocale::Egypt));
        Qafl::applyUiLayoutDirection();

        const QList<int> counts{0, 1, 2, 3, 11, 100};
        QCOMPARE(forms.size(), counts.size());
        const auto* source = QTest::currentDataTag();
        for (qsizetype i = 0; i < counts.size(); ++i) {
            auto text = QCoreApplication::translate("QaflMenus", source, nullptr, counts[i]);
            if (qstrcmp(source, "%n of %1") == 0) {
                text = text.arg(Qafl::formatNumber(100));
            }
            QCOMPARE(text, forms[i]);
        }
    }

    void screenshots()
    {
        const auto directory = qEnvironmentVariable("QAFL_SHOT_DIR");
        if (directory.isEmpty()) {
            QSKIP("QAFL_SHOT_DIR is unset");
        }
        const QDir shots(directory);
        QVERIFY(shots.mkpath("."));
        for (const auto& variant : {QStringLiteral("light"), QStringLiteral("dark"), QStringLiteral("arabic")}) {
            const auto translators = qApp->findChildren<QTranslator*>(QString{}, Qt::FindDirectChildrenOnly);
            const auto priorLocale = QLocale();
            const auto restoreLanguage = qScopeGuard([&] {
                const auto current = qApp->findChildren<QTranslator*>(QString{}, Qt::FindDirectChildrenOnly);
                for (auto* translator : current) {
                    if (!translators.contains(translator)) {
                        delete translator;
                    }
                }
                QLocale::setDefault(priorLocale);
                Qafl::applyUiLayoutDirection();
            });
            if (variant == "arabic") {
                Translator::installTranslators("ar");
                QLocale::setDefault(QLocale(QLocale::Arabic, QLocale::Egypt));
                Qafl::applyUiLayoutDirection();
                QCOMPARE(qApp->layoutDirection(), Qt::RightToLeft);
            }
            setTheme(variant == "dark" ? QStringLiteral("dark") : QStringLiteral("light"));
            auto& window = createWindow();
            const auto hideWindow = qScopeGuard([&] { window.hide(); });
            window.resize(1000, 700);
            const auto vault = makeVault();
            auto* entry = makeEntry(vault, true, true, true);
            auto* database = addVault(window, vault);
            database->entryView()->setCurrentEntry(entry);
            QVERIFY(QMetaObject::invokeMethod(&window, "showEntryContextMenu", Q_ARG(QPoint, QPoint(25, 12))));
            auto* items = contextMenu(window);
            QVERIFY(items->isVisible());
            items->setActiveAction(window.findChild<QAction*>("actionEntryCopyUsername"));
            if (variant == "arabic") {
                QCOMPARE(items->findChildren<QAction*>("qaflMenuSection").constFirst()->text(), QStringLiteral("نسخ"));
                QVERIFY2(items->findChild<QLabel*>("qaflMenuPassword")->text().contains(QStringLiteral("قبل ٤ أشهر")),
                         qPrintable(items->findChild<QLabel*>("qaflMenuPassword")->text()));
                QVERIFY(items->findChild<QLabel*>("qaflMenuCode")->text().contains(QStringLiteral("يتجدد الرمز خلال")));
                QCOMPARE(items->findChild<QLabel*>("qaflMenuLastUsed")->text(),
                         QStringLiteral("آخر استخدام قبل ٣ أيام"));
            }
            QVERIFY(items->grab().save(shots.filePath(QStringLiteral("item-context-%1.png").arg(variant))));
            items->hide();
            if (variant == "light") {
                auto* file = window.findChild<QMenu*>("menuFile");
                file->popup(QPoint(25, 12));
                sendText(file, "exp");
                QCOMPARE(file->findChild<QLineEdit*>("qaflMenuFilterText")->text(), QStringLiteral("exp"));
                QVERIFY(file->grab().save(shots.filePath("file-filter-exp-light.png")));
                file->hide();
                auto* view = window.findChild<QMenu*>("menuView");
                view->popup(QPoint(25, 12));
                QTest::keyClick(view, Qt::Key_Down);
                QVERIFY(view->grab().save(shots.filePath("view-light.png")));
                view->hide();
            }
            window.hide();
        }
    }

private:
    MainWindow& createWindow()
    {
        // ActionCollection retains the main window's actions for the application lifetime.
        return *m_windows.emplace_back(std::make_unique<MainWindow>());
    }

    QTemporaryDir m_configDir;
    std::vector<std::unique_ptr<MainWindow>> m_windows;
};

int main(int argc, char* argv[])
{
    Application app(argc, argv);
    Qafl::Test::applyScreenshotFont();
    TestQaflMenus test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "TestQaflMenus.moc"
