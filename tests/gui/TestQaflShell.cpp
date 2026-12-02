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

#include "QaflScreenshotFont.h"
#include "autotype/AutoType.h"
#include "autotype/test/AutoTypeTest.h"
#include "config-keepassx.h"
#include "core/Clock.h"
#include "core/Config.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/EntryAttributes.h"
#include "core/Group.h"
#include "core/InactivityTimer.h"
#include "core/Metadata.h"
#include "core/Totp.h"
#include "core/Translator.h"
#include "crypto/Crypto.h"
#include "crypto/kdf/AesKdf.h"
#include "gui/Application.h"
#include "gui/Clipboard.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/MainWindow.h"
#include "gui/MessageBox.h"
#include "gui/PasswordWidget.h"
#include "gui/SearchWidget.h"
#include "gui/entry/EditEntryWidget.h"
#include "gui/entry/EntryView.h"
#include "gui/group/GroupModel.h"
#include "gui/group/GroupView.h"
#include "gui/reports/ReportsDialog.h"
#include "gui/tag/TagView.h"
#include "gui/styles/qafl/QaflEdit.h"
#include "gui/styles/qafl/QaflHome.h"
#include "gui/styles/qafl/QaflLanguage.h"
#include "gui/styles/qafl/QaflLayout.h"
#include "gui/styles/qafl/QaflMotion.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflSettings.h"
#include "gui/styles/qafl/QaflShell.h"
#include "gui/styles/qafl/QaflShortcuts.h"
#include "gui/styles/qafl/QaflType.h"
#include "gui/styles/qafl/QaflWatchtower.h"
#include "keys/CompositeKey.h"
#include "keys/PasswordKey.h"

#include <QAbstractAnimation>
#include <QAbstractButton>
#include <QAbstractItemView>
#include <QAccessible>
#include <QAction>
#include <QClipboard>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QDir>
#include <QFile>
#include <QGraphicsEffect>
#include <QHash>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMenu>
#include <QMenuBar>
#include <QPainter>
#include <QPushButton>
#include <QScopeGuard>
#include <QSet>
#include <QSettings>
#include <QShortcut>
#include <QSignalSpy>
#include <QSplitter>
#include <QStackedWidget>
#include <QTabBar>
#include <QTemporaryDir>
#include <QTest>
#include <QTime>
#include <QMessageBox>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QTranslator>
#include <QUrl>

#include <memory>
#include <vector>

namespace
{
    auto installTestLanguage(const QString& language)
    {
        const auto previous = qApp->findChildren<QTranslator*>(QString(), Qt::FindDirectChildrenOnly);
        const auto previousDirection = QGuiApplication::layoutDirection();
        Translator::installTranslators(language);
        Qafl::applyUiLayoutDirection();
        return qScopeGuard([previous, previousDirection] {
            const auto translators = qApp->findChildren<QTranslator*>(QString(), Qt::FindDirectChildrenOnly);
            for (auto it = translators.crbegin(); it != translators.crend(); ++it) {
                if (!previous.contains(*it)) {
                    delete *it;
                }
            }
            QGuiApplication::setLayoutDirection(previousDirection);
        });
    }

    QSharedPointer<Database> makeVault(const QString& name, bool withRecycleBin = true, bool arabic = false)
    {
        auto db = QSharedPointer<Database>::create();
        auto kdf = QSharedPointer<AesKdf>::create();
        kdf->setRounds(1);
        db->setKdf(kdf);
        auto key = QSharedPointer<CompositeKey>::create();
        key->addKey(QSharedPointer<PasswordKey>::create("shell-test"));
        db->setKey(key, false, false, false);
        db->metadata()->setName(name);
        db->rootGroup()->setName(name);
        if (withRecycleBin) {
            db->metadata()->setRecycleBinEnabled(true);
            auto* bin = new Group();
            bin->setName(arabic ? QStringLiteral("سلة المحذوفات") : QStringLiteral("Recycle Bin"));
            bin->setParent(db->rootGroup());
            db->metadata()->setRecycleBin(bin);
        } else {
            db->metadata()->setRecycleBinEnabled(false);
        }
        return db;
    }

    Entry* addEntry(Group* group,
                    const QString& title,
                    const QString& username,
                    const QString& password = QStringLiteral("Strong#Pass99!"),
                    const QString& url = {},
                    const QString& tags = {},
                    int icon = 0)
    {
        auto* entry = new Entry();
        entry->setUuid(QUuid::createUuid());
        entry->setTitle(title);
        entry->setUsername(username);
        entry->setPassword(password);
        entry->setUrl(url);
        entry->setTags(tags);
        entry->setIcon(icon);
        entry->setGroup(group);
        return entry;
    }

    QSharedPointer<Database> makeDemoVault(const QString& name, Entry*& primaryEntry, bool arabic = false)
    {
        auto db = makeVault(name, true, arabic);
        auto* root = db->rootGroup();
        auto* work = new Group();
        work->setName(arabic ? QStringLiteral("العمل") : QStringLiteral("Work"));
        work->setParent(root);
        auto* finance = new Group();
        finance->setName(arabic ? QStringLiteral("المالية") : QStringLiteral("Finance"));
        finance->setParent(root);

        if (arabic) {
            primaryEntry = addEntry(root,
                                    QStringLiteral("بوابة النور البريدية"),
                                    QStringLiteral("sara@noor.example"),
                                    QStringLiteral("Noor#2026!Secure"),
                                    QStringLiteral("https://mail.noor.example"),
                                    QStringLiteral("Favorite; بريد"),
                                    0);
            addEntry(root, QStringLiteral("حساب السحابة"), QStringLiteral("sara.m"), QStringLiteral("weak"),
                     QStringLiteral("https://cloud.example"), {}, 0);
            addEntry(work, QStringLiteral("لوحة المطورين"), QStringLiteral("dev@company.example"),
                     QStringLiteral("Work#Pass88!"), QStringLiteral("https://dev.company.example"), {}, 0);
            addEntry(finance, QStringLiteral("البنك الأهلي"), QStringLiteral("sara.bank"),
                     QStringLiteral("Bank#Vault77!"), QStringLiteral("https://bank.example"),
                     QStringLiteral("Favorite"), 0);
        } else {
            primaryEntry = addEntry(root,
                                    QStringLiteral("Cedar Health Portal"),
                                    QStringLiteral("alex.morgan"),
                                    QStringLiteral("Cedar#Health2026!"),
                                    QStringLiteral("https://cedar.example"),
                                    QStringLiteral("Favorite; Health"),
                                    0);
            addEntry(root, QStringLiteral("Cloudberry Drive"), QStringLiteral("alex@northstar.example"),
                     QStringLiteral("Cloud#Drive42!"), QStringLiteral("https://drive.northstar.example"), {}, 0);
            addEntry(root, QStringLiteral("Northstar Mail"), QStringLiteral("alex@northstar.example"),
                     QStringLiteral("weak"), QStringLiteral("https://mail.northstar.example"), {}, 0);
            addEntry(work, QStringLiteral("Beacon Admin"), QStringLiteral("alex.ops"),
                     QStringLiteral("Ops#Admin91!"), QStringLiteral("https://admin.beacon.example"), {}, 0);
            addEntry(finance, QStringLiteral("Rivermark Bank"), QStringLiteral("amorgan"),
                     QStringLiteral("River#Bank88!"), QStringLiteral("https://rivermark.example"),
                     QStringLiteral("Favorite"), 0);
        }
        db->updateTagList();
        db->markAsClean();
        return db;
    }

    QList<QWidget*> visibleToolbarWidgets(QToolBar* toolbar)
    {
        QList<QWidget*> widgets;
        for (QAction* action : toolbar->actions()) {
            if (action->isSeparator() || !action->isVisible()) {
                continue;
            }
            if (auto* widget = toolbar->widgetForAction(action); widget && !widget->isHidden()) {
                widgets.append(widget);
            }
        }
        return widgets;
    }

    void collectActions(const QMenu* menu, QSet<const QAction*>& out)
    {
        if (!menu) {
            return;
        }
        for (const QAction* action : menu->actions()) {
            if (action->isSeparator()) {
                continue;
            }
            if (const QMenu* sub = action->menu()) {
                collectActions(sub, out);
            } else {
                out.insert(action);
            }
        }
    }

    QHash<QString, QKeySequence> collectShortcuts(const MainWindow* window)
    {
        QHash<QString, QKeySequence> shortcuts;
        for (const QAction* action : window->findChildren<QAction*>()) {
            if (!action->objectName().isEmpty()) {
                shortcuts.insert(action->objectName(), action->shortcut());
            }
        }
        return shortcuts;
    }

    DatabaseWidget* addOpenVault(MainWindow& window, const QSharedPointer<Database>& db)
    {
        auto* tabs = window.findChild<DatabaseTabWidget*>("tabWidget");
        auto* widget = new DatabaseWidget(db, tabs);
        tabs->addDatabaseTab(widget);
        QCoreApplication::processEvents();
        return widget;
    }

    void cancelEntryEditor(EditEntryWidget* editor)
    {
        auto* buttons = editor->findChild<QDialogButtonBox*>("buttonBox");
        buttons->button(QDialogButtonBox::Cancel)->click();
    }

    void saveCompositeShot(MainWindow& window, QWidget* popup, const QString& path, const QPoint& overrideOffset = {-1, -1})
    {
        QCoreApplication::processEvents();
        QPixmap canvas = window.grab();
        if (popup && popup->isVisible()) {
            QPixmap menuShot = popup->grab();
            QPainter painter(&canvas);
            const QPoint offset = overrideOffset.x() >= 0
                                      ? overrideOffset
                                      : popup->mapToGlobal(QPoint(0, 0)) - window.mapToGlobal(QPoint(0, 0));
            painter.drawPixmap(offset, menuShot);
        }
        QVERIFY2(canvas.save(path), qPrintable(path));
    }

    class FixedClock final : public Clock
    {
    public:
        static auto install(const QDateTime& fixedTime)
        {
            setInstance(new FixedClock(fixedTime));
            return qScopeGuard([] { resetInstance(); });
        }

    private:
        explicit FixedClock(const QDateTime& fixedTime)
            : m_time(fixedTime)
        {
        }

        QDateTime currentDateTimeImpl() const override
        {
            return m_time;
        }

        QDateTime currentDateTimeUtcImpl() const override
        {
            return m_time.toUTC();
        }

        QDateTime m_time;
    };

    void setLastAccessTime(Entry* entry, const QDateTime& accessTime)
    {
        auto ti = entry->timeInfo();
        ti.setLastAccessTime(accessTime.toUTC());
        entry->setTimeInfo(ti);
    }

    QStringList collectWidgetTexts(QWidget* root)
    {
        QStringList texts;
        if (!root) {
            return texts;
        }
        auto gather = [&texts](QWidget* w) {
            texts.append(w->toolTip());
            texts.append(w->statusTip());
            texts.append(w->whatsThis());
            texts.append(w->accessibleName());
            texts.append(w->accessibleDescription());
            if (auto* label = qobject_cast<QLabel*>(w)) {
                texts.append(label->text());
            } else if (auto* button = qobject_cast<QAbstractButton*>(w)) {
                texts.append(button->text());
            } else if (auto* edit = qobject_cast<QLineEdit*>(w)) {
                texts.append(edit->text());
                texts.append(edit->placeholderText());
            }
            if (auto* iface = QAccessible::queryAccessibleInterface(w)) {
                texts.append(iface->text(QAccessible::Name));
                texts.append(iface->text(QAccessible::Description));
                texts.append(iface->text(QAccessible::Value));
                texts.append(iface->text(QAccessible::Help));
            }
        };
        gather(root);
        for (auto* child : root->findChildren<QWidget*>()) {
            gather(child);
        }
        return texts;
    }
} // namespace

class TestQaflShell : public QObject
{
    Q_OBJECT

private slots:
    void initTestCase()
    {
        QVERIFY(Crypto::init());
        QVERIFY(m_configDir.isValid());
        Config::createConfigFromFile(m_configDir.filePath("settings.ini"), m_configDir.filePath("local.ini"));
        Qafl::Settings::setFetchSiteLogos(false); // The shell fixtures use synthetic site URLs.
        config()->set(Config::GUI_ApplicationTheme, "light");
        config()->set(Config::AutoSaveAfterEveryChange, false);
        config()->set(Config::UpdateCheckMessageShown, true);
        config()->set(Config::GUI_CheckForUpdates, false);
        config()->set(Config::Messages_HidePreReleaseWarning, KEEPASSXC_VERSION);
        AutoType::createTestInstance();
        Application::bootstrap("en");
        Qafl::applyUiLayoutDirection();
        Qafl::Settings::setNeutrals(Qafl::Settings::Neutrals::Warm);
        Qafl::Settings::setListStyle(Qafl::Settings::ListStyle::Cards);
        kpxcApp->applyTheme();
    }

    void init()
    {
        config()->set(Config::GUI_ApplicationTheme, "light");
        config()->set(Config::GUI_HideToolbar, false);
        config()->set(Config::GUI_HideGroupPanel, false);
        config()->set(Config::GUI_HidePreviewPanel, false);
        config()->set(Config::GUI_HideUsernames, false);
        config()->set(Config::BackupBeforeSave, false);
        config()->set(Config::Security_LockDatabaseIdle, true);
        config()->set(Config::Security_LockDatabaseIdleSeconds, 900);
        config()->remove(Config::GUI_HideMenubar);
        config()->sync();
        QSettings ini(config()->getFileName(), QSettings::IniFormat);
        ini.remove(QStringLiteral("GUI/HideMenubar"));
        ini.sync();
        Qafl::Settings::setOpenTo(Qafl::Settings::OpenTo::Home);
        Qafl::Settings::setHomeUserName({});
        Qafl::Settings::setHomeNameAsked(false);
        Qafl::Settings::setNeutrals(Qafl::Settings::Neutrals::Warm);
        Qafl::Settings::setListStyle(Qafl::Settings::ListStyle::Cards);
        kpxcApp->applyTheme();
    }

    void cleanupTestCase()
    {
        for (auto& window : m_windows) {
            window->hide();
        }
        m_windows.clear();
    }

    void testToolbarAndClassicParity()
    {
        auto& qaflWindow = createWindow();
        const auto hideQafl = qScopeGuard([&] { qaflWindow.hide(); });
        qaflWindow.resize(1200, 760);
        Entry* selected = nullptr;
        auto db = makeDemoVault("Personal", selected);
        addOpenVault(qaflWindow, db);
        qaflWindow.show();
        QCoreApplication::processEvents();

        auto* toolbar = qaflWindow.findChild<QToolBar*>("toolBar");
        QVERIFY(toolbar);
        QCOMPARE(toolbar->height(), 52);

        const auto cleanWidgets = visibleToolbarWidgets(toolbar);
        QCOMPARE(cleanWidgets.size(), 5);
        QCOMPARE(cleanWidgets.at(0)->objectName(), QString("qaflVaultSwitcher"));
        QCOMPARE(cleanWidgets.at(1)->objectName(), QString("SearchWidget"));
        QCOMPARE(cleanWidgets.at(2)->objectName(), QString("qaflNewItem"));
        QCOMPARE(cleanWidgets.at(3)->objectName(), QString("qaflLock"));
        QCOMPARE(cleanWidgets.at(4)->objectName(), QString("qaflMore"));

        QVERIFY(!qaflWindow.findChild<QWidget*>("qaflCommandChip"));
        QVERIFY(!qaflWindow.findChild<QWidget*>("qaflSave"));
        QVERIFY(!qaflWindow.findChild<QWidget*>("qaflLockCountdown"));

        auto* switcher = qaflWindow.findChild<QToolButton*>("qaflVaultSwitcher");
        auto* searchField = qaflWindow.findChild<QWidget*>("qaflSearchField");
        auto* searchEdit = qaflWindow.findChild<QLineEdit*>("searchEdit");
        auto* searchHint = searchEdit ? searchEdit->findChild<QWidget*>("qaflSearchHint") : nullptr;
        auto* add = qaflWindow.findChild<QToolButton*>("qaflNewItem");
        auto* lock = qaflWindow.findChild<QToolButton*>("qaflLock");
        auto* more = qaflWindow.findChild<QToolButton*>("qaflMore");
        QVERIFY(switcher && searchField && searchEdit && searchHint && add && lock && more);

        QCOMPARE(switcher->width(), 220);
        QCOMPARE(switcher->height(), 36);
        QCOMPARE(searchField->maximumWidth(), 620);
        QCOMPARE(searchEdit->height(), 34);
        QCOMPARE(searchEdit->placeholderText(), QString("Search in Personal"));
        QVERIFY(searchHint->isVisible());
        QCOMPARE(searchHint->layoutDirection(), Qt::LeftToRight);
        QVERIFY(searchHint->x() > searchEdit->width() / 2);
        QCOMPARE(add->height(), 32);
        QCOMPARE(add->text(), QString("New item"));
        QVERIFY(!add->icon().isNull());
        QCOMPARE(add->iconSize(), QSize(14, 14));
        QCOMPARE(add->toolButtonStyle(), Qt::ToolButtonTextBesideIcon);
        QVERIFY(add->property("qaflPrimaryButton").toBool());
        QVERIFY(!add->property("qaflSoftButton").toBool());
        QCOMPARE(lock->size(), QSize(32, 32));
        QCOMPARE(lock->iconSize(), QSize(18, 18));
        QCOMPARE(lock->toolButtonStyle(), Qt::ToolButtonIconOnly);
        QCOMPARE(more->size(), QSize(32, 32));
        QCOMPARE(more->iconSize(), QSize(18, 18));
        QCOMPARE(more->toolButtonStyle(), Qt::ToolButtonIconOnly);
        QVERIFY(!more->icon().isNull());
        QCOMPARE(more->accessibleName(), QString("More"));

        // Ctrl+F focuses the search field.
        qaflWindow.raise();
        qaflWindow.activateWindow();
        if (!qaflWindow.isActiveWindow() && !QTest::qWaitForWindowActive(&qaflWindow, 1000)) {
            QApplication::setActiveWindow(&qaflWindow);
        }
        QTest::keyClick(&qaflWindow, Qt::Key_F, Qt::ControlModifier);
        QCoreApplication::processEvents();
        QVERIFY(searchEdit->hasFocus());

        // Ctrl+K focuses the search field and opens the live results popover.
        switcher->setFocus();
        QCoreApplication::processEvents();
        QTest::keyClick(switcher, Qt::Key_K, Qt::ControlModifier);
        QCoreApplication::processEvents();
        QVERIFY(searchEdit->hasFocus());
        auto* palette = qaflWindow.findChild<QWidget*>("qaflCommandPalette");
        QVERIFY(palette && palette->isVisible());
        QTest::keyClick(searchEdit, Qt::Key_Escape);
        QCoreApplication::processEvents();
        QVERIFY(!palette->isVisible());

        // Unsaved changes keep the top bar at the exact 5 controls (Save stays in the More menu).
        db->markAsModified();
        QCoreApplication::processEvents();
        QCOMPARE(visibleToolbarWidgets(toolbar).size(), 5);
        db->markAsClean();
        QCoreApplication::processEvents();
        QCOMPARE(visibleToolbarWidgets(toolbar).size(), 5);

        // Classic theme toolbar stays unchanged (upstream actions visible, no Qafl shell buttons).
        config()->set(Config::GUI_ApplicationTheme, "classic");
        kpxcApp->applyTheme();
        QVERIFY(!Qafl::isActive());
        auto& classicWindow = createWindow();
        const auto hideClassic = qScopeGuard([&] { classicWindow.hide(); });
        classicWindow.resize(1200, 760);
        classicWindow.show();
        QCoreApplication::processEvents();

        auto* classicToolbar = classicWindow.findChild<QToolBar*>("toolBar");
        QVERIFY(classicToolbar);
        QVERIFY(!classicWindow.findChild<QWidget*>("qaflVaultSwitcher"));
        QVERIFY(!classicWindow.findChild<QWidget*>("qaflNewItem"));
        QVERIFY(!classicWindow.findChild<QWidget*>("qaflLockCountdown"));
        QVERIFY(!classicWindow.findChild<QWidget*>("qaflMore"));
        for (const auto* actionName : {"actionDatabaseOpen",
                                       "actionDatabaseSave",
                                       "actionLockDatabaseToolbar",
                                       "actionEntryNew",
                                       "actionEntryEdit",
                                       "actionEntryDelete",
                                       "actionEntryCopyUsername",
                                       "actionEntryCopyPassword",
                                       "actionEntryCopyURL",
                                       "actionDatabaseSettings",
                                       "actionReports",
                                       "actionPasswordGenerator",
                                       "actionSettings"}) {
            auto* action = classicWindow.findChild<QAction*>(QLatin1String(actionName));
            QVERIFY2(action && classicToolbar->widgetForAction(action), actionName);
            QVERIFY2(classicToolbar->widgetForAction(action)->isVisible(), actionName);
        }
    }

