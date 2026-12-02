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
#include "core/Config.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/Group.h"
#include "core/InactivityTimer.h"
#include "core/Metadata.h"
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
#include "gui/styles/qafl/QaflLanguage.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflSettings.h"
#include "gui/styles/qafl/QaflShell.h"
#include "gui/styles/qafl/QaflType.h"
#include "keys/CompositeKey.h"
#include "keys/PasswordKey.h"

#include <QAction>
#include <QClipboard>
#include <QDialogButtonBox>
#include <QDir>
#include <QHash>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QPainter>
#include <QPushButton>
#include <QScopeGuard>
#include <QSet>
#include <QSettings>
#include <QSignalSpy>
#include <QSplitter>
#include <QTabBar>
#include <QTemporaryDir>
#include <QTest>
#include <QMessageBox>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QTranslator>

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

    void saveCompositeShot(MainWindow& window, QMenu* popup, const QString& path, const QPoint& overrideOffset = {-1, -1})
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
        config()->set(Config::Security_LockDatabaseIdle, true);
        config()->set(Config::Security_LockDatabaseIdleSeconds, 900);
        config()->remove(Config::GUI_HideMenubar);
        config()->sync();
        QSettings ini(config()->getFileName(), QSettings::IniFormat);
        ini.remove(QStringLiteral("GUI/HideMenubar"));
        ini.sync();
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

        const auto cleanWidgets = visibleToolbarWidgets(toolbar);
        QCOMPARE(cleanWidgets.size(), 6);
        QCOMPARE(cleanWidgets.at(0)->objectName(), QString("qaflVaultSwitcher"));
        QCOMPARE(cleanWidgets.at(1)->objectName(), QString("SearchWidget"));
        QCOMPARE(cleanWidgets.at(2)->objectName(), QString("qaflNewItem"));
        QCOMPARE(cleanWidgets.at(3)->objectName(), QString("qaflLockCountdown"));
        QCOMPARE(cleanWidgets.at(4)->objectName(), QString("qaflLock"));
        QCOMPARE(cleanWidgets.at(5)->objectName(), QString("qaflMore"));

        auto* switcher = qaflWindow.findChild<QToolButton*>("qaflVaultSwitcher");
        auto* searchField = qaflWindow.findChild<QWidget*>("qaflSearchField");
        auto* searchEdit = qaflWindow.findChild<QLineEdit*>("searchEdit");
        auto* chip = qaflWindow.findChild<QToolButton*>("qaflCommandChip");
        auto* add = qaflWindow.findChild<QToolButton*>("qaflNewItem");
        auto* save = qaflWindow.findChild<QToolButton*>("qaflSave");
        QVERIFY(switcher && searchField && searchEdit && chip && add && save);

        QCOMPARE(switcher->width(), 220);
        QCOMPARE(switcher->height(), 36);
        QCOMPARE(searchField->maximumWidth(), 480);
        QCOMPARE(searchEdit->placeholderText(), QString("Search or type a command"));
        QCOMPARE(add->height(), 36);
        QVERIFY(add->property("qaflSoftButton").toBool());
        QVERIFY(!add->property("qaflPrimaryButton").toBool());
        QVERIFY(add->property("qaflDialogAction").toString() != QStringLiteral("primary"));
        QCOMPARE(save->height(), 36);
        QVERIFY(save->property("qaflSoftButton").toBool());
        QVERIFY(!save->isVisible());

        // Clicking Ctrl K chip opens the existing command palette.
        chip->click();
        QCoreApplication::processEvents();
        auto* palette = qaflWindow.findChild<QWidget*>("qaflCommandPalette");
        QVERIFY(palette && palette->isVisible());
        QTest::keyClick(palette, Qt::Key_Escape);
        QCoreApplication::processEvents();
        QVERIFY(!palette->isVisible());

        // Ctrl+F still focuses search.
        QTest::keyClick(&qaflWindow, Qt::Key_F, Qt::ControlModifier);
        QCoreApplication::processEvents();
        QVERIFY(searchEdit->hasFocus());

        // Unsaved changes reveal the Save button in position 4 (before Countdown, Lock and More).
        db->markAsModified();
        QTRY_COMPARE(visibleToolbarWidgets(toolbar).size(), 7);
        const auto dirtyWidgets = visibleToolbarWidgets(toolbar);
        QCOMPARE(dirtyWidgets.at(0)->objectName(), QString("qaflVaultSwitcher"));
        QCOMPARE(dirtyWidgets.at(1)->objectName(), QString("SearchWidget"));
        QCOMPARE(dirtyWidgets.at(2)->objectName(), QString("qaflNewItem"));
        QCOMPARE(dirtyWidgets.at(3)->objectName(), QString("qaflSave"));
        QCOMPARE(dirtyWidgets.at(4)->objectName(), QString("qaflLockCountdown"));
        QCOMPARE(dirtyWidgets.at(5)->objectName(), QString("qaflLock"));
        QCOMPARE(dirtyWidgets.at(6)->objectName(), QString("qaflMore"));

        db->markAsClean();
        QTRY_COMPARE(visibleToolbarWidgets(toolbar).size(), 6);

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

        // Order: Database, Entries, Groups, Tools, View, Help, separator, Settings.
        const auto topActions = moreMenu->actions();
        QCOMPARE(topActions.size(), 8);
        const char* expectedMenus[] = {"menuFile", "menuEntries", "menuGroups", "menuTools", "menuView", "menuHelp"};
        for (int i = 0; i < 6; ++i) {
            auto* sub = topActions.at(i)->menu();
            QVERIFY2(sub, expectedMenus[i]);
            QCOMPARE(sub->objectName(), QLatin1String(expectedMenus[i]));
            QVERIFY2(!sub->icon().isNull(), expectedMenus[i]);
        }
        QVERIFY(topActions.at(6)->isSeparator());
        QCOMPARE(topActions.at(7)->objectName(), QString("actionSettings"));

        // Walk both trees and verify every menubar action is reachable from More.
        QSet<const QAction*> menubarActions;
        for (const QAction* top : window.menuBar()->actions()) {
            collectActions(top->menu(), menubarActions);
        }
        QSet<const QAction*> moreActions;
        collectActions(moreMenu, moreActions);

        QVERIFY(!menubarActions.isEmpty());
        for (const QAction* action : menubarActions) {
            QVERIFY2(moreActions.contains(action), qPrintable(action->objectName() + " / " + action->text()));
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
        auto* saveButton = window.findChild<QToolButton*>("qaflSave");
        auto* lockButton = window.findChild<QToolButton*>("qaflLock");
        auto* moreMenu = window.findChild<QMenu*>("qaflMoreMenu");
        auto* copyPassword = window.findChild<QAction*>("actionEntryCopyPassword");
        auto* editEntry = window.findChild<QAction*>("actionEntryEdit");
        auto* deleteEntry = window.findChild<QAction*>("actionEntryDelete");
        QVERIFY(toolbar && newItemButton && saveButton && lockButton && moreMenu && copyPassword && editEntry && deleteEntry);
        QVERIFY(!toolbar->actions().contains(copyPassword));
        QVERIFY(!toolbar->actions().contains(editEntry));
        QVERIFY(!toolbar->actions().contains(deleteEntry));
        QVERIFY(!saveButton->isVisible());

        // 1. Create an entry via the "+ New item" button.
        const int beforeCount = db->rootGroup()->entries().size();
        newItemButton->click();
        QCoreApplication::processEvents();
        QCOMPARE(dbWidget->currentMode(), DatabaseWidget::Mode::EditEntryMode);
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
        QCOMPARE(dbWidget->currentMode(), DatabaseWidget::Mode::EditEntryMode);
        titleEdit->setText(QStringLiteral("Shell Edited Item"));
        buttonBox->button(QDialogButtonBox::Ok)->click();
        QCoreApplication::processEvents();
        QCOMPARE(dbWidget->currentMode(), DatabaseWidget::Mode::ViewMode);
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

        // 4. Delete the entry via the More menu (Entries > Delete).
        QMenu* entriesSubmenu = nullptr;
        for (QAction* act : moreMenu->actions()) {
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

        // 5. Save via the Save button after changes.
        QTRY_VERIFY(saveButton->isVisible());
        QVERIFY(db->isModified());
        saveButton->click();
        QTRY_VERIFY(!db->isModified());
        QTRY_VERIFY(!saveButton->isVisible());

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

        auto* all = dbWidget->findChild<QToolButton*>("qaflAllItems");
        auto* favorites = dbWidget->findChild<QToolButton*>("qaflFavorites");
        auto* safety = dbWidget->findChild<QToolButton*>("qaflSafetyCheck");
        auto* foldersHeader = dbWidget->findChild<QLabel*>("qaflFoldersHeader");
        auto* recycle = dbWidget->findChild<QToolButton*>("qaflRecycleBin");
        auto* tagsHeader = dbWidget->findChild<QAbstractButton*>("qaflTagsHeader");
        auto* tagView = dbWidget->findChild<TagView*>("tagView");
        QVERIFY(all && favorites && safety && foldersHeader && recycle && tagsHeader && tagView);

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
        for (const auto* name : {"qaflVaultSwitcher", "qaflCommandChip", "qaflNewItem", "qaflSave", "qaflLock", "qaflMore"}) {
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
            auto* all = dbWidget->findChild<QToolButton*>("qaflAllItems");
            auto* entryView = dbWidget->entryView();
            auto* preview = dbWidget->findChild<QWidget*>("previewWidget");
            QVERIFY(searchEdit && all && entryView && preview);

            searchEdit->setFocus();
            QCoreApplication::processEvents();
            QVERIFY(searchEdit->hasFocus());

            QTest::keyClick(searchEdit, Qt::Key_Tab);
            QCoreApplication::processEvents();
            QCOMPARE(QApplication::focusWidget(), static_cast<QWidget*>(all));

            bool sawList = false;
            bool sawDetails = false;
            bool wrappedToSearch = false;
            for (int step = 0; step < 20; ++step) {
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
        auto* more = window.findChild<QToolButton*>("qaflMore");
        auto* searchEdit = window.findChild<QLineEdit*>("searchEdit");
        auto* chip = window.findChild<QToolButton*>("qaflCommandChip");
        auto* safety = dbWidget->findChild<QToolButton*>("qaflSafetyCheck");
        auto* tagsHeader = dbWidget->findChild<QAbstractButton*>("qaflTagsHeader");
        QVERIFY(switcher && more && searchEdit && chip && safety && tagsHeader);

        QCOMPARE(searchEdit->placeholderText(), QStringLiteral("ابحث أو اكتب أمرًا"));
        QCOMPARE(safety->text(), QStringLiteral("فحص الأمان"));
        QCOMPARE(tagsHeader->text(), QStringLiteral("الوسوم وعمليات البحث"));
        QCOMPARE(chip->layoutDirection(), Qt::LeftToRight);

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
        dbWidget->entryView()->setCurrentEntry(selected);
        QCoreApplication::processEvents();

        auto* autoTypeAction = window.findChild<QAction*>("actionEntryAutoType");
        auto* fillButton = dbWidget->findChild<QPushButton*>("qaflFillButton");
        auto* favoriteButton = dbWidget->findChild<QToolButton*>("qaflFavoriteButton");
        auto* closeButton = dbWidget->findChild<QToolButton*>("entryCloseButton");
        auto* newItemButton = window.findChild<QToolButton*>("qaflNewItem");
        QVERIFY(autoTypeAction && fillButton && favoriteButton && closeButton && newItemButton);

        // Style and placement: primary button in details header before star and close.
        QVERIFY(autoTypeAction->isEnabled());
        QVERIFY(fillButton->isVisible());
        QVERIFY(fillButton->isEnabled());
        QCOMPARE(fillButton->height(), 32);
        QCOMPARE(fillButton->iconSize(), QSize(16, 16));
        QVERIFY(!fillButton->icon().isNull());
        QVERIFY(fillButton->font().weight() >= QFont::DemiBold);
        QCOMPARE(fillButton->text(), QStringLiteral("Fill"));
        QCOMPARE(fillButton->accessibleName(), QStringLiteral("Fill"));
        QCOMPARE(fillButton->toolTip(), QStringLiteral("Fill into the previous window (Ctrl+Shift+V)"));
        QVERIFY(fillButton->property("qaflPrimaryButton").toBool());
        QVERIFY(!fillButton->property("qaflSoftButton").toBool());

        const int fillX = fillButton->mapTo(&window, QPoint(0, 0)).x();
        const int starX = favoriteButton->mapTo(&window, QPoint(0, 0)).x();
        const int closeX = closeButton->mapTo(&window, QPoint(0, 0)).x();
        QVERIFY(fillX < starX);
        QVERIFY(starX < closeX);

        // "+ New item" stays soft (tinted), not primary.
        QVERIFY(newItemButton->property("qaflSoftButton").toBool());
        QVERIFY(!newItemButton->property("qaflPrimaryButton").toBool());
        QVERIFY(newItemButton->property("qaflDialogAction").toString() != QStringLiteral("primary"));
        const QImage fillImg = fillButton->grab().toImage();
        const QImage newItemImg = newItemButton->grab().toImage();
        const auto tokens = Qafl::current();
        QCOMPARE(fillImg.pixelColor(4, fillImg.height() / 2), QColor(tokens.accent));
        QCOMPARE(newItemImg.pixelColor(4, newItemImg.height() / 2), QColor(tokens.accentSubtle));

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
        }

        // Classic theme has no Fill button.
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

        // Hidden when auto-lock is off.
        config()->set(Config::Security_LockDatabaseIdle, false);
        config()->set(Config::Security_LockDatabaseIdleSeconds, 240);

        auto& window = createWindow();
        const auto hideWindow = qScopeGuard([&] { window.hide(); });
        window.resize(1280, 800);
        Entry* selected = nullptr;
        auto db = makeDemoVault("Personal", selected);
        QVERIFY(db->saveAs(m_configDir.filePath("countdown-vault.kdbx")));
        auto* dbWidget = addOpenVault(window, db);
        window.show();
        QCoreApplication::processEvents();

        auto* countdown = window.findChild<QLabel*>("qaflLockCountdown");
        auto* lockButton = window.findChild<QToolButton*>("qaflLock");
        auto* inactivity = window.findChild<InactivityTimer*>(QString(), Qt::FindDirectChildrenOnly);
        QVERIFY(countdown && lockButton && inactivity);
        QTimer* inactivityTimer = nullptr;
        for (auto* timer : inactivity->findChildren<QTimer*>(QString(), Qt::FindDirectChildrenOnly)) {
            if (!timer->isSingleShot()) {
                inactivityTimer = timer;
                break;
            }
        }
        QVERIFY(inactivityTimer);
        QVERIFY(!inactivityTimer->isActive());
        QVERIFY(!countdown->isVisible());

        // Countdown refreshes while disabled never start or alter the inactivity timer.
        const int disabledInterval = inactivityTimer->interval();
        for (int i = 0; i < 20; ++i) {
            QEvent langEvent(QEvent::LanguageChange);
            QCoreApplication::sendEvent(countdown, &langEvent);
        }
        QVERIFY(!inactivityTimer->isActive());
        QCOMPARE(inactivityTimer->interval(), disabledInterval);

        // Enable auto-lock for 4 min -> visible next to lock button with caption + secondary style.
        config()->set(Config::Security_LockDatabaseIdle, true);
        config()->set(Config::Security_LockDatabaseIdleSeconds, 240);
        QVERIFY(QMetaObject::invokeMethod(&window, "applySettingsChanges", Qt::DirectConnection));
        QCoreApplication::processEvents();

        QVERIFY(inactivityTimer->isActive());
        QCOMPARE(inactivityTimer->interval(), 240000);
        QTRY_VERIFY(countdown->isVisible());
        QCOMPARE(countdown->text(), QStringLiteral("Locks in 4 min"));
        QVERIFY(countdown->property("qaflSecondary").toBool());
        QCOMPARE(countdown->font().pointSizeF(), Qafl::Type::caption().pointSizeF());
        const int countdownX = countdown->mapTo(&window, QPoint(0, 0)).x();
        const int lockX = lockButton->mapTo(&window, QPoint(0, 0)).x();
        QVERIFY(countdownX < lockX);

        // Many refreshes never start, stop, reset, or alter the inactivity timer.
        const bool activeBefore = inactivityTimer->isActive();
        const int intervalBefore = inactivityTimer->interval();
        const int remainingBefore = inactivityTimer->remainingTime();
        QTest::qWait(30);
        for (int i = 0; i < 25; ++i) {
            QEvent langEvent(QEvent::LanguageChange);
            QCoreApplication::sendEvent(countdown, &langEvent);
        }
        QCOMPARE(inactivityTimer->isActive(), activeBefore);
        QCOMPARE(inactivityTimer->interval(), intervalBefore);
        QVERIFY(inactivityTimer->remainingTime() <= remainingBefore);

        // Under 1 minute text.
        config()->set(Config::Security_LockDatabaseIdleSeconds, 45);
        QVERIFY(QMetaObject::invokeMethod(&window, "applySettingsChanges", Qt::DirectConnection));
        QTRY_COMPARE(countdown->text(), QStringLiteral("Locks in under a minute"));

        // Arabic text live on the widget.
        config()->set(Config::Security_LockDatabaseIdleSeconds, 240);
        QVERIFY(QMetaObject::invokeMethod(&window, "applySettingsChanges", Qt::DirectConnection));
        QTRY_COMPARE(countdown->text(), QStringLiteral("Locks in 4 min"));
        {
            const auto translators = installTestLanguage("ar");
            QTRY_COMPARE(countdown->text(), QStringLiteral("يُقفل خلال 4 دقائق"));
        }

        // Hidden when vault is locked.
        lockButton->click();
        QTRY_VERIFY(dbWidget->isLocked());
        QTRY_VERIFY(!countdown->isVisible());

        // Classic theme has no countdown label.
        config()->set(Config::GUI_ApplicationTheme, "classic");
        kpxcApp->applyTheme();
        auto& classicWindow = createWindow();
        const auto hideClassic = qScopeGuard([&] { classicWindow.hide(); });
        QVERIFY(!classicWindow.findChild<QWidget*>("qaflLockCountdown"));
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
            auto* countdown = window.findChild<QLabel*>("qaflLockCountdown");
            QVERIFY(fill && fill->isVisible());
            QVERIFY(countdown && countdown->isVisible());
            QCOMPARE(countdown->text(), QStringLiteral("Locks in 4 min"));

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

            // 6. Unsaved state with Save button (light)
            auto* saveButton = window.findChild<QToolButton*>("qaflSave");
            QVERIFY(saveButton);
            db->markAsModified();
            QTRY_VERIFY(saveButton->isVisible());
            saveCompositeShot(window, nullptr, dir.filePath("unsaved-save-button-light.png"));
            db->markAsClean();
            QTRY_VERIFY(!saveButton->isVisible());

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
            auto* countdown = window.findChild<QLabel*>("qaflLockCountdown");
            QVERIFY(fill && fill->isVisible());
            QVERIFY(countdown && countdown->isVisible());
            QCOMPARE(countdown->text(), QStringLiteral("Locks in 4 min"));

            saveCompositeShot(window, nullptr, dir.filePath("main-night-dark.png"));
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
            auto* countdown = window.findChild<QLabel*>("qaflLockCountdown");
            QVERIFY(fill && fill->isVisible());
            QVERIFY(countdown && countdown->isVisible());
            QCOMPARE(countdown->text(), QStringLiteral("يُقفل خلال 4 دقائق"));

            saveCompositeShot(window, nullptr, dir.filePath("main-arabic-warm-light.png"));
        }
    }

private:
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