    void testMoreMenuCoversAllMenubarActions()
    {
        auto& window = createWindow();
        auto* moreMenu = window.findChild<QMenu*>("qaflMoreMenu");
        QVERIFY(moreMenu);

        // Curated 4-group layout separated by dividers:
        // Group 1: New item ▸, New vault…, Open vault…
        // Group 2: Import ▸, Export ▸
        // Group 3: Settings…, Hide/Show sidebar, Keyboard shortcuts, Help ▸, More ▸
        // Group 4: Lock Qafl, Close vault, Quit
        const auto topActions = moreMenu->actions();
        QCOMPARE(topActions.size(), 16);
        QList<QAction*> nonSeparators;
        QList<int> separatorIndexes;
        for (int i = 0; i < topActions.size(); ++i) {
            if (topActions.at(i)->isSeparator()) {
                separatorIndexes.append(i);
            } else {
                nonSeparators.append(topActions.at(i));
            }
        }
        QCOMPARE(nonSeparators.size(), 13);
        QCOMPARE(separatorIndexes, (QList<int>{3, 6, 12}));

        const auto itemId = [](const QAction* action) {
            return action->menu() ? action->menu()->objectName() : action->objectName();
        };
        const QStringList expectedOrder{
            QStringLiteral("qaflMoreNewItemMenu"),
            QStringLiteral("actionDatabaseNew"),
            QStringLiteral("actionDatabaseOpen"),
            QStringLiteral("qaflMoreImportMenu"),
            QStringLiteral("menuExport"),
            QStringLiteral("actionSettings"),
            QStringLiteral("actionShowGroupPanel"),
            QStringLiteral("actionKeyboardShortcuts"),
            QStringLiteral("menuHelp"),
            QStringLiteral("qaflMoreOverflowMenu"),
            QStringLiteral("actionLockAllDatabases"),
            QStringLiteral("actionDatabaseClose"),
            QStringLiteral("actionQuit"),
        };
        QStringList actualOrder;
        for (const QAction* action : nonSeparators) {
            actualOrder.append(itemId(action));
        }
        QCOMPARE(actualOrder, expectedOrder);

        // Group 1: New item ▸ submenu contains actionEntryNew and actionGroupNew.
        auto* newItemMenu = nonSeparators.at(0)->menu();
        QVERIFY(newItemMenu && !newItemMenu->icon().isNull());
        QVERIFY(newItemMenu->actions().contains(window.findChild<QAction*>("actionEntryNew")));
        QVERIFY(newItemMenu->actions().contains(window.findChild<QAction*>("actionGroupNew")));

        // Group 2: Import ▸ and Export ▸ submenus.
        auto* importMenu = nonSeparators.at(3)->menu();
        auto* exportMenu = nonSeparators.at(4)->menu();
        QVERIFY(importMenu && !importMenu->icon().isNull());
        QVERIFY(importMenu->actions().contains(window.findChild<QAction*>("actionImport")));
        QVERIFY(exportMenu && !exportMenu->icon().isNull());

        // Group 3: Keyboard shortcuts, Help ▸, and More ▸ (containing Watchtower, Password generator, Emergency sheet, Vault ▸, etc.).
        auto* helpMenu = nonSeparators.at(8)->menu();
        auto* overflowMenu = nonSeparators.at(9)->menu();
        QVERIFY(helpMenu && !helpMenu->icon().isNull());
        QVERIFY(overflowMenu && !overflowMenu->icon().isNull());
        QSet<const QAction*> overflowActions;
        collectActions(overflowMenu, overflowActions);
        auto* watchtower = window.findChild<QAction*>("actionWatchtower");
        auto* generator = window.findChild<QAction*>("actionPasswordGenerator");
        auto* emergencySheet = window.findChild<QAction*>("actionEmergencySheet");
        QVERIFY(watchtower && generator && emergencySheet);
        QVERIFY(overflowActions.contains(watchtower));
        QVERIFY(overflowActions.contains(generator));
        QVERIFY(overflowActions.contains(emergencySheet));

        // Walk both trees and verify every menubar action is reachable from More, while classic menubar stays intact.
        QStringList menubarNames;
        QSet<const QAction*> menubarActions;
        for (const QAction* top : window.menuBar()->actions()) {
            if (top->menu()) {
                menubarNames.append(top->menu()->objectName());
                collectActions(top->menu(), menubarActions);
            }
        }
        QCOMPARE(menubarNames,
                 (QStringList{"menuFile", "menuEntries", "menuGroups", "menuTools", "menuView", "menuHelp"}));

        QSet<const QAction*> moreActions;
        collectActions(moreMenu, moreActions);
        QVERIFY(!menubarActions.isEmpty());
        for (const QAction* action : menubarActions) {
            QVERIFY2(moreActions.contains(action), qPrintable(action->objectName() + " / " + action->text()));
        }

        // Arabic RTL mirroring and localized submenu labels.
        {
            const auto translators = installTestLanguage("ar");
            kpxcApp->applyTheme();
            auto& arWindow = createWindow();
            auto* arMore = arWindow.findChild<QMenu*>("qaflMoreMenu");
            QVERIFY(arMore);
            QCOMPARE(arMore->layoutDirection(), Qt::RightToLeft);
            auto* arNewItem = arWindow.findChild<QMenu*>("qaflMoreNewItemMenu");
            auto* arImport = arWindow.findChild<QMenu*>("qaflMoreImportMenu");
            auto* arOverflow = arWindow.findChild<QMenu*>("qaflMoreOverflowMenu");
            auto* arVault = arWindow.findChild<QMenu*>("qaflMoreVaultMenu");
            QVERIFY(arNewItem && arImport && arOverflow && arVault);
            QCOMPARE(arNewItem->title(), QStringLiteral("عنصر جديد"));
            QCOMPARE(arImport->title(), QStringLiteral("استيراد"));
            QCOMPARE(arOverflow->title(), QStringLiteral("المزيد"));
            QCOMPARE(arVault->title(), QStringLiteral("الخزنة"));
        }

        // Classic theme has no Qafl More menu and keeps identical action shortcuts.
        QTest::qWait(20);
        const auto qaflShortcuts = collectShortcuts(&window);
        config()->set(Config::GUI_ApplicationTheme, "classic");
        kpxcApp->applyTheme();
        auto& classicWindow = createWindow();
        QTest::qWait(20);
        QVERIFY(!classicWindow.findChild<QMenu*>("qaflMoreMenu"));
        for (const char* name : {"actionEntryNew",
                                 "actionDatabaseNew",
                                 "actionDatabaseOpen",
                                 "actionSettings",
                                 "actionLockAllDatabases",
                                 "actionDatabaseClose",
                                 "actionQuit"}) {
            auto* classicAction = classicWindow.findChild<QAction*>(QLatin1String(name));
            QVERIFY2(classicAction, name);
            QCOMPARE(qaflShortcuts.value(QLatin1String(name)), classicAction->shortcut());
        }
    }

    void testShortcutParity()
    {
        auto& qaflWindow = createWindow();
        QTest::qWait(20);
        const auto qaflShortcuts = collectShortcuts(&qaflWindow);

        config()->set(Config::GUI_ApplicationTheme, "classic");
        kpxcApp->applyTheme();
        auto& classicWindow = createWindow();
        QTest::qWait(20);
        const auto classicShortcuts = collectShortcuts(&classicWindow);

        QVERIFY(!classicShortcuts.isEmpty());
        for (auto it = classicShortcuts.cbegin(); it != classicShortcuts.cend(); ++it) {
            QVERIFY2(qaflShortcuts.contains(it.key()), qPrintable(it.key()));
            QCOMPARE(qaflShortcuts.value(it.key()), it.value());
        }
    }

    void testHiddenToolbarActionsStillTrigger()
    {
        config()->set(Config::Security_ClearClipboard, true);
        config()->set(Config::Security_ClearClipboardTimeout, 10);
        config()->set(Config::Security_NoConfirmMoveEntryToRecycleBin, false);

        auto& window = createWindow();
        const auto hideWindow = qScopeGuard([&] { window.hide(); });
        window.resize(1200, 760);

        // Save a real temp vault so Save and Lock operate on a backed .kdbx file.
        Entry* selected = nullptr;
        auto db = makeDemoVault("FlowVault", selected);
        const QString vaultPath = m_configDir.filePath("flow-vault.kdbx");
        QVERIFY(db->saveAs(vaultPath));
        QVERIFY(!db->isModified());

        auto* dbWidget = addOpenVault(window, db);
        window.show();
        QCoreApplication::processEvents();

        auto* toolbar = window.findChild<QToolBar*>("toolBar");
        auto* newItemButton = window.findChild<QToolButton*>("qaflNewItem");
        auto* lockButton = window.findChild<QToolButton*>("qaflLock");
        auto* moreMenu = window.findChild<QMenu*>("qaflMoreMenu");
        auto* saveAction = window.findChild<QAction*>("actionDatabaseSave");
        auto* copyPassword = window.findChild<QAction*>("actionEntryCopyPassword");
        auto* editEntry = window.findChild<QAction*>("actionEntryEdit");
        auto* deleteEntry = window.findChild<QAction*>("actionEntryDelete");
        QVERIFY(toolbar && newItemButton && lockButton && moreMenu && saveAction && copyPassword && editEntry && deleteEntry);
        QVERIFY(!toolbar->actions().contains(saveAction));
        QVERIFY(!toolbar->actions().contains(copyPassword));
        QVERIFY(!toolbar->actions().contains(editEntry));
        QVERIFY(!toolbar->actions().contains(deleteEntry));

        // 1. Create an entry via the "+ New item" button.
        const int beforeCount = db->rootGroup()->entries().size();
        newItemButton->click();
        auto* pickerSearch = newItemButton->findChild<QLineEdit*>("qaflNewItemSearch");
        QVERIFY(pickerSearch && pickerSearch->isVisible());
        QTest::keyClick(pickerSearch, Qt::Key_Return);
        QTRY_COMPARE(dbWidget->currentMode(), DatabaseWidget::Mode::EditEntryMode);
        auto* editWidget = dbWidget->findChild<EditEntryWidget*>("editEntryWidget");
        QVERIFY(editWidget);
        auto* titleEdit = editWidget->findChild<QLineEdit*>("titleEdit");
        auto* passwordWidget = editWidget->findChild<PasswordWidget*>("passwordEdit");
        auto* passwordEdit = passwordWidget ? passwordWidget->findChild<QLineEdit*>("passwordEdit") : nullptr;
        auto* buttonBox = editWidget->findChild<QDialogButtonBox*>("buttonBox");
        QVERIFY(titleEdit && passwordEdit && buttonBox);
        titleEdit->setText(QStringLiteral("Shell Created Item"));
        passwordEdit->setText(QStringLiteral("QaflShell#Secret99"));
        buttonBox->button(QDialogButtonBox::Ok)->click();
        QCoreApplication::processEvents();
        QCOMPARE(dbWidget->currentMode(), DatabaseWidget::Mode::ViewMode);
        QCOMPARE(db->rootGroup()->entries().size(), beforeCount + 1);

        Entry* created = nullptr;
        for (Entry* entry : db->rootGroup()->entries()) {
            if (entry->title() == QStringLiteral("Shell Created Item")) {
                created = entry;
                break;
            }
        }
        QVERIFY(created);

        // 2. Edit the entry via Ctrl+E (with Edit toolbar button hidden).
        dbWidget->entryView()->setCurrentEntry(created);
        dbWidget->entryView()->setFocus();
        QCoreApplication::processEvents();
        QTest::keyClick(dbWidget->entryView(), Qt::Key_E, Qt::ControlModifier);
        QCoreApplication::processEvents();
        // Qafl edits existing items in place in the details card (Q2-EDIT), so the mode stays ViewMode.
        QTRY_VERIFY(Qafl::Edit::isEditing(dbWidget));
        QCOMPARE(dbWidget->currentMode(), DatabaseWidget::Mode::ViewMode);
        auto* inlineTitle = dbWidget->findChild<QLineEdit*>("qaflEditTitle");
        auto* inlineSave = dbWidget->findChild<QPushButton*>("qaflEditSave");
        QVERIFY(inlineTitle && inlineSave);
        inlineTitle->setText(QStringLiteral("Shell Edited Item"));
        inlineSave->click();
        QCoreApplication::processEvents();
        QTRY_VERIFY(!Qafl::Edit::isEditing(dbWidget));
        QCOMPARE(created->title(), QStringLiteral("Shell Edited Item"));

        // 3. Copy the password via Ctrl+C with the toolbar button hidden; verify value + clear timer started.
        dbWidget->entryView()->setCurrentEntry(created);
        dbWidget->entryView()->setFocus();
        QCoreApplication::processEvents();
        clipboard()->clearCopiedText();
        QApplication::clipboard()->clear();
        QTest::keyClick(dbWidget->entryView(), Qt::Key_C, Qt::ControlModifier);
        QTRY_COMPARE(QApplication::clipboard()->text(), QStringLiteral("QaflShell#Secret99"));
        QVERIFY(clipboard()->secondsToClear() > 0);
        clipboard()->clearCopiedText();
        QApplication::clipboard()->clear();

        // 4. Delete the entry via the More menu (More > Entries > Delete).
        QMenu* overflowSubmenu = nullptr;
        for (QAction* act : moreMenu->actions()) {
            if (act->menu() && act->menu()->objectName() == QStringLiteral("qaflMoreOverflowMenu")) {
                overflowSubmenu = act->menu();
                break;
            }
        }
        QVERIFY(overflowSubmenu);
        QMenu* entriesSubmenu = nullptr;
        for (QAction* act : overflowSubmenu->actions()) {
            if (act->menu() && act->menu()->objectName() == QStringLiteral("menuEntries")) {
                entriesSubmenu = act->menu();
                break;
            }
        }
        QVERIFY(entriesSubmenu);
        QVERIFY(entriesSubmenu->actions().contains(deleteEntry));
        QVERIFY(deleteEntry->isEnabled());
        MessageBox::setNextAnswer(MessageBox::Move);
        deleteEntry->trigger();
        QCoreApplication::processEvents();
        QVERIFY(created->isRecycled());
        QCOMPARE(db->rootGroup()->entries().size(), beforeCount);

        // 5. Save via the More menu (More > Vault > Save) after changes.
        QMenu* vaultSubmenu = nullptr;
        for (QAction* act : overflowSubmenu->actions()) {
            if (act->menu() && act->menu()->objectName() == QStringLiteral("qaflMoreVaultMenu")) {
                vaultSubmenu = act->menu();
                break;
            }
        }
        QVERIFY(vaultSubmenu);
        QVERIFY(vaultSubmenu->actions().contains(saveAction));
        QVERIFY(db->isModified());
        QVERIFY(saveAction->isEnabled());
        saveAction->trigger();
        QTRY_VERIFY(!db->isModified());

        // 6. Lock via the Lock icon button.
        QVERIFY(lockButton->isEnabled());
        lockButton->click();
        QTRY_VERIFY(dbWidget->isLocked());
    }

    void testVaultSwitcherAndTabBar()
    {
        auto& window = createWindow();
        const auto hideWindow = qScopeGuard([&] { window.hide(); });
        window.resize(1200, 760);
        Entry* entry1 = nullptr;
        Entry* entry2 = nullptr;
        auto db1 = makeDemoVault("Personal Vault", entry1);
        auto db2 = makeDemoVault("Work Vault", entry2);
        QVERIFY(db1->saveAs(m_configDir.filePath("personal-switcher.kdbx")));
        QVERIFY(db2->saveAs(m_configDir.filePath("work-switcher.kdbx")));
        addOpenVault(window, db1);
        addOpenVault(window, db2);
        window.show();
        QCoreApplication::processEvents();

        auto* tabs = window.findChild<DatabaseTabWidget*>("tabWidget");
        auto* tabBar = tabs->findChild<QTabBar*>(QString(), Qt::FindDirectChildrenOnly);
        auto* switcher = window.findChild<QToolButton*>("qaflVaultSwitcher");
        auto* vaultMenu = window.findChild<QMenu*>("qaflVaultMenu");
        QVERIFY(tabs && tabBar && switcher && vaultMenu);
        QCOMPARE(tabs->count(), 2);
        QVERIFY(!tabBar->isVisible());
        QCOMPARE(switcher->text(), QString("Work Vault"));

        vaultMenu->popup(switcher->mapToGlobal(QPoint(0, switcher->height())));
        QCoreApplication::processEvents();
        const auto actions = vaultMenu->actions();
        QCOMPARE(actions.size(), 6);
        QVERIFY(actions.at(0)->isCheckable() && !actions.at(0)->isChecked());
        QVERIFY(actions.at(1)->isCheckable() && actions.at(1)->isChecked());
        QVERIFY(actions.at(2)->isSeparator());
        QVERIFY(actions.at(3)->text().startsWith(QStringLiteral("Open vault")));
        QVERIFY(actions.at(4)->text().startsWith(QStringLiteral("New vault")));
        QVERIFY(actions.at(5)->text().startsWith(QStringLiteral("Close vault")));

        actions.at(0)->trigger();
        vaultMenu->hide();
        QCoreApplication::processEvents();
        QCOMPARE(tabs->currentIndex(), 0);
        QCOMPARE(switcher->text(), QString("Personal Vault"));

        // Ctrl+2 switches back to second vault.
        QTest::keyClick(&window, Qt::Key_2, Qt::ControlModifier);
        QCoreApplication::processEvents();
        QCOMPARE(tabs->currentIndex(), 1);
        QCOMPARE(switcher->text(), QString("Work Vault"));

        // Classic theme shows the tab bar when two vaults are open.
        config()->set(Config::GUI_ApplicationTheme, "classic");
        kpxcApp->applyTheme();
        auto& classicWindow = createWindow();
        const auto hideClassic = qScopeGuard([&] { classicWindow.hide(); });
        classicWindow.resize(1200, 760);
        addOpenVault(classicWindow, makeVault("First"));
        addOpenVault(classicWindow, makeVault("Second"));
        classicWindow.show();
        QCoreApplication::processEvents();
        auto* classicTabs = classicWindow.findChild<DatabaseTabWidget*>("tabWidget");
        auto* classicTabBar = classicTabs->findChild<QTabBar*>(QString(), Qt::FindDirectChildrenOnly);
        QVERIFY(classicTabBar && classicTabBar->isVisible());
    }

    void testMenubarDefaultHiddenAndAltAndSetting()
    {
        // Default in Qafl: menubar hidden.
        {
            auto& window = createWindow();
            const auto hideWindow = qScopeGuard([&] { window.hide(); });
            window.resize(1100, 700);
            window.show();
            QCoreApplication::processEvents();

            auto* showMenubar = window.findChild<QAction*>("actionShowMenubar");
            QVERIFY(showMenubar);
            QCOMPARE(showMenubar->isChecked(), false);
            QCOMPARE(window.menuBar()->maximumHeight(), 0);

            // Pressing and releasing Alt shows the menu bar.
            // Note: QKeyEvent::modifiers() XORs Qt::AltModifier for Key_Alt, matching platform key events.
            window.activateWindow();
            QCoreApplication::processEvents();
            QKeyEvent press(QEvent::KeyPress, Qt::Key_Alt, Qt::NoModifier);
            QKeyEvent release(QEvent::KeyRelease, Qt::Key_Alt, Qt::AltModifier);
            QCoreApplication::sendEvent(&window, &press);
            QCoreApplication::sendEvent(&window, &release);
            QVERIFY(window.menuBar()->maximumHeight() > 0);
            QCoreApplication::processEvents();

            // Turning "Show menubar" on persists and wins on next launch.
            showMenubar->setChecked(true);
            QCoreApplication::processEvents();
            QVERIFY(window.menuBar()->maximumHeight() > 0);
        }

        // Next MainWindow respects the user's "Show menubar" = on choice.
        {
            auto& window = createWindow();
            const auto hideWindow = qScopeGuard([&] { window.hide(); });
            window.show();
            QCoreApplication::processEvents();
            auto* showMenubar = window.findChild<QAction*>("actionShowMenubar");
            QVERIFY(showMenubar && showMenubar->isChecked());
            QVERIFY(window.menuBar()->maximumHeight() > 0);
        }
    }

    void testSidebarNavigationAndRecycleBin()
    {
        auto& window = createWindow();
        const auto hideWindow = qScopeGuard([&] { window.hide(); });
        window.resize(1200, 760);
        Entry* selected = nullptr;
        auto db = makeDemoVault("Personal", selected);
        auto* dbWidget = addOpenVault(window, db);
        window.show();
        QCoreApplication::processEvents();

        auto* home = dbWidget->findChild<QToolButton*>("qaflHome");
        auto* all = dbWidget->findChild<QToolButton*>("qaflAllItems");
        auto* favorites = dbWidget->findChild<QToolButton*>("qaflFavorites");
        auto* safety = dbWidget->findChild<QToolButton*>("qaflSafetyCheck");
        auto* foldersHeader = dbWidget->findChild<QLabel*>("qaflFoldersHeader");
        auto* recycle = dbWidget->findChild<QToolButton*>("qaflRecycleBin");
        auto* tagsHeader = dbWidget->findChild<QAbstractButton*>("qaflTagsHeader");
        auto* tagView = dbWidget->findChild<TagView*>("tagView");
        QVERIFY(home && all && favorites && safety && foldersHeader && recycle && tagsHeader && tagView);

        QCOMPARE(home->height(), 36);
        QCOMPARE(all->height(), 36);
        QCOMPARE(favorites->height(), 36);
        QCOMPARE(safety->height(), 36);
        QCOMPARE(recycle->height(), 36);
        QVERIFY(recycle->isVisible());
        QCOMPARE(tagsHeader->text(), QStringLiteral("Tags and searches"));
        QCOMPARE(tagsHeader->accessibleName(), QStringLiteral("Tags and searches"));

        // Recycle Bin row is hidden in the Folders tree view while still present in the model.
        auto* groupModel = qobject_cast<GroupModel*>(dbWidget->groupView()->model());
        QVERIFY(groupModel);
        auto* bin = db->metadata()->recycleBin();
        QVERIFY(bin);
        const QModelIndex binIndex = groupModel->index(bin);
        QVERIFY(binIndex.isValid());
        QVERIFY(dbWidget->groupView()->isRowHidden(binIndex.row(), binIndex.parent()));
        QVERIFY(dbWidget->groupView()->visualRect(binIndex).isEmpty());

        // Add a recycled entry and a saved search to verify both behaviors.
        auto* trashed = addEntry(bin, QStringLiteral("Old Account"), QStringLiteral("old.user"));
        QVERIFY(trashed);
        db->metadata()->addSavedSearch(QStringLiteral("Custom Search"), QStringLiteral("title:Cedar"));
        QCoreApplication::processEvents();

        // Tags and searches section hides All Entries and Favorites, keeping all other rows visible.
        QStringList visibleTagRows;
        QStringList hiddenTagRows;
        for (int row = 0; row < tagView->model()->rowCount(); ++row) {
            const QString label = tagView->model()->index(row, 0).data(Qt::DisplayRole).toString();
            if (tagView->isRowHidden(row)) {
                hiddenTagRows.append(label);
            } else {
                visibleTagRows.append(label);
            }
        }
        QVERIFY(hiddenTagRows.contains(QStringLiteral("Favorites")));
        QVERIFY(hiddenTagRows.contains(QStringLiteral("All Entries")));
        QCOMPARE(hiddenTagRows.size(), 2);
        for (const QString& expected : {QStringLiteral("Clear Search"),
                                        QStringLiteral("Expired"),
                                        QStringLiteral("Weak Passwords"),
                                        QStringLiteral("TOTP Entries"),
                                        QStringLiteral("Custom Search"),
                                        QStringLiteral("Health")}) {
            QVERIFY2(visibleTagRows.contains(expected), qPrintable(expected));
        }

        // Vertical order top to bottom.
        const auto yOf = [&](QWidget* w) { return w->mapTo(&window, QPoint(0, 0)).y(); };
        QVERIFY(yOf(home) < yOf(all));
        QVERIFY(yOf(all) < yOf(favorites));
        QVERIFY(yOf(favorites) < yOf(safety));
        QVERIFY(yOf(safety) < yOf(foldersHeader));
        QVERIFY(yOf(foldersHeader) < yOf(dbWidget->groupView()));
        QVERIFY(yOf(dbWidget->groupView()) < yOf(recycle));
        QVERIFY(yOf(recycle) < yOf(tagsHeader));

        // All items.
        all->click();
        QCoreApplication::processEvents();
        QCOMPARE(dbWidget->getCurrentSearch(), QString("*"));
        QVERIFY(all->isChecked());
        QVERIFY(!favorites->isChecked());

        // Favorites.
        favorites->click();
        QCoreApplication::processEvents();
        QCOMPARE(dbWidget->getCurrentSearch(), QString("tag:\"Favorite\""));
        QVERIFY(favorites->isChecked());
        QVERIFY(!all->isChecked());

        // Safety check opens Watchtower page in Reports.
        safety->click();
        QCoreApplication::processEvents();
        QCOMPARE(dbWidget->currentMode(), DatabaseWidget::Mode::ReportsMode);
        auto* watchtower = dbWidget->findChild<QWidget*>("qaflWatchtower");
        QVERIFY(watchtower && watchtower->isVisible());
        dbWidget->switchToMainView();
        QCoreApplication::processEvents();

        // Recycle bin selects the recycle bin group and displays its items.
        recycle->click();
        QCoreApplication::processEvents();
        QCOMPARE(dbWidget->currentGroup(), bin);
        QVERIFY(recycle->isChecked());
        QVERIFY(dbWidget->entryView()->indexFromEntry(trashed).isValid());

        // Vault without a recycle bin hides the Recycle bin row.
        auto noBinDb = makeVault("Minimal", false);
        auto* noBinWidget = addOpenVault(window, noBinDb);
        QCoreApplication::processEvents();
        auto* noBinRecycle = noBinWidget->findChild<QToolButton*>("qaflRecycleBin");
        QVERIFY(noBinRecycle);
        QVERIFY(noBinRecycle->isHidden());

        // Classic theme shows Recycle Bin in the folder tree and all upstream rows in Searches and Tags.
        config()->set(Config::GUI_ApplicationTheme, "classic");
        kpxcApp->applyTheme();
        auto& classicWindow = createWindow();
        const auto hideClassic = qScopeGuard([&] { classicWindow.hide(); });
        classicWindow.resize(1200, 760);
        Entry* classicSelected = nullptr;
        auto classicDb = makeDemoVault("ClassicVault", classicSelected);
        auto* classicDbWidget = addOpenVault(classicWindow, classicDb);
        classicWindow.show();
        QCoreApplication::processEvents();

        auto* classicGroupModel = qobject_cast<GroupModel*>(classicDbWidget->groupView()->model());
        QVERIFY(classicGroupModel);
        const QModelIndex classicBinIndex = classicGroupModel->index(classicDb->metadata()->recycleBin());
        QVERIFY(classicBinIndex.isValid());
        QVERIFY(!classicDbWidget->groupView()->isRowHidden(classicBinIndex.row(), classicBinIndex.parent()));
        QVERIFY(!classicDbWidget->groupView()->visualRect(classicBinIndex).isEmpty());

        auto* classicTagView = classicDbWidget->findChild<TagView*>("tagView");
        QVERIFY(classicTagView);
        bool sawClassicAllEntries = false;
        for (int row = 0; row < classicTagView->model()->rowCount(); ++row) {
            QVERIFY(!classicTagView->isRowHidden(row));
            if (classicTagView->model()->index(row, 0).data(Qt::DisplayRole).toString()
                == QStringLiteral("All Entries")) {
                sawClassicAllEntries = true;
            }
        }
        QVERIFY(sawClassicAllEntries);
        QVERIFY(!classicDbWidget->findChild<QAbstractButton*>("qaflTagsHeader"));
    }

    void testKeyboardTabOrderAndAccessibility()
    {
        auto& window = createWindow();
        const auto hideWindow = qScopeGuard([&] { window.hide(); });
        window.resize(1200, 760);
        Entry* selected = nullptr;
        auto db1 = makeDemoVault("Personal", selected);
        auto db2 = makeVault("Second", true);
        auto* dbWidget = addOpenVault(window, db1);
        window.show();
        QCoreApplication::processEvents();

        // Every toolbar button has accessible name & tooltip; shortcutted buttons include their shortcut.
        for (const auto* name : {"qaflVaultSwitcher", "qaflNewItem", "qaflLock", "qaflMore"}) {
            auto* button = window.findChild<QToolButton*>(QLatin1String(name));
            QVERIFY2(button, name);
            QVERIFY2(!button->accessibleName().isEmpty(), name);
            QVERIFY2(!button->toolTip().isEmpty(), name);
        }
        auto* lock = window.findChild<QToolButton*>("qaflLock");
        auto* lockAction = window.findChild<QAction*>("actionLockDatabase");
        QVERIFY(lock->toolTip().contains(lockAction->shortcut().toString(QKeySequence::NativeText)));

        // Verify Tab order with 1 vault AND with 2 vaults: search -> sidebar -> list -> details -> search.
        auto verifyCycle = [&] {
            auto* searchEdit = window.findChild<QLineEdit*>("searchEdit");
            auto* home = dbWidget->findChild<QToolButton*>("qaflHome");
            auto* all = dbWidget->findChild<QToolButton*>("qaflAllItems");
            auto* entryView = dbWidget->entryView();
            auto* preview = dbWidget->findChild<QWidget*>("previewWidget");
            QVERIFY(searchEdit && home && all && entryView && preview);

            searchEdit->setFocus();
            QCoreApplication::processEvents();
            QVERIFY(searchEdit->hasFocus());

            QTest::keyClick(searchEdit, Qt::Key_Tab);
            QCoreApplication::processEvents();
            QCOMPARE(QApplication::focusWidget(), static_cast<QWidget*>(home));

            QTest::keyClick(home, Qt::Key_Tab);
            QCoreApplication::processEvents();
            QCOMPARE(QApplication::focusWidget(), static_cast<QWidget*>(all));

            bool sawList = false;
            bool sawDetails = false;
            bool wrappedToSearch = false;
            for (int step = 0; step < 25; ++step) {
                QTest::keyClick(QApplication::focusWidget(), Qt::Key_Tab);
                QCoreApplication::processEvents();
                QWidget* focused = QApplication::focusWidget();
                if (focused == entryView) {
                    sawList = true;
                } else if (focused == preview || preview->isAncestorOf(focused)) {
                    QVERIFY(sawList);
                    sawDetails = true;
                } else if (focused == searchEdit && sawDetails) {
                    wrappedToSearch = true;
                    break;
                }
            }
            QVERIFY(sawList);
            QVERIFY(sawDetails);
            QVERIFY(wrappedToSearch);
        };

        dbWidget->entryView()->clearSelection();
        dbWidget->entryView()->setCurrentEntry(selected);
        QCoreApplication::processEvents();
        verifyCycle();

        // Add second vault, switch back to first, and verify Tab cycle still skips hidden tab bar cleanly.
        addOpenVault(window, db2);
        auto* tabs = window.findChild<DatabaseTabWidget*>("tabWidget");
        tabs->setCurrentWidget(dbWidget);
        QCoreApplication::processEvents();
        verifyCycle();
    }

    void testRtlMirroringAndArabic()
    {
        const auto translators = installTestLanguage("ar");
        kpxcApp->applyTheme();
        QCOMPARE(QApplication::layoutDirection(), Qt::RightToLeft);

        auto& window = createWindow();
        const auto hideWindow = qScopeGuard([&] { window.hide(); });
        window.resize(1200, 760);
        Entry* selected = nullptr;
        auto db = makeDemoVault(QStringLiteral("الخزنة الشخصية"), selected, true);
        auto* dbWidget = addOpenVault(window, db);
        window.show();
        QCoreApplication::processEvents();

        auto* switcher = window.findChild<QToolButton*>("qaflVaultSwitcher");
        auto* add = window.findChild<QToolButton*>("qaflNewItem");
        auto* more = window.findChild<QToolButton*>("qaflMore");
        auto* searchEdit = window.findChild<QLineEdit*>("searchEdit");
        auto* searchHint = searchEdit ? searchEdit->findChild<QWidget*>("qaflSearchHint") : nullptr;
        auto* safety = dbWidget->findChild<QToolButton*>("qaflSafetyCheck");
        auto* tagsHeader = dbWidget->findChild<QAbstractButton*>("qaflTagsHeader");
        QVERIFY(switcher && add && more && searchEdit && searchHint && safety && tagsHeader);

        QCOMPARE(add->text(), QStringLiteral("عنصر جديد"));
        QVERIFY(!add->icon().isNull());
        QCOMPARE(add->iconSize(), QSize(14, 14));
        QCOMPARE(searchEdit->placeholderText(), QStringLiteral("ابحث في الخزنة الشخصية"));
        QCOMPARE(safety->text(), QStringLiteral("فحص الأمان"));
        QCOMPARE(tagsHeader->text(), QStringLiteral("الوسوم وعمليات البحث"));
        QCOMPARE(searchHint->layoutDirection(), Qt::LeftToRight);
        QVERIFY(searchHint->isVisible());
        QVERIFY(searchHint->x() < searchEdit->width() / 2);

        const int switcherX = switcher->mapTo(&window, QPoint(0, 0)).x();
        const int moreX = more->mapTo(&window, QPoint(0, 0)).x();
        QVERIFY2(switcherX > moreX, qPrintable(QStringLiteral("switcherX=%1 moreX=%2").arg(switcherX).arg(moreX)));
    }

    void testFillHonorsAutoTypeConfirmation()
    {
        const auto askBeforeTest = config()->get(Config::Security_AutoTypeAsk);
        const auto skipBeforeTest = config()->get(Config::Security_AutoTypeSkipMainWindowConfirmation);
        const auto delayBeforeTest = config()->get(Config::AutoTypeStartDelay);
        const auto restore = qScopeGuard([&] {
            config()->set(Config::Security_AutoTypeAsk, askBeforeTest);
            config()->set(Config::Security_AutoTypeSkipMainWindowConfirmation, skipBeforeTest);
            config()->set(Config::AutoTypeStartDelay, delayBeforeTest);
            MessageBox::setNextAnswer(MessageBox::NoButton);
        });
        config()->set(Config::Security_AutoTypeSkipMainWindowConfirmation, false);
        config()->set(Config::AutoTypeStartDelay, 100);

        auto* platform = dynamic_cast<AutoTypePlatformTest*>(autoType()->platform());
        QVERIFY(platform);
        platform->clearActions();

        auto& window = createWindow();
        const auto hideWindow = qScopeGuard([&] { window.hide(); });
        window.resize(1280, 800);
        Entry* entry = nullptr;
        const auto db = makeDemoVault("Confirmation", entry);
        entry->setDefaultAutoTypeSequence(QStringLiteral("fixture"));
        auto* dbWidget = addOpenVault(window, db);
        window.show();
        auto* preview = dbWidget->findChild<QWidget*>("previewWidget");
        QVERIFY(preview);
        preview->show();
        dbWidget->entryView()->setCurrentEntry(entry);
        auto* fill = dbWidget->findChild<QPushButton*>("qaflFillButton");
        QVERIFY(fill);
        QTRY_VERIFY(fill->isVisible() && fill->isEnabled());

        // If the Fill confirmation consumed the injected answer, this probe opens a real dialog.
        // Dismiss it inside the nested event loop so the test can distinguish the two cases.
        const auto probeAnswer = [&] {
            QTimer dismiss;
            dismiss.setSingleShot(true);
            bool shown = false;
            connect(&dismiss, &QTimer::timeout, &window, [&] {
                if (auto* prompt = qobject_cast<QMessageBox*>(QApplication::activeModalWidget())) {
                    shown = true;
                    prompt->reject();
                }
            });
            dismiss.start(0);
            const auto answer = MessageBox::question(&window, "Test probe", "Was the test answer consumed?");
            return std::make_pair(shown, answer);
        };

        config()->set(Config::Security_AutoTypeAsk, true);
        MessageBox::setNextAnswer(MessageBox::No);
        fill->click();
        QCOMPARE(platform->actionCount(), 0);
        QVERIFY(probeAnswer().first);

        config()->set(Config::Security_AutoTypeAsk, false);
        MessageBox::setNextAnswer(MessageBox::No);
        fill->click();
        QVERIFY(platform->actionCount() > 0);
        const auto unusedAnswer = probeAnswer();
        QVERIFY(!unusedAnswer.first);
        QCOMPARE(unusedAnswer.second, MessageBox::No);
    }

    void testFillButtonInDetailsHeader()
    {
        auto& window = createWindow();
        const auto hideWindow = qScopeGuard([&] { window.hide(); });
        window.resize(1280, 800);
        Entry* selected = nullptr;
        auto db = makeDemoVault("Personal", selected);
        auto* noAutoType = addEntry(db->rootGroup(),
                                    QStringLiteral("Manual Login"),
                                    QStringLiteral("manual@example.com"),
                                    QStringLiteral("Manual#Pass77!"));
        noAutoType->setAutoTypeEnabled(false);
        auto* dbWidget = addOpenVault(window, db);
        window.show();
        if (auto* preview = dbWidget->findChild<QWidget*>("previewWidget")) {
            preview->show();
        }
        dbWidget->entryView()->clearSelection();
        dbWidget->entryView()->setCurrentEntry(selected);
        QCoreApplication::processEvents();

        auto* autoTypeAction = window.findChild<QAction*>("actionEntryAutoType");
        auto* editAction = window.findChild<QAction*>("actionEntryEdit");
        auto* fillButton = dbWidget->findChild<QPushButton*>("qaflFillButton");
        auto* editButton = dbWidget->findChild<QPushButton*>("qaflEditButton");
        auto* favoriteButton = dbWidget->findChild<QToolButton*>("qaflFavoriteButton");
        auto* moreButton = dbWidget->findChild<QToolButton*>("qaflItemMoreButton");
        auto* breadcrumb = dbWidget->findChild<QLabel*>("qaflEntryGroupPath");
        auto* newItemButton = window.findChild<QToolButton*>("qaflNewItem");
        QVERIFY(autoTypeAction && editAction && fillButton && editButton && favoriteButton && moreButton && breadcrumb
                && newItemButton);

        // Style and placement: breadcrumb | star, Fill (secondary), Edit (primary), ⋯.
        QVERIFY(autoTypeAction->isEnabled());
        QVERIFY(fillButton->isVisible());
        QVERIFY(fillButton->isEnabled());
        QCOMPARE(fillButton->height(), 32);
        QCOMPARE(fillButton->iconSize(), QSize(15, 15));
        QVERIFY(!fillButton->icon().isNull());
        QCOMPARE(fillButton->text(), QStringLiteral("Fill"));
        QCOMPARE(fillButton->accessibleName(), QStringLiteral("Fill"));
        QCOMPARE(fillButton->toolTip(), QStringLiteral("Fill into the previous window (Ctrl+Shift+V)"));
        QVERIFY(!fillButton->property("qaflPrimaryButton").toBool());
        QVERIFY(fillButton->property("qaflSecondaryButton").toBool());

        QVERIFY(editAction->isEnabled());
        QVERIFY(editButton->isVisible());
        QVERIFY(editButton->isEnabled());
        QCOMPARE(editButton->height(), 32);
        QCOMPARE(editButton->iconSize(), QSize(15, 15));
        QVERIFY(!editButton->icon().isNull());
        QVERIFY(editButton->font().weight() >= QFont::DemiBold);
        QCOMPARE(editButton->text(), QStringLiteral("Edit"));
        QCOMPARE(editButton->accessibleName(), QStringLiteral("Edit"));
        QVERIFY(editButton->property("qaflPrimaryButton").toBool());

        QTRY_VERIFY(breadcrumb->isVisible() && breadcrumb->width() > 0);
        const int crumbX = breadcrumb->mapTo(&window, QPoint(0, 0)).x();
        const int starX = favoriteButton->mapTo(&window, QPoint(0, 0)).x();
        const int fillX = fillButton->mapTo(&window, QPoint(0, 0)).x();
        const int editX = editButton->mapTo(&window, QPoint(0, 0)).x();
        const int moreX = moreButton->mapTo(&window, QPoint(0, 0)).x();
        QVERIFY(crumbX < starX);
        QVERIFY(starX < fillX);
        QVERIFY(fillX < editX);
        QVERIFY(editX < moreX);

        // "Edit" and "+ New item" are primary accent buttons; "Fill" is secondary (not accent-filled).
        QVERIFY(newItemButton->property("qaflPrimaryButton").toBool());
        QVERIFY(!newItemButton->property("qaflSoftButton").toBool());
        const QImage fillImg = fillButton->grab().toImage();
        const QImage editImg = editButton->grab().toImage();
        const QImage newItemImg = newItemButton->grab().toImage();
        const auto tokens = Qafl::current();
        QVERIFY(fillImg.pixelColor(4, fillImg.height() / 2) != QColor(tokens.accent));
        QCOMPARE(editImg.pixelColor(4, editImg.height() / 2), QColor(tokens.accent));
        QCOMPARE(newItemImg.pixelColor(4, newItemImg.height() / 2), QColor(tokens.accent));

        // Disconnect real Auto-Type execution and spy on actionEntryAutoType::triggered.
        QObject::disconnect(autoTypeAction, &QAction::triggered, nullptr, nullptr);
        QSignalSpy triggered(autoTypeAction, &QAction::triggered);

        fillButton->click();
        QCOMPARE(triggered.size(), 1);

        // Reachable by Tab from entry list; Enter and Space trigger the action.
        dbWidget->entryView()->setFocus();
        QCoreApplication::processEvents();
        QVERIFY(dbWidget->entryView()->hasFocus());
        QTest::keyClick(dbWidget->entryView(), Qt::Key_Tab);
        QCoreApplication::processEvents();
        QCOMPARE(QApplication::focusWidget(), static_cast<QWidget*>(fillButton));

        QTest::keyClick(fillButton, Qt::Key_Return);
        QCOMPARE(triggered.size(), 2);
        QTest::keyClick(fillButton, Qt::Key_Space);
        QCOMPARE(triggered.size(), 3);

        // Mirrors actionEntryAutoType enabled state live (hidden when entry has no Auto-Type).
        dbWidget->entryView()->setCurrentEntry(noAutoType);
        QCoreApplication::processEvents();
        QVERIFY(!autoTypeAction->isEnabled());
        QVERIFY(!fillButton->isVisible());

        dbWidget->entryView()->clearSelection();
        dbWidget->entryView()->setCurrentEntry(selected);
        QCoreApplication::processEvents();
        QVERIFY(autoTypeAction->isEnabled());
        QVERIFY(fillButton->isVisible());

        autoTypeAction->setEnabled(false);
        QVERIFY(!fillButton->isVisible());
        autoTypeAction->setEnabled(true);
        QVERIFY(fillButton->isVisible());

        // Arabic localization.
        {
            const auto translators = installTestLanguage("ar");
            QCoreApplication::processEvents();
            QCOMPARE(fillButton->text(), QStringLiteral("املأ"));
            QCOMPARE(fillButton->accessibleName(), QStringLiteral("املأ"));
            QCOMPARE(fillButton->toolTip(), QStringLiteral("املأ في النافذة السابقة (Ctrl+Shift+V)"));
            QCOMPARE(editButton->text(), QStringLiteral("تعديل"));
            QCOMPARE(editButton->accessibleName(), QStringLiteral("تعديل"));
        }

        // Classic theme has no Fill or Edit button.
        config()->set(Config::GUI_ApplicationTheme, "classic");
        kpxcApp->applyTheme();
        auto& classicWindow = createWindow();
        const auto hideClassic = qScopeGuard([&] { classicWindow.hide(); });
        classicWindow.resize(1200, 760);
        Entry* classicSelected = nullptr;
        auto classicDb = makeDemoVault("ClassicVault", classicSelected);
        auto* classicDbWidget = addOpenVault(classicWindow, classicDb);
        classicWindow.show();
        classicDbWidget->entryView()->setCurrentEntry(classicSelected);
        QCoreApplication::processEvents();
        QVERIFY(!classicDbWidget->findChild<QWidget*>("qaflFillButton"));
        QVERIFY(!classicDbWidget->findChild<QWidget*>("qaflEditButton"));
        QVERIFY(!classicDbWidget->findChild<QWidget*>("qaflItemMoreButton"));
    }

    void testLockCountdown()
    {
        // Unit-check formatting for English and Arabic plural forms.
        QCOMPARE(Qafl::Shell::formatLockCountdown(240000), QStringLiteral("Locks in 4 min"));
        QCOMPARE(Qafl::Shell::formatLockCountdown(239000), QStringLiteral("Locks in 4 min"));
        QCOMPARE(Qafl::Shell::formatLockCountdown(60000), QStringLiteral("Locks in 1 min"));
        QCOMPARE(Qafl::Shell::formatLockCountdown(59999), QStringLiteral("Locks in under a minute"));
        QCOMPARE(Qafl::Shell::formatLockCountdown(15000), QStringLiteral("Locks in under a minute"));
        {
            const auto translators = installTestLanguage("ar");
            QCOMPARE(Qafl::Shell::formatLockCountdown(45000), QStringLiteral("يُقفل خلال أقل من دقيقة"));
            QCOMPARE(Qafl::Shell::formatLockCountdown(60000), QStringLiteral("يُقفل خلال دقيقة واحدة"));
            QCOMPARE(Qafl::Shell::formatLockCountdown(120000), QStringLiteral("يُقفل خلال دقيقتين"));
            QCOMPARE(Qafl::Shell::formatLockCountdown(240000), QStringLiteral("يُقفل خلال 4 دقائق"));
            QCOMPARE(Qafl::Shell::formatLockCountdown(900000), QStringLiteral("يُقفل خلال 15 دقيقة"));
        }

        // Top bar has no countdown label even when auto-lock is active, and auto-lock timer runs unchanged.
        config()->set(Config::Security_LockDatabaseIdle, true);
        config()->set(Config::Security_LockDatabaseIdleSeconds, 240);

        auto& window = createWindow();
        const auto hideWindow = qScopeGuard([&] { window.hide(); });
        window.resize(1280, 800);
        Entry* selected = nullptr;
        auto db = makeDemoVault("Personal", selected);
        QVERIFY(db->saveAs(m_configDir.filePath("countdown-vault.kdbx")));
        addOpenVault(window, db);
        window.show();
        QCoreApplication::processEvents();

        auto* toolbar = window.findChild<QToolBar*>("toolBar");
        QVERIFY(toolbar);
        QCOMPARE(visibleToolbarWidgets(toolbar).size(), 5);
        QVERIFY(!window.findChild<QWidget*>("qaflLockCountdown"));

        auto* inactivity = window.findChild<InactivityTimer*>(QString(), Qt::FindDirectChildrenOnly);
        QVERIFY(inactivity);
        QTimer* inactivityTimer = nullptr;
        for (auto* timer : inactivity->findChildren<QTimer*>(QString(), Qt::FindDirectChildrenOnly)) {
            if (!timer->isSingleShot()) {
                inactivityTimer = timer;
                break;
            }
        }
        QVERIFY(inactivityTimer);
        QVERIFY(inactivityTimer->isActive());
        QCOMPARE(inactivityTimer->interval(), 240000);
    }

    void testNewItemPickerPlacement_data()
    {
        QTest::addColumn<QString>("language");
        QTest::newRow("LTR") << QStringLiteral("en");
        QTest::newRow("RTL") << QStringLiteral("ar");
    }

    void testNewItemPickerPlacement()
    {
        QFETCH(QString, language);
        const auto translators = installTestLanguage(language);
        const bool rtl = language == QStringLiteral("ar");
        auto& window = createWindow();
        const auto hideWindow = qScopeGuard([&] { window.hide(); });
        window.resize(1200, 760);
        auto db = makeVault("New items");
        auto* database = addOpenVault(window, db);
        window.show();
        window.activateWindow();
        QTRY_VERIFY(window.isActiveWindow());

        auto* button = window.findChild<QToolButton*>("qaflNewItem");
        auto* picker = button->findChild<QWidget*>("qaflNewItemPicker");
        auto* search = picker->findChild<QLineEdit*>("qaflNewItemSearch");
        auto* card = picker->findChild<QWidget*>("qaflNewItemCard");
        auto* login = picker->findChild<QAbstractButton*>("login");
        auto* note = picker->findChild<QAbstractButton*>("secure-note");
        QVERIFY(button && picker && search && card && login && note);
        QTest::mouseClick(button, Qt::LeftButton);
        QTRY_VERIFY(search->hasFocus());
        QVERIFY(picker->isVisible());
        QCOMPARE(card->width(), 420);
        QCOMPARE(card->layoutDirection(), rtl ? Qt::RightToLeft : Qt::LeftToRight);
        const int cardEdge = rtl ? 0 : card->width();
        const int buttonEdge = rtl ? 0 : button->width();
        QCOMPARE(card->mapToGlobal(QPoint(cardEdge, 0)),
                 button->mapToGlobal(QPoint(buttonEdge, button->height() + 4)));
        QCOMPARE(login->geometry().left() > note->geometry().left(), rtl);

        QTest::keyClick(search, Qt::Key_Escape);
        QTRY_VERIFY(button->hasFocus());
        QVERIFY(!picker->isVisible());

        button->click();
        QTest::keyClick(search, rtl ? Qt::Key_Left : Qt::Key_Right);
        QTest::keyClick(search, Qt::Key_Return);
        QTRY_VERIFY(database->isEntryEditActive());
        auto* editor = database->findChild<EditEntryWidget*>("editEntryWidget");
        QVERIFY(editor);
        QCOMPARE(editor->currentEntry()->attributes()->value("Qafl type"), QStringLiteral("secure-note"));
        cancelEntryEditor(editor);

        button->click();
        QTest::keyClick(search, Qt::Key_Down);
        QTest::keyClick(search, Qt::Key_Return);
        QTRY_VERIFY(database->isEntryEditActive());
        QCOMPARE(editor->currentEntry()->attributes()->value("Qafl type"), QStringLiteral("identity"));
        cancelEntryEditor(editor);

        if (rtl) {
            button->click();
            search->setText(QStringLiteral("بطاقة"));
            QVERIFY(!login->isVisible());
            QCOMPARE(picker->findChild<QAbstractButton*>("card")->text(), QStringLiteral("بطاقة"));
            QTest::keyClick(search, Qt::Key_Return);
            QTRY_VERIFY(database->isEntryEditActive());
            QCOMPARE(editor->currentEntry()->attributes()->value("Qafl type"), QStringLiteral("card"));
            cancelEntryEditor(editor);

            button->click();
            search->setText(QStringLiteral("https://x.y"));
            auto* website = picker->findChild<QAbstractButton*>("qaflNewItemWebsite");
            QVERIFY(website->isVisible());
            QCOMPARE(website->text(), QStringLiteral("تسجيل دخول إلى \u2066x.y\u2069"));
            QCOMPARE(search->layoutDirection(), Qt::LeftToRight);
            QTest::keyClick(search, Qt::Key_Escape);
        }
    }

    void testNewItemTemplates()
    {
        auto& window = createWindow();
        const auto hideWindow = qScopeGuard([&] { window.hide(); });
        auto db = makeVault("New items");
        db->metadata()->setDefaultUserName("default-user");
        auto* database = addOpenVault(window, db);
        window.resize(1200, 760);
        window.show();
        window.activateWindow();
        QTRY_VERIFY(window.isActiveWindow());

        auto* button = window.findChild<QToolButton*>("qaflNewItem");
        auto* picker = button->findChild<QWidget*>("qaflNewItemPicker");
        auto* search = picker->findChild<QLineEdit*>("qaflNewItemSearch");
        auto* more = picker->findChild<QAbstractButton*>("qaflNewItemMore");
        auto* editor = database->findChild<EditEntryWidget*>("editEntryWidget");
        QVERIFY(button && picker && search && more && editor);
        const auto count = db->rootGroup()->entries().size();

        struct TypeCase
        {
            const char* id;
            bool additional;
            QStringList fields;
            QStringList protectedFields;
        };
        const TypeCase types[] = {
            {"login", false, {}, {}},
            {"secure-note", false, {}, {}},
            {"card", false, {"Cardholder name", "Expiry date"}, {"Card number", "Security code", "PIN"}},
            {"identity", false, {"First name", "Last name", "Email", "Phone", "Address", "Date of birth"}, {}},
            {"api-key", false, {"Key ID"}, {}},
            {"wifi", false, {"Network name", "Security type"}, {}},
            {"bank-account", true, {"Account holder", "IBAN", "SWIFT/BIC"}, {"Account number", "PIN"}},
            {"passport", true, {"Full name", "Country", "Issue date", "Expiry date"}, {"Passport number"}},
            {"server", true, {"Hostname", "Port"}, {}},
            {"software-licence", true, {"Licensed to", "Version"}, {"Licence key"}},
        };
        for (const auto& type : types) {
            button->click();
            auto* choice = picker->findChild<QAbstractButton*>(QString::fromLatin1(type.id));
            QVERIFY2(choice, type.id);
            if (type.additional) {
                QVERIFY(!choice->isVisible());
                QTest::mouseClick(more, Qt::LeftButton);
            }
            QVERIFY2(choice->isVisible(), type.id);
            QTest::mouseClick(choice, Qt::LeftButton);
            QTRY_VERIFY(database->isEntryEditActive());
            QVERIFY(!picker->isVisible());
            const auto* entry = editor->currentEntry();
            QCOMPARE(entry->username(), QStringLiteral("default-user"));
            auto* attributes = entry->attributes();
            const bool tagged = QByteArray(type.id) != "login";
            QCOMPARE(attributes->customKeys().size(), type.fields.size() + type.protectedFields.size() + int(tagged));
            if (tagged) {
                QCOMPARE(attributes->value("Qafl type"), QString::fromLatin1(type.id));
                QVERIFY(!attributes->isProtected("Qafl type"));
            }
            for (const auto& field : type.fields + type.protectedFields) {
                QVERIFY(attributes->customKeys().contains(field));
                QVERIFY(attributes->value(field).isEmpty());
                QCOMPARE(attributes->isProtected(field), type.protectedFields.contains(field));
            }
            if (QByteArray(type.id) == "card") {
                QVERIFY(editor->switchToPage(EditEntryWidget::Page::Advanced));
                auto* list = editor->findChild<QAbstractItemView*>("attributesView");
                QVERIFY(list && list->isVisible());
                QCOMPARE(list->model()->rowCount(), 6);
            }
            cancelEntryEditor(editor);
            QTRY_VERIFY(!database->isEntryEditActive());
            QCOMPARE(db->rootGroup()->entries().size(), count);
        }

        button->click();
        QTest::keyClicks(search, "pAsSpOrT");
        QVERIFY(picker->findChild<QAbstractButton*>("passport")->isVisible());
        QVERIFY(!picker->findChild<QAbstractButton*>("software-licence")->isVisible());
        QTest::keyClick(search, Qt::Key_Return);
        QTRY_VERIFY(database->isEntryEditActive());
        QCOMPARE(editor->currentEntry()->attributes()->value("Qafl type"), QStringLiteral("passport"));
        cancelEntryEditor(editor);

        button->click();
        QTest::keyClicks(search, "cedar.example");
        auto* website = picker->findChild<QAbstractButton*>("qaflNewItemWebsite");
        QVERIFY(website && website->isVisible());
        QCOMPARE(website->text(), QStringLiteral("Login for \u2066cedar.example\u2069"));
        QTest::keyClick(search, Qt::Key_Return);
        QTRY_VERIFY(database->isEntryEditActive());
        QCOMPARE(editor->findChild<QLineEdit*>("titleEdit")->text(), QStringLiteral("Cedar"));
        QCOMPARE(editor->currentEntry()->url(), QStringLiteral("https://cedar.example"));
        QVERIFY(editor->currentEntry()->attributes()->customKeys().isEmpty());
        cancelEntryEditor(editor);

        button->click();
        QVERIFY(search->text().isEmpty());
        QTest::keyClick(search, Qt::Key_Return);
        QTRY_VERIFY(database->isEntryEditActive());
        QVERIFY(editor->currentEntry()->attributes()->customKeys().isEmpty());
        QVERIFY(editor->currentEntry()->url().isEmpty());
        cancelEntryEditor(editor);

        auto* import = window.findChild<QAction*>("actionImport");
        auto* tabs = window.findChild<DatabaseTabWidget*>("tabWidget");
        QVERIFY(import && tabs);
        QVERIFY(disconnect(import, SIGNAL(triggered()), tabs, SLOT(importFile())));
        QSignalSpy importSpy(import, &QAction::triggered);
        button->click();
        auto* importRow = picker->findChild<QAbstractButton*>("qaflNewItemImport");
        QVERIFY(importRow && importRow->isVisible());
        QTest::mouseClick(importRow, Qt::LeftButton);
        QCOMPARE(importSpy.count(), 1);
        QVERIFY(!picker->isVisible());
        QVERIFY(!database->isEntryEditActive());
        QCOMPARE(db->rootGroup()->entries().size(), count);
    }

    void testNewItemDirectCreation_data()
    {
        QTest::addColumn<QString>("theme");
        QTest::newRow("Qafl Shortcut") << QStringLiteral("light");
        QTest::newRow("Classic Toolbar") << QStringLiteral("classic");
    }

    void testNewItemDirectCreation()
    {
        QFETCH(QString, theme);
        config()->set(Config::GUI_ApplicationTheme, theme);
        kpxcApp->applyTheme();
        auto& window = createWindow();
        const auto hideWindow = qScopeGuard([&] { window.hide(); });
        auto db = makeVault("New items");
        auto* database = addOpenVault(window, db);
        window.resize(1200, 760);
        window.show();
        window.activateWindow();
        QTRY_VERIFY(window.isActiveWindow());

        auto* picker = window.findChild<QWidget*>("qaflNewItemPicker");
        if (theme == QStringLiteral("classic")) {
            QVERIFY(!picker);
            QVERIFY(!window.findChild<QToolButton*>("qaflNewItem"));
            auto* toolbar = window.findChild<QToolBar*>("toolBar");
            auto* action = window.findChild<QAction*>("actionEntryNew");
            auto* button = toolbar->widgetForAction(action);
            QVERIFY(button && button->isVisible());
            QTest::mouseClick(button, Qt::LeftButton);
        } else {
            QVERIFY(picker && !picker->isVisible());
            // Home is the default view after unlock; open All items so the list can take focus.
            if (Qafl::Home::isVisibleFor(database)) {
                auto* all = database->findChild<QToolButton*>("qaflAllItems");
                QVERIFY(all);
                all->click();
                QTRY_VERIFY(!Qafl::Home::isVisibleFor(database));
            }
            QTRY_VERIFY(database->entryView()->isVisible());
            database->entryView()->setFocus();
            QTRY_VERIFY(database->entryView()->hasFocus());
            QVERIFY(QTest::qWaitForWindowActive(&window));
            QTest::keyClick(database->entryView(), Qt::Key_N, Qt::ControlModifier);
            QVERIFY(!picker->isVisible());
        }
        QTRY_VERIFY(database->isEntryEditActive());
        auto* editor = database->findChild<EditEntryWidget*>("editEntryWidget");
        QVERIFY(editor && editor->currentEntry()->attributes()->customKeys().isEmpty());
        cancelEntryEditor(editor);
        QVERIFY(db->rootGroup()->entries().isEmpty());
    }

    void testNewItemScreenshots()
    {
        const auto shotDir = qEnvironmentVariable("QAFL_SHOT_DIR");
        if (shotDir.isEmpty()) {
            return;
        }
        QVERIFY(QDir().mkpath(shotDir));
        const QDir dir(shotDir);
        const QStringList variants{"light", "dark", "ar"};
        for (const auto& variant : variants) {
            const bool arabic = variant == QStringLiteral("ar");
            const auto translators = installTestLanguage(arabic ? "ar" : "en");
            config()->set(Config::GUI_ApplicationTheme, arabic ? "light" : variant);
            kpxcApp->applyTheme();

            auto& window = createWindow();
            const auto hideWindow = qScopeGuard([&] { window.hide(); });
            window.findChild<QAction*>("actionAllowScreenCapture")->setChecked(true);
            window.resize(1280, 800);
            Entry* selected = nullptr;
            auto db = makeDemoVault(arabic ? QStringLiteral("الخزنة الشخصية") : QStringLiteral("Personal"),
                                    selected,
                                    arabic);
            auto* database = addOpenVault(window, db);
            window.show();
            window.activateWindow();
            QTRY_VERIFY(window.isActiveWindow());
            database->entryView()->setCurrentEntry(selected);

            auto* button = window.findChild<QToolButton*>("qaflNewItem");
            auto* picker = button->findChild<QWidget*>("qaflNewItemPicker");
            auto* search = picker->findChild<QLineEdit*>("qaflNewItemSearch");
            QVERIFY(button && picker && search);
            button->click();
            QTRY_VERIFY(search->hasFocus());
            if (variant == QStringLiteral("dark")) {
                picker->findChild<QAbstractButton*>("qaflNewItemMore")->click();
            }
            saveCompositeShot(window, picker, dir.filePath(QStringLiteral("new-item-picker-%1.png").arg(variant)));

            if (variant == QStringLiteral("light")) {
                picker->findChild<QAbstractButton*>("card")->click();
                QTRY_VERIFY(database->isEntryEditActive());
                auto* editor = database->findChild<EditEntryWidget*>("editEntryWidget");
                QVERIFY(editor);
                QVERIFY(editor->switchToPage(EditEntryWidget::Page::Advanced));
                saveCompositeShot(window, nullptr, dir.filePath("new-item-card-editor-light.png"));
                cancelEntryEditor(editor);
            } else {
                QTest::keyClick(search, Qt::Key_Escape);
            }
        }
    }

    void testHomeUnlockDefaultAndSetting()
    {
        QCOMPARE(Qafl::Settings::openTo(), Qafl::Settings::OpenTo::Home);

        Entry* primary = nullptr;
        auto seedDb = makeDemoVault("HomeUnlock", primary);
        const QString vaultPath = m_configDir.filePath("home-unlock.kdbx");
        QVERIFY(seedDb->saveAs(vaultPath));

        auto& window = createWindow();
        const auto hideWindow = qScopeGuard([&] { window.hide(); });
        window.resize(1280, 800);
        window.show();
        QCoreApplication::processEvents();

        auto* tabs = window.findChild<DatabaseTabWidget*>("tabWidget");
        QVERIFY(tabs);
        tabs->addDatabaseTab(vaultPath, false, QStringLiteral("shell-test"));
        auto* dbWidget = tabs->currentDatabaseWidget();
        QVERIFY(dbWidget);
        QTRY_VERIFY(!dbWidget->isLocked());
        QCoreApplication::processEvents();

        auto* homeBtn = dbWidget->findChild<QToolButton*>("qaflHome");
        auto* allBtn = dbWidget->findChild<QToolButton*>("qaflAllItems");
        auto* homePage = dbWidget->findChild<QWidget*>("qaflHomePage");
        auto* stack = dbWidget->findChild<QStackedWidget*>("qaflContentStack");
        auto* listPane = stack ? stack->widget(0) : nullptr; // the list + details pane (page 0)
        window.raise();
        window.activateWindow();
        if (!window.isActiveWindow()) {
            QApplication::setActiveWindow(&window);
        }
        auto* searchEdit = window.findChild<QLineEdit*>("searchEdit");
        QVERIFY(homeBtn);
        QVERIFY(allBtn);
        QVERIFY(homePage);
        QVERIFY(stack);
        QVERIFY(listPane);
        QVERIFY(searchEdit);

        // Default after unlock: Home is shown in place of list + details.
        QVERIFY(Qafl::Home::isVisibleFor(dbWidget));
        QCOMPARE(stack->currentWidget(), homePage);
        QVERIFY(homePage->isVisible());
        QVERIFY(!listPane->isVisible());
        QVERIFY(homeBtn->isChecked());
        QVERIFY(!allBtn->isChecked());

        // Typing in top-bar search leaves Home and brings back list + details.
        searchEdit->setFocus();
        QCoreApplication::processEvents();
        QTest::keyClicks(searchEdit, QStringLiteral("Cedar"));
        QCoreApplication::processEvents();
        QVERIFY(!Qafl::Home::isVisibleFor(dbWidget));
        QCOMPARE(stack->currentWidget(), listPane);
        QVERIFY(listPane->isVisible());
        QTest::keyClick(searchEdit, Qt::Key_Escape);
        searchEdit->clear();
        QCoreApplication::processEvents();

        // Clicking Home brings it back; clicking a folder leaves Home.
        homeBtn->click();
        QCoreApplication::processEvents();
        QVERIFY(Qafl::Home::isVisibleFor(dbWidget));
        QVERIFY(homePage->isVisible());
        auto* workGroup = dbWidget->database()->rootGroup()->children().constFirst();
        QVERIFY(workGroup);
        auto* groupModel = qobject_cast<GroupModel*>(dbWidget->groupView()->model());
        QVERIFY(groupModel);
        const QModelIndex workIdx = groupModel->index(workGroup);
        QVERIFY(workIdx.isValid());
        dbWidget->groupView()->setCurrentGroup(workGroup);
        emit dbWidget->groupView()->clicked(workIdx);
        QCoreApplication::processEvents();
        QVERIFY(!Qafl::Home::isVisibleFor(dbWidget));
        QVERIFY(listPane->isVisible());

        // Clicking a tag/saved search leaves Home.
        homeBtn->click();
        QCoreApplication::processEvents();
        QVERIFY(Qafl::Home::isVisibleFor(dbWidget));
        auto* tagView = dbWidget->findChild<TagView*>("tagView");
        QVERIFY(tagView && tagView->model() && tagView->model()->rowCount() > 0);
        emit tagView->clicked(tagView->model()->index(0, 0));
        QCoreApplication::processEvents();
        QVERIFY(!Qafl::Home::isVisibleFor(dbWidget));
        QVERIFY(listPane->isVisible());

        // Locking clears/hides Home; setting OpenTo::AllItems opens to All items on unlock.
        homeBtn->click();
        QCoreApplication::processEvents();
        QVERIFY(Qafl::Home::isVisibleFor(dbWidget));
        QVERIFY(dbWidget->lock());
        QTRY_VERIFY(dbWidget->isLocked());
        QVERIFY(!Qafl::Home::isVisibleFor(dbWidget));

        Qafl::Settings::setOpenTo(Qafl::Settings::OpenTo::AllItems);
        QCOMPARE(Qafl::Settings::openTo(), Qafl::Settings::OpenTo::AllItems);
        {
            QSettings qaflIni(m_configDir.filePath("qafl.ini"), QSettings::IniFormat);
            QCOMPARE(qaflIni.value(QStringLiteral("Home/OpenTo")).toString(), QStringLiteral("all"));
        }

        dbWidget->performUnlockDatabase(QStringLiteral("shell-test"));
        QTRY_VERIFY(!dbWidget->isLocked());
        QCoreApplication::processEvents();
        QVERIFY(!Qafl::Home::isVisibleFor(dbWidget));
        QCOMPARE(stack->currentWidget(), listPane);
        QVERIFY(listPane->isVisible());
        QCOMPARE(dbWidget->getCurrentSearch(), QStringLiteral("*"));
        QVERIFY(allBtn->isChecked());
        QVERIFY(!homeBtn->isChecked());
        auto* palette = window.findChild<QWidget*>("qaflCommandPalette");
        QVERIFY(!palette || !palette->isVisible());
    }

    void testHomeGreetingAndNamePrompt()
    {
        // Fixed-time greeting boundary tests.
        QCOMPARE(Qafl::Home::greetingText(QTime(4, 59)), QStringLiteral("Good evening"));
        QCOMPARE(Qafl::Home::greetingText(QTime(4, 59), QStringLiteral("Sam")), QStringLiteral("Good evening, Sam"));
        QCOMPARE(Qafl::Home::greetingText(QTime(5, 0)), QStringLiteral("Good morning"));
        QCOMPARE(Qafl::Home::greetingText(QTime(5, 0), QStringLiteral("  Sam  ")), QStringLiteral("Good morning, Sam"));
        QCOMPARE(Qafl::Home::greetingText(QTime(11, 59)), QStringLiteral("Good morning"));
        QCOMPARE(Qafl::Home::greetingText(QTime(12, 0)), QStringLiteral("Good afternoon"));
        QCOMPARE(Qafl::Home::greetingText(QTime(12, 0), QStringLiteral("Sam")), QStringLiteral("Good afternoon, Sam"));
        QCOMPARE(Qafl::Home::greetingText(QTime(17, 59)), QStringLiteral("Good afternoon"));
        QCOMPARE(Qafl::Home::greetingText(QTime(18, 0)), QStringLiteral("Good evening"));
        QCOMPARE(Qafl::Home::greetingText(QTime(18, 0), QStringLiteral("Sam")), QStringLiteral("Good evening, Sam"));
        QCOMPARE(Qafl::Home::greetingText(QTime(23, 59)), QStringLiteral("Good evening"));
        QCOMPARE(Qafl::Home::greetingText(QTime(0, 0), QStringLiteral("   ")), QStringLiteral("Good evening"));

        const auto clock = FixedClock::install(Clock::datetime(2026, 6, 18, 9, 15, 0));

        auto& window = createWindow();
        const auto hideWindow = qScopeGuard([&] { window.hide(); });
        window.resize(1280, 800);
        Entry* primary = nullptr;
        auto db = makeDemoVault("NamePromptVault", primary);
        const QStringList metadataKeysBefore = db->metadata()->customData()->keys();
        QHash<QUuid, QList<QString>> attrKeysBefore;
        for (const Entry* entry : db->rootGroup()->entriesRecursive()) {
            attrKeysBefore.insert(entry->uuid(), entry->attributes()->keys());
        }

        auto* dbWidget = addOpenVault(window, db);
        window.show();
        QCoreApplication::processEvents();

        auto* homeBtn = dbWidget->findChild<QToolButton*>("qaflHome");
        QVERIFY(homeBtn);
        homeBtn->click();
        QCoreApplication::processEvents();

        auto* greeting = dbWidget->findChild<QLabel*>("qaflHomeGreeting");
        auto* nameCard = dbWidget->findChild<QWidget*>("qaflHomeNameCard");
        auto* nameEdit = dbWidget->findChild<QLineEdit*>("qaflHomeNameEdit");
        auto* nameSave = dbWidget->findChild<QPushButton*>("qaflHomeNameSave");
        auto* nameDismiss = dbWidget->findChild<QPushButton*>("qaflHomeNameDismiss");
        QVERIFY(greeting && nameCard && nameEdit && nameSave && nameDismiss);

        QCOMPARE(greeting->text(), QStringLiteral("Good morning"));
        QVERIFY(nameCard->isVisible());
        QVERIFY(!nameSave->isEnabled());

        nameEdit->setText(QStringLiteral("Layla"));
        QVERIFY(nameSave->isEnabled());
        nameSave->click();
        QCoreApplication::processEvents();

        QVERIFY(!nameCard->isVisible());
        QCOMPARE(greeting->text(), QStringLiteral("Good morning, Layla"));
        QCOMPARE(Qafl::Settings::homeUserName(), QStringLiteral("Layla"));
        QVERIFY(Qafl::Settings::homeNameAsked());

        // Name lives only in QSettings (qafl.ini), never in the database metadata or attributes.
        {
            QSettings qaflIni(m_configDir.filePath("qafl.ini"), QSettings::IniFormat);
            QCOMPARE(qaflIni.value(QStringLiteral("Home/UserName")).toString(), QStringLiteral("Layla"));
            QCOMPARE(qaflIni.value(QStringLiteral("Home/NameAsked")).toBool(), true);
        }
        QVERIFY(!db->isModified());
        QCOMPARE(db->metadata()->customData()->keys(), metadataKeysBefore);
        QVERIFY(!db->metadata()->customData()->containsValue(QStringLiteral("Layla")));
        for (const Entry* entry : db->rootGroup()->entriesRecursive()) {
            QCOMPARE(entry->attributes()->keys(), attrKeysBefore.value(entry->uuid()));
            QVERIFY(!entry->attributes()->containsValue(QStringLiteral("Layla")));
        }

        // "Not now" dismisses once without storing a name and without touching the database.
        Qafl::Settings::setHomeUserName({});
        Qafl::Settings::setHomeNameAsked(false);
        QCoreApplication::processEvents();
        QVERIFY(nameCard->isVisible());
        nameDismiss->click();
        QCoreApplication::processEvents();
        QVERIFY(!nameCard->isVisible());
        QVERIFY(Qafl::Settings::homeNameAsked());
        QVERIFY(Qafl::Settings::homeUserName().isEmpty());
        QVERIFY(!db->isModified());
    }

    void testHomeSafetyChipsRecentFillAndFavorites()
    {
        const auto clock = FixedClock::install(Clock::datetime(2026, 6, 18, 14, 0, 0));

        auto db = makeVault("HomeData", true);
        auto* root = db->rootGroup();
        auto* work = new Group();
        work->setName(QStringLiteral("Work"));
        work->setParent(root);
        auto* bin = db->metadata()->recycleBin();
        QVERIFY(bin);

        // Recycled entry has the newest lastAccessTime AND Favorite tag: must be excluded from both lists.
        auto* recycled = addEntry(bin,
                                  QStringLiteral("Trashed Account"),
                                  QStringLiteral("trash@example.com"),
                                  QStringLiteral("Strong#Trash01!"),
                                  QStringLiteral("https://trash.example"),
                                  QStringLiteral("Favorite"));
        setLastAccessTime(recycled, Clock::datetime(2026, 6, 18, 20, 0, 0));

        // 8 active entries with strictly ordered lastAccessTime (two in a subgroup).
        QList<Entry*> byAccessDesc;
        for (int i = 0; i < 8; ++i) {
            Group* target = (i == 1 || i == 2) ? work : root;
            const QString pw = (i == 0) ? QStringLiteral("weak")
                                        : QStringLiteral("Unique#HomePass%1!").arg(i + 10);
            const QString tags = (i < 5) ? QStringLiteral("Favorite") : QString();
            auto* entry = addEntry(target,
                                   QStringLiteral("Recent %1").arg(i + 1),
                                   QStringLiteral("user%1@example.com").arg(i + 1),
                                   pw,
                                   QStringLiteral("https://site%1.example").arg(i + 1),
                                   tags);
            if (i != 0 && i != 1) {
                entry->setTotp(Totp::createSettings(QStringLiteral("JBSWY3DPEHPK3PXP")));
            }
            setLastAccessTime(entry, Clock::datetime(2026, 6, 18, 12, 0, 0).addSecs(-i * 3600));
            byAccessDesc.append(entry);
        }

        // Extra favorites (mixed case and multi-tag) to exceed cap of 8, plus near-match "Favorites".
        for (int i = 0; i < 5; ++i) {
            auto* fav = addEntry(root,
                                 QStringLiteral("Starred %1").arg(i + 1),
                                 QStringLiteral("star%1@example.com").arg(i + 1),
                                 QStringLiteral("Strong#StarPass%1!").arg(i + 20),
                                 {},
                                 (i % 2 == 0) ? QStringLiteral("favorite") : QStringLiteral("Work; Favorite"));
            setLastAccessTime(fav, Clock::datetime(2026, 6, 1, 8, 0, 0).addSecs(-i * 60));
        }
        auto* nearMatch = addEntry(root,
                                   QStringLiteral("Not A Favorite"),
                                   QStringLiteral("near@example.com"),
                                   QStringLiteral("Strong#NearMatch99!"),
                                   {},
                                   QStringLiteral("Favorites"));
        setLastAccessTime(nearMatch, Clock::datetime(2026, 5, 1, 8, 0, 0));
        db->updateTagList();
        db->markAsClean();

        // Pure helper assertions: recent order, cap at 6, Recycle Bin excluded.
        const auto recents = Qafl::Home::recentEntries(db);
        QCOMPARE(recents.size(), Qafl::Home::MaxRecentItems);
        for (int i = 0; i < Qafl::Home::MaxRecentItems; ++i) {
            QCOMPARE(recents.at(i), byAccessDesc.at(i));
        }
        QVERIFY(!recents.contains(recycled));

        // Pure helper assertions: favorites match FavoritesQuery rule, cap at 8, Recycle Bin excluded.
        const auto favs = Qafl::Home::favoriteEntries(db);
        QCOMPARE(favs.size(), Qafl::Home::MaxFavoriteItems);
        for (Entry* entry : favs) {
            QVERIFY(Qafl::Layout::isFavorite(entry));
            QVERIFY(!entry->isRecycled());
        }
        QVERIFY(!favs.contains(recycled));
        QVERIFY(!favs.contains(nearMatch));

        // UI verification in MainWindow.
        auto& window = createWindow();
        const auto hideWindow = qScopeGuard([&] { window.hide(); });
        window.resize(1280, 800);
        auto* dbWidget = addOpenVault(window, db);
        window.show();
        QCoreApplication::processEvents();

        auto* homeBtn = dbWidget->findChild<QToolButton*>("qaflHome");
        QVERIFY(homeBtn);
        homeBtn->click();
        QCoreApplication::processEvents();

        auto* homePage = dbWidget->findChild<QWidget*>("qaflHomePage");
        auto* safetySummary = homePage->findChild<QLabel*>("qaflHomeSafetySummary");
        auto* openSafety = homePage->findChild<QPushButton*>("qaflHomeOpenSafety");
        auto* backupChip = homePage->findChild<QAbstractButton*>("qaflHomeChipBackup");
        auto* totpChip = homePage->findChild<QAbstractButton*>("qaflHomeChipTotp");
        auto* autoLockChip = homePage->findChild<QAbstractButton*>("qaflHomeChipAutoLock");
        QVERIFY(homePage && safetySummary && openSafety && backupChip && totpChip && autoLockChip);

        // Safety card summary matches Watchtower::analyze and opens Safety check.
        const auto report = Qafl::Watchtower::analyze(db);
        QVERIFY(report.attention > 0);
        QCOMPARE(safetySummary->text(),
                 QCoreApplication::translate("Qafl::Home", "%n item(s) need attention", nullptr, report.attention));
        openSafety->click();
        QCoreApplication::processEvents();
        QCOMPARE(dbWidget->currentMode(), DatabaseWidget::Mode::ReportsMode);
        auto* watchtower = dbWidget->findChild<QWidget*>("qaflWatchtower");
        QVERIFY(watchtower && watchtower->isVisible());
        homeBtn->click();
        QCoreApplication::processEvents();
        QVERIFY(Qafl::Home::isVisibleFor(dbWidget));

        // Status chips reflect settings and analysis, and each opens Settings.
        QCOMPARE(backupChip->text(), QStringLiteral("Backups off"));
        config()->set(Config::BackupBeforeSave, true);
        QCoreApplication::processEvents();
        QCOMPARE(backupChip->text(), QStringLiteral("Backups on"));

        const int missingTotp = report.count(Qafl::Watchtower::Category::MissingTotp);
        QVERIFY(missingTotp > 0);
        QCOMPARE(totpChip->text(),
                 QCoreApplication::translate("Qafl::Home", "%n login(s) without 2FA", nullptr, missingTotp));

        QCOMPARE(autoLockChip->text(),
                 QCoreApplication::translate("Qafl::Home", "Locks after %n minute(s)", nullptr, 15));
        config()->set(Config::Security_LockDatabaseIdle, false);
        QCoreApplication::processEvents();
        QCOMPARE(autoLockChip->text(), QStringLiteral("Auto-lock off"));

        auto* settingsAction = window.findChild<QAction*>("actionSettings");
        QVERIFY(settingsAction);
        for (QAbstractButton* chip : {backupChip, totpChip, autoLockChip}) {
            settingsAction->setChecked(false);
            QCoreApplication::processEvents();
            chip->click();
            QCoreApplication::processEvents();
            QVERIFY2(settingsAction->isChecked(), qPrintable(chip->objectName()));
            settingsAction->setChecked(false);
            QCoreApplication::processEvents();
        }

        // Recent rows: 6 rows at 56 px matching order.
        const auto recentRows = homePage->findChildren<QWidget*>("qaflHomeRecentRow");
        QCOMPARE(recentRows.size(), Qafl::Home::MaxRecentItems);
        for (int i = 0; i < recentRows.size(); ++i) {
            QCOMPARE(recentRows.at(i)->height(), 56);
            auto* itemBtn = recentRows.at(i)->findChild<QAbstractButton*>("qaflHomeRecentItem");
            QVERIFY(itemBtn);
            QCOMPARE(itemBtn->text(), byAccessDesc.at(i)->title());
        }

        // Fill on a recent row (in a subgroup) selects that entry and triggers actionEntryAutoType.
        {
            auto* autoTypeAction = window.findChild<QAction*>("actionEntryAutoType");
            QVERIFY(autoTypeAction);
            auto* targetRow = recentRows.at(2);
            auto* fillBtn = targetRow->findChild<QPushButton*>("qaflHomeRecentFill");
            QVERIFY(fillBtn && fillBtn->isVisible() && fillBtn->isEnabled());
            QCOMPARE(fillBtn->text(), QStringLiteral("Fill"));

            QObject::disconnect(autoTypeAction, &QAction::triggered, nullptr, nullptr);
            QSignalSpy triggered(autoTypeAction, &QAction::triggered);
            Entry* selectedAtTrigger = nullptr;
            connect(autoTypeAction, &QAction::triggered, &window, [&] {
                selectedAtTrigger = dbWidget->currentSelectedEntry();
            });
            fillBtn->click();
            QCOMPARE(triggered.size(), 1);
            QCOMPARE(selectedAtTrigger, byAccessDesc.at(2));
        }

        // Clicking a recent row selects that entry in All items and shows its details card.
        {
            auto* itemBtn = recentRows.at(1)->findChild<QAbstractButton*>("qaflHomeRecentItem");
            QVERIFY(itemBtn);
            itemBtn->click();
            QCoreApplication::processEvents();
            QVERIFY(!Qafl::Home::isVisibleFor(dbWidget));
            QCOMPARE(dbWidget->getCurrentSearch(), QStringLiteral("*"));
            QCOMPARE(dbWidget->currentSelectedEntry(), byAccessDesc.at(1));
            auto* preview = dbWidget->findChild<QWidget*>("previewWidget");
            QVERIFY(preview && preview->isVisible());
        }

        // Favorites grid: 8 tiles matching favoriteEntries; clicking selects entry in All items + details card.
        homeBtn->click();
        QCoreApplication::processEvents();
        const auto favTiles = homePage->findChildren<QAbstractButton*>("qaflHomeFavoriteTile");
        QCOMPARE(favTiles.size(), Qafl::Home::MaxFavoriteItems);
        for (int i = 0; i < favTiles.size(); ++i) {
            QCOMPARE(favTiles.at(i)->text(), favs.at(i)->title());
        }
        favTiles.at(0)->click();
        QCoreApplication::processEvents();
        QVERIFY(!Qafl::Home::isVisibleFor(dbWidget));
        QCOMPARE(dbWidget->getCurrentSearch(), QStringLiteral("*"));
        QCOMPARE(dbWidget->currentSelectedEntry(), favs.at(0));

        // Healthy vault with no favorites shows calm empty/healthy states.
        auto healthyDb = makeVault("HealthyVault", true);
        auto* healthyEntry = addEntry(healthyDb->rootGroup(),
                                      QStringLiteral("Secure Mail"),
                                      QStringLiteral("safe@example.com"),
                                      QStringLiteral("X9#kL2$mP8!qR4vW"),
                                      QStringLiteral("https://safe.example"));
        healthyEntry->setTotp(Totp::createSettings(QStringLiteral("JBSWY3DPEHPK3PXP")));
        auto* healthyWidget = addOpenVault(window, healthyDb);
        auto* healthyHomeBtn = healthyWidget->findChild<QToolButton*>("qaflHome");
        QVERIFY(healthyHomeBtn);
        healthyHomeBtn->click();
        QCoreApplication::processEvents();
        auto* healthyPage = healthyWidget->findChild<QWidget*>("qaflHomePage");
        QCOMPARE(healthyPage->findChild<QLabel*>("qaflHomeSafetySummary")->text(),
                 QStringLiteral("Everything looks good"));
        QCOMPARE(healthyPage->findChild<QAbstractButton*>("qaflHomeChipTotp")->text(),
                 QStringLiteral("2FA saved everywhere"));
        auto* favEmpty = healthyPage->findChild<QLabel*>("qaflHomeFavoritesEmpty");
        QVERIFY(favEmpty && favEmpty->isVisible());
        QCOMPARE(favEmpty->text(), QStringLiteral("Star an item to keep it here."));

        // Verify Fill on Home still honors "Always ask before Auto-Type" through the real action.
        const auto askBefore = config()->get(Config::Security_AutoTypeAsk);
        const auto skipBefore = config()->get(Config::Security_AutoTypeSkipMainWindowConfirmation);
        const auto restoreAutoType = qScopeGuard([&] {
            config()->set(Config::Security_AutoTypeAsk, askBefore);
            config()->set(Config::Security_AutoTypeSkipMainWindowConfirmation, skipBefore);
            MessageBox::setNextAnswer(MessageBox::NoButton);
        });
        config()->set(Config::Security_AutoTypeAsk, true);
        config()->set(Config::Security_AutoTypeSkipMainWindowConfirmation, false);
        auto* platform = dynamic_cast<AutoTypePlatformTest*>(autoType()->platform());
        QVERIFY(platform);
        platform->clearActions();

        auto& askWindow = createWindow();
        const auto hideAsk = qScopeGuard([&] { askWindow.hide(); });
        askWindow.resize(1280, 800);
        auto askDb = makeVault("AskHome", true);
        auto* askEntry = addEntry(askDb->rootGroup(), QStringLiteral("Bank Login"), QStringLiteral("alex"));
        askEntry->setDefaultAutoTypeSequence(QStringLiteral("fixture"));
        auto* askWidget = addOpenVault(askWindow, askDb);
        askWindow.show();
        askWidget->findChild<QToolButton*>("qaflHome")->click();
        QCoreApplication::processEvents();
        auto* askFill = askWidget->findChild<QPushButton*>("qaflHomeRecentFill");
        QVERIFY(askFill && askFill->isVisible());
        MessageBox::setNextAnswer(MessageBox::No);
        askFill->click();
        QCOMPARE(platform->actionCount(), 0);
    }

    void testHomeNoSecretsAndKeyboardRtlClassic()
    {
        const auto clock = FixedClock::install(Clock::datetime(2026, 6, 18, 10, 0, 0));

        // 1. Secret safety: planted tokens must never appear in any Home widget text, tooltip, or accessible text.
        const QString pwToken = QStringLiteral("TKNhomePw91a2!");
        const QString notesToken = QStringLiteral("TKNhomeNotes82b3");
        const QString protAttrToken = QStringLiteral("TKNhomeProtAttr73c4");
        const QString plainAttrToken = QStringLiteral("TKNhomePlainAttr64d5");
        const QString totpSeed = QStringLiteral("ONSWG4TFOQQG63TH");
        const QString protTitleToken = QStringLiteral("TKNhomeProtTitle55e6");
        const QString protUserToken = QStringLiteral("TKNhomeProtUser46f7");
        const QString urlToken = QStringLiteral("TKNhomeUrl37g8");

        auto secretDb = makeVault("SecretHomeVault", true);
        auto* e1 = addEntry(secretDb->rootGroup(),
                            QStringLiteral("Visible Service"),
                            QStringLiteral("visible.user"),
                            pwToken,
                            QStringLiteral("https://%1.example").arg(urlToken),
                            QStringLiteral("Favorite"));
        e1->setNotes(notesToken);
        e1->attributes()->set(QStringLiteral("secret-attr"), protAttrToken, true);
        e1->attributes()->set(QStringLiteral("plain-attr"), plainAttrToken, false);
        e1->setTotp(Totp::createSettings(totpSeed));
        const QString totpCode = e1->totp();
        QVERIFY(!totpCode.isEmpty());

        auto* e2 = addEntry(secretDb->rootGroup(),
                            protTitleToken,
                            protUserToken,
                            QStringLiteral("TKNhomePwSecond11!"),
                            QStringLiteral("https://%1-two.example").arg(urlToken),
                            QStringLiteral("Favorite"));
        e2->attributes()->set(EntryAttributes::TitleKey, protTitleToken, true);
        e2->attributes()->set(EntryAttributes::UserNameKey, protUserToken, true);
        e2->setNotes(notesToken);
        secretDb->updateTagList();

        auto& window = createWindow();
        const auto hideWindow = qScopeGuard([&] { window.hide(); });
        window.resize(1280, 800);
        auto* dbWidget = addOpenVault(window, secretDb);
        window.show();
        QCoreApplication::processEvents();

        auto* homeBtn = dbWidget->findChild<QToolButton*>("qaflHome");
        auto* allBtn = dbWidget->findChild<QToolButton*>("qaflAllItems");
        auto* homePage = dbWidget->findChild<QWidget*>("qaflHomePage");
        QVERIFY(homeBtn && allBtn && homePage);
        homeBtn->click();
        QCoreApplication::processEvents();

        const QStringList forbidden{pwToken,
                                    notesToken,
                                    protAttrToken,
                                    plainAttrToken,
                                    totpSeed,
                                    totpCode,
                                    protTitleToken,
                                    protUserToken,
                                    urlToken,
                                    QStringLiteral("otpauth")};
        const QStringList homeTexts = collectWidgetTexts(homePage);
        QVERIFY(!homeTexts.isEmpty());
        for (const QString& text : homeTexts) {
            for (const QString& secret : forbidden) {
                QVERIFY2(!text.contains(secret, Qt::CaseInsensitive),
                         qPrintable(QStringLiteral("Home leaked %1 in %2").arg(secret, text)));
            }
        }

        // 2. Keyboard navigation and accessible names.
        QVERIFY(!homeBtn->accessibleName().isEmpty());
        for (auto* control : homePage->findChildren<QWidget*>()) {
            if (qobject_cast<QAbstractButton*>(control) || qobject_cast<QLineEdit*>(control)) {
                QVERIFY2(!control->accessibleName().isEmpty(), qPrintable(control->objectName()));
            }
        }

        window.raise();
        window.activateWindow();
        if (!window.isActiveWindow()) {
            QApplication::setActiveWindow(&window);
        }
        auto* searchEdit = window.findChild<QLineEdit*>("searchEdit");
        QVERIFY(searchEdit);
        searchEdit->setFocus();
        QCoreApplication::processEvents();
        QTest::keyClick(searchEdit, Qt::Key_Tab);
        QCoreApplication::processEvents();
        QCOMPARE(QApplication::focusWidget(), static_cast<QWidget*>(homeBtn));

        // Arrow keys in sidebar move between Home and All items.
        QTest::keyClick(homeBtn, Qt::Key_Down);
        QCoreApplication::processEvents();
        QCOMPARE(QApplication::focusWidget(), static_cast<QWidget*>(allBtn));
        QTest::keyClick(allBtn, Qt::Key_Up);
        QCoreApplication::processEvents();
        QCOMPARE(QApplication::focusWidget(), static_cast<QWidget*>(homeBtn));

        // Tab walks inside Home in visual order.
        auto* nameEdit = homePage->findChild<QLineEdit*>("qaflHomeNameEdit");
        auto* nameDismiss = homePage->findChild<QPushButton*>("qaflHomeNameDismiss");
        auto* openSafety = homePage->findChild<QPushButton*>("qaflHomeOpenSafety");
        auto* backupChip = homePage->findChild<QAbstractButton*>("qaflHomeChipBackup");
        auto* totpChip = homePage->findChild<QAbstractButton*>("qaflHomeChipTotp");
        auto* autoLockChip = homePage->findChild<QAbstractButton*>("qaflHomeChipAutoLock");
        const auto recentItems = homePage->findChildren<QAbstractButton*>("qaflHomeRecentItem");
        const auto recentFills = homePage->findChildren<QPushButton*>("qaflHomeRecentFill");
        const auto favTiles = homePage->findChildren<QAbstractButton*>("qaflHomeFavoriteTile");
        QVERIFY(nameEdit && nameDismiss && openSafety && backupChip && totpChip && autoLockChip);
        QVERIFY(!recentItems.isEmpty() && !recentFills.isEmpty() && !favTiles.isEmpty());

        nameEdit->setFocus();
        QCoreApplication::processEvents();
        const QList<QWidget*> expectedHomeTabs{
            nameDismiss, openSafety, backupChip, totpChip, autoLockChip, recentItems.first(), recentFills.first()};
        for (QWidget* expected : expectedHomeTabs) {
            QTest::keyClick(QApplication::focusWidget(), Qt::Key_Tab);
            QCoreApplication::processEvents();
            QCOMPARE(QApplication::focusWidget(), expected);
        }

        // 3. RTL mirroring in Arabic.
        {
            const auto translators = installTestLanguage("ar");
            Qafl::Settings::setHomeUserName(QStringLiteral("سارة"));
            Qafl::Settings::setHomeNameAsked(true);
            kpxcApp->applyTheme();

            auto& arWindow = createWindow();
            const auto hideAr = qScopeGuard([&] { arWindow.hide(); });
            arWindow.resize(1280, 800);
            Entry* arSelected = nullptr;
            auto arDb = makeDemoVault(QStringLiteral("الخزنة الشخصية"), arSelected, true);
            auto* arWidget = addOpenVault(arWindow, arDb);
            arWindow.show();
            QCoreApplication::processEvents();

            auto* arHomeBtn = arWidget->findChild<QToolButton*>("qaflHome");
            auto* arHomePage = arWidget->findChild<QWidget*>("qaflHomePage");
            QVERIFY(arHomeBtn && arHomePage);
            arHomeBtn->click();
            QCoreApplication::processEvents();

            QCOMPARE(arHomePage->layoutDirection(), Qt::RightToLeft);
            const int sidebarX = arHomeBtn->mapTo(&arWindow, QPoint(0, 0)).x();
            const int pageX = arHomePage->mapTo(&arWindow, QPoint(0, 0)).x();
            QVERIFY2(sidebarX > pageX, qPrintable(QStringLiteral("sidebarX=%1 pageX=%2").arg(sidebarX).arg(pageX)));

            auto* arBackup = arHomePage->findChild<QAbstractButton*>("qaflHomeChipBackup");
            auto* arTotp = arHomePage->findChild<QAbstractButton*>("qaflHomeChipTotp");
            auto* arAutoLock = arHomePage->findChild<QAbstractButton*>("qaflHomeChipAutoLock");
            QVERIFY(arBackup && arTotp && arAutoLock);
            QVERIFY(arBackup->mapTo(&arWindow, QPoint(0, 0)).x() > arTotp->mapTo(&arWindow, QPoint(0, 0)).x());
            QVERIFY(arTotp->mapTo(&arWindow, QPoint(0, 0)).x() > arAutoLock->mapTo(&arWindow, QPoint(0, 0)).x());

            auto* arRow = arHomePage->findChild<QWidget*>("qaflHomeRecentRow");
            QVERIFY(arRow);
            auto* arItem = arRow->findChild<QAbstractButton*>("qaflHomeRecentItem");
            auto* arFill = arRow->findChild<QPushButton*>("qaflHomeRecentFill");
            QVERIFY(arItem && arFill);
            QVERIFY(arFill->mapTo(&arWindow, QPoint(0, 0)).x() < arItem->mapTo(&arWindow, QPoint(0, 0)).x());
        }

        // 4. Classic theme has no Home button, Home page, or content stack.
        config()->set(Config::GUI_ApplicationTheme, "classic");
        kpxcApp->applyTheme();
        auto& classicWindow = createWindow();
        const auto hideClassic = qScopeGuard([&] { classicWindow.hide(); });
        classicWindow.resize(1200, 760);
        Entry* classicSelected = nullptr;
        auto classicDb = makeDemoVault("ClassicNoHome", classicSelected);
        auto* classicWidget = addOpenVault(classicWindow, classicDb);
        classicWindow.show();
        QCoreApplication::processEvents();
        QVERIFY(!classicWidget->findChild<QWidget*>("qaflHome"));
        QVERIFY(!classicWidget->findChild<QWidget*>("qaflHomePage"));
        QVERIFY(!classicWidget->findChild<QWidget*>("qaflContentStack"));
    }

    void testKeyboardShortcutsOverlay()
    {
        // Pure token splitting checks (including macOS NativeText symbols and literal '+' keys).
        QCOMPARE(Qafl::Shortcuts::keycapTokensFromNativeText(QStringLiteral("Ctrl+Shift+U")),
                 (QStringList{QStringLiteral("Ctrl"), QStringLiteral("Shift"), QStringLiteral("U")}));
        QCOMPARE(Qafl::Shortcuts::keycapTokensFromNativeText(QStringLiteral("Ctrl+/")),
                 (QStringList{QStringLiteral("Ctrl"), QStringLiteral("/")}));
        QCOMPARE(Qafl::Shortcuts::keycapTokensFromNativeText(QStringLiteral("Ctrl+,")),
                 (QStringList{QStringLiteral("Ctrl"), QStringLiteral(",")}));
        QCOMPARE(Qafl::Shortcuts::keycapTokensFromNativeText(QStringLiteral("Ctrl++")),
                 (QStringList{QStringLiteral("Ctrl"), QStringLiteral("+")}));
        QCOMPARE(Qafl::Shortcuts::keycapTokensFromNativeText(QStringLiteral("Del")),
                 (QStringList{QStringLiteral("Del")}));
        QCOMPARE(Qafl::Shortcuts::keycapTokensFromNativeText(QStringLiteral("\u21e7\u2318U")),
                 (QStringList{QStringLiteral("\u21e7"), QStringLiteral("\u2318"), QStringLiteral("U")}));
        QCOMPARE(Qafl::Shortcuts::keycapTokensFromNativeText(QStringLiteral("\u2318/")),
                 (QStringList{QStringLiteral("\u2318"), QStringLiteral("/")}));
        QCOMPARE(Qafl::Shortcuts::keycapTokensFromNativeText(QStringLiteral("\u2318+")),
                 (QStringList{QStringLiteral("\u2318"), QStringLiteral("+")}));

        auto& window = createWindow();
        const auto hideWindow = qScopeGuard([&] { window.hide(); });
        window.resize(1280, 800);
        Entry* selected = nullptr;
        auto db = makeDemoVault("ShortcutsVault", selected);
        selected->setTotp(Totp::createSettings(QStringLiteral("JBSWY3DPEHPK3PXP")));
        auto* dbWidget = addOpenVault(window, db);
        window.show();
        window.raise();
        window.activateWindow();
        if (!window.isActiveWindow() && !QTest::qWaitForWindowActive(&window, 1000)) {
            QApplication::setActiveWindow(&window);
        }
        // Leave Home so entryView can receive focus and selection.
        dbWidget->findChild<QToolButton*>("qaflAllItems")->click();
        QCoreApplication::processEvents();
        dbWidget->entryView()->setCurrentEntry(selected);
        dbWidget->entryView()->setFocus();
        QCoreApplication::processEvents();

        auto* overlay = window.findChild<QWidget*>("qaflShortcutsOverlay");
        QVERIFY(overlay);
        QVERIFY(!overlay->isVisible());
        auto* card = overlay->findChild<QWidget*>("qaflShortcutsCard");
        auto* title = overlay->findChild<QLabel*>("qaflShortcutsTitle");
        auto* search = overlay->findChild<QLineEdit*>("qaflShortcutsSearch");
        auto* list = overlay->findChild<QListView*>("qaflShortcutsList");
        auto* empty = overlay->findChild<QLabel*>("qaflShortcutsEmpty");
        QVERIFY(card && title && search && list && empty);
        QVERIFY(!overlay->graphicsEffect());
        QVERIFY(!card->graphicsEffect());

        auto findRowById = [list](const QString& id) {
            const auto* model = list->model();
            for (int r = 0; r < model->rowCount(); ++r) {
                const auto idx = model->index(r, 0);
                if (idx.data(Qafl::Shortcuts::ActionIdRole).toString() == id) {
                    return idx;
                }
            }
            return QModelIndex();
        };

        auto rowLabels = [list] {
            QStringList labels;
            const auto* model = list->model();
            for (int r = 0; r < model->rowCount(); ++r) {
                labels.append(model->index(r, 0).data(Qt::DisplayRole).toString());
            }
            return labels;
        };

        // 1. Opens with Ctrl+/, centered 640 px over main window, and Esc closes and returns focus.
        QCOMPARE(QApplication::focusWidget(), static_cast<QWidget*>(dbWidget->entryView()));
        QTest::keyClick(dbWidget->entryView(), Qt::Key_Slash, Qt::ControlModifier);
        QCoreApplication::processEvents();
        QVERIFY(overlay->isVisible());
        QCOMPARE(title->text(), QStringLiteral("Keyboard shortcuts"));
        QCOMPARE(card->width(), 640);
        const QPoint cardCenter = card->mapToGlobal(card->rect().center());
        const QPoint windowCenter = window.mapToGlobal(window.rect().center());
        QVERIFY2(qAbs(cardCenter.x() - windowCenter.x()) <= 2,
                 qPrintable(QStringLiteral("cardCenter.x=%1 windowCenter.x=%2").arg(cardCenter.x()).arg(windowCenter.x())));
        QVERIFY2(qAbs(cardCenter.y() - windowCenter.y()) <= 2,
                 qPrintable(QStringLiteral("cardCenter.y=%1 windowCenter.y=%2").arg(cardCenter.y()).arg(windowCenter.y())));
        QVERIFY(search->hasFocus());
        QVERIFY(!overlay->findChild<QAbstractAnimation*>("qaflWindowFade"));
        QCOMPARE(overlay->windowOpacity(), 1.0);

        // Groups and rows present; Password generator (no default shortcut) is hidden.
        const auto labels = rowLabels();
        for (const QString& expected : {QStringLiteral("Items"),
                                        QStringLiteral("New item"),
                                        QStringLiteral("Edit"),
                                        QStringLiteral("Delete"),
                                        QStringLiteral("Copy username"),
                                        QStringLiteral("Copy password"),
                                        QStringLiteral("Copy one-time code"),
                                        QStringLiteral("Open URL"),
                                        QStringLiteral("Auto-Type"),
                                        QStringLiteral("Vault"),
                                        QStringLiteral("Lock"),
                                        QStringLiteral("Search"),
                                        QStringLiteral("Command palette"),
                                        QStringLiteral("Save"),
                                        QStringLiteral("App"),
                                        QStringLiteral("Settings"),
                                        QStringLiteral("Keyboard shortcuts")}) {
            QVERIFY2(labels.contains(expected), qPrintable(expected));
        }
        QVERIFY(!labels.contains(QStringLiteral("Password generator")));

        // Esc closes and returns focus to entryView.
        QTest::keyClick(search, Qt::Key_Escape);
        QCoreApplication::processEvents();
        QVERIFY(!overlay->isVisible());
        QCOMPARE(QApplication::focusWidget(), static_cast<QWidget*>(dbWidget->entryView()));

        // Motion policy v2: respects animations on (90 ms fade) and off (instant).
        {
            Qafl::Motion::setEnabledOverride(true);
            const auto restoreMotion = qScopeGuard([] { Qafl::Motion::setEnabledOverride(std::nullopt); });
            QTest::keyClick(dbWidget->entryView(), Qt::Key_Slash, Qt::ControlModifier);
            QVERIFY(overlay->isVisible());
            auto* fade = overlay->findChild<QAbstractAnimation*>("qaflWindowFade");
            QVERIFY(fade);
            QCOMPARE(fade->duration(), 90);
            QTest::keyClick(search, Qt::Key_Escape);
            QVERIFY(!overlay->isVisible());
            QVERIFY(!overlay->findChild<QAbstractAnimation*>("qaflWindowFade"));
        }

        // 2. Opens from top-bar ⋯ menu.
        auto* moreMenu = window.findChild<QMenu*>("qaflMoreMenu");
        auto* shortcutsAction = window.findChild<QAction*>("actionKeyboardShortcuts");
        QVERIFY(moreMenu && shortcutsAction);
        QVERIFY(moreMenu->actions().contains(shortcutsAction));
        shortcutsAction->trigger();
        QCoreApplication::processEvents();
        QVERIFY(overlay->isVisible());

        // Clicking outside closes.
        QTest::mouseClick(&window, Qt::LeftButton, Qt::NoModifier, QPoint(8, 80));
        QCoreApplication::processEvents();
        QVERIFY(!overlay->isVisible());

        // 3. Opens from Ctrl+K command palette.
        window.raise();
        window.activateWindow();
        if (!window.isActiveWindow()) {
            QApplication::setActiveWindow(&window);
        }
        dbWidget->entryView()->setFocus();
        QCoreApplication::processEvents();
        auto* topSearch = window.findChild<QLineEdit*>("searchEdit");
        QVERIFY(topSearch);
        QTest::keyClick(dbWidget->entryView(), Qt::Key_K, Qt::ControlModifier);
        QCoreApplication::processEvents();
        auto* palette = window.findChild<QWidget*>("qaflCommandPalette");
        QVERIFY(palette && palette->isVisible());
        topSearch->setText(QStringLiteral("Keyboard shortcuts"));
        QCoreApplication::processEvents();
        auto* paletteResults = palette->findChild<QListView*>("qaflCommandResults");
        QVERIFY(paletteResults);
        QCOMPARE(paletteResults->currentIndex().data().toString(), QStringLiteral("Keyboard shortcuts"));
        QTest::keyClick(topSearch, Qt::Key_Return);
        QCoreApplication::processEvents();
        QVERIFY(!palette->isVisible());
        QVERIFY(overlay->isVisible());

        // 4. Live custom shortcuts: changing an action's shortcut updates the list; clearing hides it.
        auto* generatorAction = window.findChild<QAction*>("actionPasswordGenerator");
        auto* editAction = window.findChild<QAction*>("actionEntryEdit");
        QVERIFY(generatorAction && editAction);
        const auto origGenShortcut = generatorAction->shortcuts();
        const auto origEditShortcut = editAction->shortcuts();
        const auto restoreShortcuts = qScopeGuard([&] {
            generatorAction->setShortcuts(origGenShortcut);
            editAction->setShortcuts(origEditShortcut);
        });

        generatorAction->setShortcut(QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_G));
        editAction->setShortcut(QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_E));
        QCoreApplication::processEvents();
        const auto genIdx = findRowById(QStringLiteral("actionPasswordGenerator"));
        const auto editIdx = findRowById(QStringLiteral("actionEntryEdit"));
        QVERIFY(genIdx.isValid());
        QCOMPARE(genIdx.data(Qt::DisplayRole).toString(), QStringLiteral("Password generator"));
        QCOMPARE(genIdx.data(Qafl::Shortcuts::ShortcutTextRole).toString(),
                 QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_G).toString(QKeySequence::NativeText));
        QVERIFY(editIdx.isValid());
        QCOMPARE(editIdx.data(Qafl::Shortcuts::ShortcutTextRole).toString(),
                 QKeySequence(Qt::CTRL | Qt::ALT | Qt::Key_E).toString(QKeySequence::NativeText));

        // Clearing shortcut hides the row.
        generatorAction->setShortcut(QKeySequence());
        QCoreApplication::processEvents();
        QVERIFY(!findRowById(QStringLiteral("actionPasswordGenerator")).isValid());

        // 5. Search filter works, hides empty groups, and shows empty state when nothing matches.
        search->setText(QStringLiteral("Copy"));
        QCoreApplication::processEvents();
        const auto filtered = rowLabels();
        QCOMPARE(filtered, (QStringList{QStringLiteral("Items"),
                                        QStringLiteral("Copy username"),
                                        QStringLiteral("Copy password"),
                                        QStringLiteral("Copy one-time code")}));
        QVERIFY(!empty->isVisible());

        // Arrow keys move selection across filtered rows.
        QCOMPARE(list->currentIndex().data(Qt::DisplayRole).toString(), QStringLiteral("Copy username"));
        QTest::keyClick(search, Qt::Key_Down);
        QCOMPARE(list->currentIndex().data(Qt::DisplayRole).toString(), QStringLiteral("Copy password"));
        QTest::keyClick(search, Qt::Key_Up);
        QCOMPARE(list->currentIndex().data(Qt::DisplayRole).toString(), QStringLiteral("Copy username"));

        search->setText(QStringLiteral("zzzz-no-match"));
        QCoreApplication::processEvents();
        QCOMPARE(list->model()->rowCount(), 0);
        QVERIFY(empty->isVisible());

        // 6. Enter triggers an enabled action and closes.
        auto* settingsAction = window.findChild<QAction*>("actionSettings");
        QVERIFY(settingsAction && settingsAction->isEnabled() && !settingsAction->isChecked());
        search->setText(QStringLiteral("Settings"));
        QCoreApplication::processEvents();
        QCOMPARE(list->currentIndex().data(Qafl::Shortcuts::ActionIdRole).toString(), QStringLiteral("actionSettings"));
        QTest::keyClick(search, Qt::Key_Return);
        QCoreApplication::processEvents();
        QVERIFY(!overlay->isVisible());
        QVERIFY(settingsAction->isChecked());
        settingsAction->trigger();
        QCoreApplication::processEvents();
        QVERIFY(!settingsAction->isChecked());

        // 7. Disabled actions are shown when they have a shortcut, and pressing Enter does NOT run them.
        auto* saveAction = window.findChild<QAction*>("actionDatabaseSave");
        QVERIFY(saveAction);
        db->markAsClean();
        saveAction->setEnabled(false);
        QSignalSpy saveSpy(saveAction, &QAction::triggered);

        dbWidget->entryView()->setFocus();
        QCoreApplication::processEvents();
        QTest::keyClick(dbWidget->entryView(), Qt::Key_Slash, Qt::ControlModifier);
        QCoreApplication::processEvents();
        QVERIFY(overlay->isVisible());
        search->setText(QStringLiteral("Save"));
        QCoreApplication::processEvents();
        const auto saveIdx = list->currentIndex();
        QVERIFY(saveIdx.isValid());
        QCOMPARE(saveIdx.data(Qafl::Shortcuts::ActionIdRole).toString(), QStringLiteral("actionDatabaseSave"));
        QCOMPARE(saveIdx.data(Qafl::Shortcuts::ActionEnabledRole).toBool(), false);
        QTest::keyClick(search, Qt::Key_Return);
        QCoreApplication::processEvents();
        QCOMPARE(saveSpy.size(), 0);
        QVERIFY(overlay->isVisible());
        QTest::keyClick(search, Qt::Key_Escape);
        QCoreApplication::processEvents();
        QVERIFY(!overlay->isVisible());

        // 8. RTL mirroring (label on leading/right side, keycaps on trailing/left side, keycaps stay LTR inside).
        const QRect sampleRow(0, 0, 620, 34);
        const QStringList multiTokens{QStringLiteral("Ctrl"), QStringLiteral("Shift"), QStringLiteral("U")};
        const auto ltrGeom = Qafl::Shortcuts::computeRowGeometry(sampleRow, Qt::LeftToRight, multiTokens);
        const auto rtlGeom = Qafl::Shortcuts::computeRowGeometry(sampleRow, Qt::RightToLeft, multiTokens);
        QVERIFY(ltrGeom.labelRect.left() < ltrGeom.keycapsGroupRect.left());
        QVERIFY(rtlGeom.labelRect.left() > rtlGeom.keycapsGroupRect.left());
        QCOMPARE(ltrGeom.keycapRects.size(), 3);
        QCOMPARE(rtlGeom.keycapRects.size(), 3);
        QVERIFY(ltrGeom.keycapRects.at(0).left() < ltrGeom.keycapRects.at(1).left());
        QVERIFY(ltrGeom.keycapRects.at(1).left() < ltrGeom.keycapRects.at(2).left());
        // Inside the trailing keycap cluster, order stays strictly LTR even in RTL!
        QVERIFY(rtlGeom.keycapRects.at(0).left() < rtlGeom.keycapRects.at(1).left());
        QVERIFY(rtlGeom.keycapRects.at(1).left() < rtlGeom.keycapRects.at(2).left());

        {
            const auto pendingTranslator = installPendingKeysArabic();
            const auto translators = installTestLanguage("ar");
            kpxcApp->applyTheme();
            auto& arWindow = createWindow();
            const auto hideAr = qScopeGuard([&] { arWindow.hide(); });
            arWindow.resize(1280, 800);
            Entry* arSelected = nullptr;
            auto arDb = makeDemoVault(QStringLiteral("الخزنة الشخصية"), arSelected, true);
            addOpenVault(arWindow, arDb);
            arWindow.show();
            arWindow.activateWindow();
            if (!arWindow.isActiveWindow()) {
                QApplication::setActiveWindow(&arWindow);
            }
            QCoreApplication::processEvents();

            auto* arAction = arWindow.findChild<QAction*>("actionKeyboardShortcuts");
            auto* arOverlay = arWindow.findChild<QWidget*>("qaflShortcutsOverlay");
            QVERIFY(arAction && arOverlay);
            arAction->trigger();
            QCoreApplication::processEvents();
            QVERIFY(arOverlay->isVisible());
            QCOMPARE(arOverlay->layoutDirection(), Qt::RightToLeft);
            auto* arTitle = arOverlay->findChild<QLabel*>("qaflShortcutsTitle");
            auto* arList = arOverlay->findChild<QListView*>("qaflShortcutsList");
            QVERIFY(arTitle && arList);
            QCOMPARE(arList->layoutDirection(), Qt::RightToLeft);
            QCOMPARE(arTitle->text(), QStringLiteral("اختصارات لوحة المفاتيح"));
            QTest::keyClick(arOverlay->findChild<QLineEdit*>("qaflShortcutsSearch"), Qt::Key_Escape);
            QCoreApplication::processEvents();
            QVERIFY(!arOverlay->isVisible());
        }

        // 9. Classic theme unchanged: no overlay installed and Ctrl+/ does nothing new.
        config()->set(Config::GUI_ApplicationTheme, "classic");
        kpxcApp->applyTheme();
        auto& classicWindow = createWindow();
        const auto hideClassic = qScopeGuard([&] { classicWindow.hide(); });
        classicWindow.resize(1200, 760);
        classicWindow.show();
        classicWindow.activateWindow();
        if (!classicWindow.isActiveWindow()) {
            QApplication::setActiveWindow(&classicWindow);
        }
        QCoreApplication::processEvents();
        QVERIFY(!classicWindow.findChild<QWidget*>("qaflShortcutsOverlay"));
        QDesktopServices::setUrlHandler(QStringLiteral("file"), this, "ignoreClassicUrl");
        const auto unsetHandler = qScopeGuard([] { QDesktopServices::unsetUrlHandler(QStringLiteral("file")); });
        QTest::keyClick(&classicWindow, Qt::Key_Slash, Qt::ControlModifier);
        QCoreApplication::processEvents();
        QVERIFY(!classicWindow.findChild<QWidget*>("qaflShortcutsOverlay"));
    }

    void testCaptureScreenshots()
    {
        const auto shotDir = qEnvironmentVariable("QAFL_SHOT_DIR");
        if (shotDir.isEmpty()) {
            return;
        }
        QVERIFY(QDir().mkpath(shotDir));
        const QDir dir(shotDir);

        auto showPreview = [](DatabaseWidget* dbWidget, Entry* selected) {
            if (auto* preview = dbWidget->findChild<QWidget*>("previewWidget")) {
                preview->show();
            }
            dbWidget->entryView()->clearSelection();
            dbWidget->entryView()->setCurrentEntry(selected);
            QCoreApplication::processEvents();
            QTest::qWait(20);
        };

        config()->set(Config::Security_LockDatabaseIdle, true);
        config()->set(Config::Security_LockDatabaseIdleSeconds, 240);

        // 1. Main warm light
        {
            const auto translators = installTestLanguage("en");
            config()->set(Config::GUI_ApplicationTheme, "light");
            Qafl::Settings::setNeutrals(Qafl::Settings::Neutrals::Warm);
            kpxcApp->applyTheme();

            auto& window = createWindow();
            const auto hideWindow = qScopeGuard([&] { window.hide(); });
            window.findChild<QAction*>("actionAllowScreenCapture")->setChecked(true);
            window.resize(1280, 800);
            Entry* selected = nullptr;
            auto db = makeDemoVault("Personal", selected, false);
            QVERIFY(db->saveAs(m_configDir.filePath("shot-personal-light.kdbx")));
            auto* dbWidget = addOpenVault(window, db);
            window.show();
            showPreview(dbWidget, selected);
            auto* fill = dbWidget->findChild<QPushButton*>("qaflFillButton");
            QVERIFY(fill && fill->isVisible());

            saveCompositeShot(window, nullptr, dir.filePath("main-warm-light.png"));

            // 4. More menu open (light)
            auto* more = window.findChild<QToolButton*>("qaflMore");
            auto* moreMenu = window.findChild<QMenu*>("qaflMoreMenu");
            QVERIFY(more && moreMenu);
            moreMenu->popup(more->mapToGlobal(QPoint(0, more->height())));
            QCoreApplication::processEvents();
            const QPoint moreOffset =
                more->mapTo(&window, QPoint(more->width() - moreMenu->width(), more->height() + 2));
            saveCompositeShot(window, moreMenu, dir.filePath("more-menu-light.png"), moreOffset);
            moreMenu->hide();

            // 5. Vault switcher open with two vaults (light)
            Entry* workEntry = nullptr;
            auto workDb = makeDemoVault("Work", workEntry, false);
            QVERIFY(workDb->saveAs(m_configDir.filePath("shot-work-light.kdbx")));
            addOpenVault(window, workDb);
            auto* tabs = window.findChild<DatabaseTabWidget*>("tabWidget");
            tabs->setCurrentWidget(dbWidget);
            showPreview(dbWidget, selected);
            auto* switcher = window.findChild<QToolButton*>("qaflVaultSwitcher");
            auto* vaultMenu = window.findChild<QMenu*>("qaflVaultMenu");
            QVERIFY(switcher && vaultMenu);
            vaultMenu->popup(switcher->mapToGlobal(QPoint(0, switcher->height())));
            QCoreApplication::processEvents();
            const QPoint switcherOffset = switcher->mapTo(&window, QPoint(0, switcher->height() + 2));
            saveCompositeShot(window, vaultMenu, dir.filePath("vault-switcher-two-vaults-light.png"), switcherOffset);
            vaultMenu->hide();
        }

        // 2. Night dark
        {
            const auto translators = installTestLanguage("en");
            config()->set(Config::GUI_ApplicationTheme, "dark");
            Qafl::Settings::setNeutrals(Qafl::Settings::Neutrals::Warm);
            kpxcApp->applyTheme();

            auto& window = createWindow();
            const auto hideWindow = qScopeGuard([&] { window.hide(); });
            window.findChild<QAction*>("actionAllowScreenCapture")->setChecked(true);
            window.resize(1280, 800);
            Entry* selected = nullptr;
            auto db = makeDemoVault("Personal", selected, false);
            QVERIFY(db->saveAs(m_configDir.filePath("shot-personal-dark.kdbx")));
            auto* dbWidget = addOpenVault(window, db);
            window.show();
            showPreview(dbWidget, selected);
            auto* fill = dbWidget->findChild<QPushButton*>("qaflFillButton");
            QVERIFY(fill && fill->isVisible());

            saveCompositeShot(window, nullptr, dir.filePath("main-night-dark.png"));

            // More menu open (dark)
            auto* more = window.findChild<QToolButton*>("qaflMore");
            auto* moreMenu = window.findChild<QMenu*>("qaflMoreMenu");
            QVERIFY(more && moreMenu);
            moreMenu->popup(more->mapToGlobal(QPoint(0, more->height())));
            QCoreApplication::processEvents();
            const QPoint moreOffset =
                more->mapTo(&window, QPoint(more->width() - moreMenu->width(), more->height() + 2));
            saveCompositeShot(window, moreMenu, dir.filePath("more-menu-dark.png"), moreOffset);
            moreMenu->hide();
        }

        // 3. Arabic warm light
        {
            const auto translators = installTestLanguage("ar");
            config()->set(Config::GUI_ApplicationTheme, "light");
            Qafl::Settings::setNeutrals(Qafl::Settings::Neutrals::Warm);
            kpxcApp->applyTheme();

            auto& window = createWindow();
            const auto hideWindow = qScopeGuard([&] { window.hide(); });
            window.findChild<QAction*>("actionAllowScreenCapture")->setChecked(true);
            window.resize(1280, 800);
            Entry* selected = nullptr;
            auto db = makeDemoVault(QStringLiteral("الخزنة الشخصية"), selected, true);
            QVERIFY(db->saveAs(m_configDir.filePath("shot-personal-ar.kdbx")));
            auto* dbWidget = addOpenVault(window, db);
            window.show();
            showPreview(dbWidget, selected);
            auto* fill = dbWidget->findChild<QPushButton*>("qaflFillButton");
            QVERIFY(fill && fill->isVisible());

            saveCompositeShot(window, nullptr, dir.filePath("main-arabic-warm-light.png"));

            // More menu open (Arabic RTL)
            auto* more = window.findChild<QToolButton*>("qaflMore");
            auto* moreMenu = window.findChild<QMenu*>("qaflMoreMenu");
            QVERIFY(more && moreMenu);
            moreMenu->popup(more->mapToGlobal(QPoint(0, more->height())));
            QCoreApplication::processEvents();
            const QPoint moreOffset = more->mapTo(&window, QPoint(0, more->height() + 2));
            saveCompositeShot(window, moreMenu, dir.filePath("more-menu-ar.png"), moreOffset);
            moreMenu->hide();
        }

        // 4. Home screenshots: home-light.png, home-dark.png, home-ar.png, home-name-prompt-light.png
        {
            const auto clock = FixedClock::install(Clock::datetime(2026, 6, 18, 9, 30, 0));
            config()->set(Config::BackupBeforeSave, true);
            config()->set(Config::Security_LockDatabaseIdle, true);
            config()->set(Config::Security_LockDatabaseIdleSeconds, 900);

            auto populateHomeTimestamps = [](const QSharedPointer<Database>& db) {
                int step = 0;
                for (Entry* entry : db->rootGroup()->entriesRecursive()) {
                    if (!entry->isRecycled()) {
                        setLastAccessTime(entry, Clock::datetime(2026, 6, 18, 9, 15, 0).addSecs(-step * 1800));
                        ++step;
                    }
                }
            };

            // home-light.png + home-name-prompt-light.png
            {
                const auto translators = installTestLanguage("en");
                config()->set(Config::GUI_ApplicationTheme, "light");
                Qafl::Settings::setNeutrals(Qafl::Settings::Neutrals::Warm);
                Qafl::Settings::setHomeUserName(QStringLiteral("Alex"));
                Qafl::Settings::setHomeNameAsked(true);
                kpxcApp->applyTheme();

                auto& window = createWindow();
                const auto hideWindow = qScopeGuard([&] { window.hide(); });
                window.findChild<QAction*>("actionAllowScreenCapture")->setChecked(true);
                window.resize(1280, 800);
                Entry* selected = nullptr;
                auto db = makeDemoVault("Personal", selected, false);
                populateHomeTimestamps(db);
                auto* dbWidget = addOpenVault(window, db);
                window.show();
                dbWidget->findChild<QToolButton*>("qaflHome")->click();
                QCoreApplication::processEvents();
                QTest::qWait(20);
                saveCompositeShot(window, nullptr, dir.filePath("home-light.png"));

                Qafl::Settings::setHomeUserName({});
                Qafl::Settings::setHomeNameAsked(false);
                QCoreApplication::processEvents();
                QTest::qWait(20);
                saveCompositeShot(window, nullptr, dir.filePath("home-name-prompt-light.png"));
            }

            // home-dark.png
            {
                const auto translators = installTestLanguage("en");
                config()->set(Config::GUI_ApplicationTheme, "dark");
                Qafl::Settings::setNeutrals(Qafl::Settings::Neutrals::Warm);
                Qafl::Settings::setHomeUserName(QStringLiteral("Alex"));
                Qafl::Settings::setHomeNameAsked(true);
                kpxcApp->applyTheme();

                auto& window = createWindow();
                const auto hideWindow = qScopeGuard([&] { window.hide(); });
                window.findChild<QAction*>("actionAllowScreenCapture")->setChecked(true);
                window.resize(1280, 800);
                Entry* selected = nullptr;
                auto db = makeDemoVault("Personal", selected, false);
                populateHomeTimestamps(db);
                auto* dbWidget = addOpenVault(window, db);
                window.show();
                dbWidget->findChild<QToolButton*>("qaflHome")->click();
                QCoreApplication::processEvents();
                QTest::qWait(20);
                saveCompositeShot(window, nullptr, dir.filePath("home-dark.png"));
            }

            // home-ar.png
            {
                const auto translators = installTestLanguage("ar");
                config()->set(Config::GUI_ApplicationTheme, "light");
                Qafl::Settings::setNeutrals(Qafl::Settings::Neutrals::Warm);
                Qafl::Settings::setHomeUserName(QStringLiteral("سارة"));
                Qafl::Settings::setHomeNameAsked(true);
                kpxcApp->applyTheme();

                auto& window = createWindow();
                const auto hideWindow = qScopeGuard([&] { window.hide(); });
                window.findChild<QAction*>("actionAllowScreenCapture")->setChecked(true);
                window.resize(1280, 800);
                Entry* selected = nullptr;
                auto db = makeDemoVault(QStringLiteral("الخزنة الشخصية"), selected, true);
                populateHomeTimestamps(db);
                auto* dbWidget = addOpenVault(window, db);
                window.show();
                dbWidget->findChild<QToolButton*>("qaflHome")->click();
                QCoreApplication::processEvents();
                QTest::qWait(20);
                saveCompositeShot(window, nullptr, dir.filePath("home-ar.png"));
            }
        }

        // 5. Keyboard shortcuts overlay screenshots: shortcuts-light.png, shortcuts-dark.png, shortcuts-ar.png
        {
            const QStringList variants{QStringLiteral("light"), QStringLiteral("dark"), QStringLiteral("ar")};
            for (const auto& variant : variants) {
                const bool arabic = variant == QStringLiteral("ar");
                std::unique_ptr<QTranslator> pendingAr;
                if (arabic) {
                    pendingAr = installPendingKeysArabic();
                }
                const auto translators = installTestLanguage(arabic ? "ar" : "en");
                config()->set(Config::GUI_ApplicationTheme, arabic ? "light" : variant);
                Qafl::Settings::setNeutrals(Qafl::Settings::Neutrals::Warm);
                kpxcApp->applyTheme();

                auto& window = createWindow();
                const auto hideWindow = qScopeGuard([&] { window.hide(); });
                window.findChild<QAction*>("actionAllowScreenCapture")->setChecked(true);
                window.resize(1280, 800);
                Entry* selected = nullptr;
                auto db = makeDemoVault(arabic ? QStringLiteral("الخزنة الشخصية") : QStringLiteral("Personal"),
                                        selected,
                                        arabic);
                selected->setTotp(Totp::createSettings(QStringLiteral("JBSWY3DPEHPK3PXP")));
                auto* dbWidget = addOpenVault(window, db);
                window.show();
                window.activateWindow();
                if (!window.isActiveWindow()) {
                    QApplication::setActiveWindow(&window);
                }
                showPreview(dbWidget, selected);
                dbWidget->findChild<QToolButton*>("qaflAllItems")->click();
                QCoreApplication::processEvents();
                dbWidget->entryView()->setCurrentEntry(selected);
                QCoreApplication::processEvents();

                auto* shortcutsAction = window.findChild<QAction*>("actionKeyboardShortcuts");
                auto* overlay = window.findChild<QWidget*>("qaflShortcutsOverlay");
                QVERIFY(shortcutsAction && overlay);
                shortcutsAction->trigger();
                QCoreApplication::processEvents();
                QVERIFY(overlay->isVisible());
                QCOMPARE(overlay->windowOpacity(), 1.0);
                saveCompositeShot(window, overlay, dir.filePath(QStringLiteral("shortcuts-%1.png").arg(variant)));
                QTest::keyClick(overlay->findChild<QLineEdit*>("qaflShortcutsSearch"), Qt::Key_Escape);
                QCoreApplication::processEvents();
            }
        }
    }

private:
    Q_INVOKABLE void ignoreClassicUrl(const QUrl&)
    {
    }

    static std::unique_ptr<QTranslator> installPendingKeysArabic()
    {
        class PendingKeysTranslator final : public QTranslator
        {
        public:
            explicit PendingKeysTranslator(const QString& path)
            {
                QFile file(path);
                if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
                    return;
                }
                while (!file.atEnd()) {
                    const QString line = QString::fromUtf8(file.readLine()).trimmed();
                    if (line == QLatin1String("DESIGN NOTES")) {
                        break;
                    }
                    const auto parts = line.split(QLatin1Char('\t'));
                    if (parts.size() == 3) {
                        m_entries.insert(parts.at(0) + QLatin1Char('\x1f') + parts.at(1), parts.at(2));
                    }
                }
            }

            bool isEmpty() const override
            {
                return m_entries.isEmpty();
            }

            QString translate(const char* context, const char* sourceText, const char*, int) const override
            {
                if (!context || !sourceText) {
                    return {};
                }
                return m_entries.value(QString::fromUtf8(context) + QLatin1Char('\x1f') + QString::fromUtf8(sourceText));
            }

        private:
            QHash<QString, QString> m_entries;
        };

        auto translator = std::make_unique<PendingKeysTranslator>(
            QFINDTESTDATA("../../docs/design/pending-ar-keys.txt"));
        if (!translator->isEmpty()) {
            QCoreApplication::installTranslator(translator.get());
        }
        return translator;
    }
    MainWindow& createWindow()
    {
        m_windows.push_back(std::make_unique<MainWindow>());
        return *m_windows.back();
    }

    QTemporaryDir m_configDir;
    std::vector<std::unique_ptr<MainWindow>> m_windows;
};

int main(int argc, char* argv[])
{
    Application app(argc, argv);
    Qafl::Test::applyScreenshotFont();
    TestQaflShell test;
    QTEST_SET_MAIN_SOURCE_PATH
    return QTest::qExec(&test, argc, argv);
}

#include "TestQaflShell.moc"
