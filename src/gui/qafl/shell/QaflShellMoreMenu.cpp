/*
 * Copyright (C) 2026 Qafl contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */


#include "gui/qafl/shell/QaflShell.h"
#include "gui/qafl/shell/QaflShell_p.h"
#include "config-keepassx.h"
#ifdef KPXC_FEATURE_BROWSER
#include "gui/qafl/settings/QaflBrowserHub.h"
#include "gui/qafl/entry/QaflEnrollTotp.h"
#endif
#include "gui/qafl/entry/QaflQrScanner.h"
#ifdef KPXC_FEATURE_NETWORK
#include "gui/qafl/vault/QaflOpenFromCloud.h"
#include "cloud/CloudSyncManager.h"
#endif
#include "gui/qafl/home/QaflHome.h"
#include "gui/styles/qafl/QaflMenus.h"
#include "gui/qafl/shell/QaflShortcuts.h"

#include "gui/styles/qafl/QaflCards.h"
#include "gui/qafl/shell/QaflCockpit.h"
#include "gui/qafl/shell/QaflCommandPalette.h"
#include "gui/qafl/entry/QaflEmergencySheet.h"
#include "gui/styles/qafl/QaflIcons.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/qafl/shell/QaflLayout.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflMotion.h"
#include "gui/qafl/home/QaflNewItem.h"
#include "gui/qafl/entry/QaflEdit.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/qafl/entry/QaflSiteLogos.h"
#include "gui/qafl/settings/QaflSettingsPages.h"
#include "gui/qafl/safety/QaflWatchtower.h"
#include "gui/styles/qafl/QaflType.h"
#include "core/Config.h"
#include "core/Database.h"
#include "core/Entry.h"
#include "core/InactivityTimer.h"
#include "core/Metadata.h"
#include "core/Tools.h"
#include "gui/ApplicationSettingsWidget.h"
#include "gui/Clipboard.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/EntryPreviewWidget.h"
#include "gui/Icons.h"
#include "gui/MainWindow.h"
#include "gui/SearchWidget.h"
#include "gui/entry/EntryView.h"
#include "gui/group/GroupModel.h"
#include "gui/group/GroupView.h"
#include "gui/tag/TagView.h"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QButtonGroup>
#include <QCoreApplication>
#include <QCursor>
#include <QDir>
#include <QEasingCurve>
#include <QElapsedTimer>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QFocusEvent>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QIconEngine>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QPainter>
#include <QPainterPath>
#include <QPersistentModelIndex>
#include <QPixmapCache>
#include <QPushButton>
#include <QPointer>
#include <QScopedValueRollback>
#include <QSet>
#include <QSettings>
#include <QShortcut>
#include <QSplitter>
#include <QStackedWidget>
#include <QStatusBar>
#include <QStyleOption>
#include <QStyledItemDelegate>
#include <QTabBar>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QWidgetAction>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <chrono>
#include <functional>
#include <numeric>

namespace Qafl::Shell
{
    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::Shell)
        };
    }
} // namespace Qafl::Shell

namespace Qafl::Shell
{
    namespace detail
    {
        namespace
        {
        class MoreMenuSync final : public QObject
        {
        public:
            MoreMenuSync(QMenu* menu, std::function<void()> refreshText, std::function<void()> refreshIcons)
                : QObject(menu)
                , m_refreshText(std::move(refreshText))
                , m_refreshIcons(std::move(refreshIcons))
            {
                menu->installEventFilter(this);
                installThemeRefresh(menu, [this] { m_refreshIcons(); });
            }

        protected:
            bool eventFilter(QObject*, QEvent* event) override
            {
                if (event->type() == QEvent::LanguageChange) {
                    m_refreshText();
                } else if (event->type() == QEvent::StyleChange || event->type() == QEvent::ThemeChange) {
                    m_refreshIcons();
                }
                return false;
            }

        private:
            std::function<void()> m_refreshText;
            std::function<void()> m_refreshIcons;
        };
        }

        void installMore(MainWindow* window, DatabaseTabWidget* tabs, QToolButton* button)
        {
            auto* menu = new QMenu(button);
            menu->setObjectName(QStringLiteral("qaflMoreMenu"));
            button->setMenu(menu);
            button->setPopupMode(QToolButton::InstantPopup);

            const auto findMenu = [window](const char* name) {
                return window->findChild<QMenu*>(QLatin1String(name));
            };
            const auto addIfPresent = [](QMenu* target, QAction* action) {
                if (action) {
                    target->addAction(action);
                }
            };
            const auto addMenuIfPresent = [](QMenu* target, QMenu* submenu, const char* iconName) {
                if (submenu) {
                    if (iconName) {
                        submenu->setIcon(icons()->icon(QLatin1String(iconName)));
                    }
                    target->addMenu(submenu);
                }
            };

            QSet<const QAction*> placed;
            const auto recordAction = [&placed](QAction* action) {
                if (action) {
                    placed.insert(action);
                }
                return action;
            };
            const auto recordMenu = [&placed](QMenu* submenu) {
                if (submenu) {
                    placed.insert(submenu->menuAction());
                }
                return submenu;
            };

            // Theme submenu at top of App Menu.
            menu->addMenu(createThemeSubmenu(menu));
            menu->addSection(Text::tr("Items"));

            // Group 1 (Items): New item ▸, Password generator, Import ▸, Export ▸
            auto* newItemMenu = new QMenu(Text::tr("New item"), menu);
            newItemMenu->setObjectName(QStringLiteral("qaflMoreNewItemMenu"));
            newItemMenu->setIcon(icons()->icon(QStringLiteral("entry-new")));
            addIfPresent(newItemMenu, recordAction(command(window, "actionEntryNew")));
            addIfPresent(newItemMenu, recordAction(command(window, "actionGroupNew")));
            menu->addMenu(newItemMenu);
            addIfPresent(menu, recordAction(command(window, "actionPasswordGenerator")));
            auto* importMenu = new QMenu(Text::tr("Import"), menu);
            importMenu->setObjectName(QStringLiteral("qaflMoreImportMenu"));
            importMenu->setIcon(icons()->icon(QStringLiteral("document-import")));
            addIfPresent(importMenu, recordAction(command(window, "actionImport")));
            addIfPresent(importMenu, recordAction(command(window, "actionImportPasskey")));
            menu->addMenu(importMenu);
            auto* exportMenu = recordMenu(findMenu("menuExport"));
            addMenuIfPresent(menu, exportMenu, "document-export");

            menu->addSection(Text::tr("Vault"));

            // Group 2 (Vault): New/Open vault, Back up now, Restore backup as copy, Vault settings, Settings
            addIfPresent(menu, recordAction(command(window, "actionDatabaseNew")));
            addIfPresent(menu, recordAction(command(window, "actionDatabaseOpen")));
#ifdef KPXC_FEATURE_NETWORK
            auto* openFromCloud = menu->addAction(IconTheme::outlineIcon(QStringLiteral("cloud")),
                                                  Text::tr("Open from cloud…"));
            openFromCloud->setObjectName(QStringLiteral("qaflOpenFromCloud"));
            QObject::connect(openFromCloud, &QAction::triggered, window, [window] {
                const QString path = Qafl::OpenFromCloud::promptAndDownloadVault(window);
                if (!path.isEmpty()) {
                    showDatabasesPage(window);
                    window->openDatabase(path);
                }
            });
#endif
            addIfPresent(menu, recordAction(command(window, "actionDatabaseSaveBackup")));
            auto* restoreBackupCopy = menu->addAction(icons()->icon(QStringLiteral("entry-restore")),
                                                      Text::tr("Restore a backup as a copy…"));
            restoreBackupCopy->setObjectName(QStringLiteral("qaflRestoreBackupAsCopy"));
            QObject::connect(restoreBackupCopy, &QAction::triggered, window, [window, tabs] {
                QString startDir;
                if (const auto* cur = tabs->currentDatabaseWidget(); cur && cur->database()) {
                    startDir = QFileInfo(cur->database()->filePath()).absolutePath();
                }
                const QString picked = QFileDialog::getOpenFileName(
                    window,
                    Text::tr("Restore a backup as a copy"),
                    startDir,
                    Text::tr("KeePassXC Databases (*.kdbx *.old.kdbx);;All Files (*)"));
                if (!picked.isEmpty()) {
                    tabs->addDatabaseTab(picked);
                }
            });
            addIfPresent(menu, recordAction(command(window, "actionDatabaseSettings")));
            addIfPresent(menu, recordAction(command(window, "actionSettings")));

            menu->addSection(Text::tr("Help"));

            // Group 3 (Help): Keyboard shortcuts, Help & guides
            addIfPresent(menu, recordAction(command(window, "actionKeyboardShortcuts")));
            auto* helpGuide = recordAction(command(window, "actionQaflHelp"));
            if (!helpGuide) {
                helpGuide = recordAction(command(window, "actionUserGuide"));
            }
            addIfPresent(menu, helpGuide);

            menu->addSeparator();

            // Group 4: Power tools ▸ (Everything KeePassXC can do)
            auto* overflowMenu = new QMenu(Text::tr("Power tools"), menu);
            overflowMenu->setObjectName(QStringLiteral("qaflMoreOverflowMenu"));
            overflowMenu->setIcon(icons()->icon(QStringLiteral("hammer-wrench")));
            overflowMenu->setToolTip(Text::tr("Everything KeePassXC can do"));

            addIfPresent(overflowMenu, recordAction(command(window, "actionShowGroupPanel")));
            auto* focusMode = recordAction(command(window, "qaflFocusMode"));
            addIfPresent(overflowMenu, focusMode);
            addIfPresent(overflowMenu, recordAction(command(window, "actionAllowScreenCapture")));
            overflowMenu->addSeparator();

            auto* vaultMenu = new QMenu(Text::tr("Vault"), overflowMenu);
            vaultMenu->setObjectName(QStringLiteral("qaflMoreVaultMenu"));
            vaultMenu->setIcon(icons()->icon(QStringLiteral("database-settings")));
            auto* recentMenu = recordMenu(findMenu("menuRecentDatabases"));
            addMenuIfPresent(vaultMenu, recentMenu, "document-open-recent");
            vaultMenu->addSeparator();
            addIfPresent(vaultMenu, recordAction(command(window, "actionDatabaseSave")));
            addIfPresent(vaultMenu, recordAction(command(window, "actionDatabaseSaveAs")));
            vaultMenu->addSeparator();
            addIfPresent(vaultMenu, recordAction(command(window, "actionDatabaseMerge")));
            auto* remoteSyncMenu = recordMenu(findMenu("menuRemoteSync"));
            addMenuIfPresent(vaultMenu, remoteSyncMenu, "remote-sync");
            vaultMenu->addSeparator();
            addIfPresent(vaultMenu, recordAction(command(window, "actionDatabaseSecurity")));
            addIfPresent(vaultMenu, recordAction(command(window, "actionReports")));
            addIfPresent(vaultMenu, recordAction(command(window, "actionEmergencySheet")));
#ifdef KPXC_FEATURE_NETWORK
            auto* getLogos = vaultMenu->addAction(icons()->icon(QStringLiteral("favicon-download")),
                                                  SiteLogos::backfillTitle());
            getLogos->setObjectName(QStringLiteral("qaflBackfillSiteLogos"));
            QObject::connect(vaultMenu, &QMenu::aboutToShow, getLogos, [tabs, getLogos] {
                getLogos->setText(SiteLogos::backfillTitle());
                getLogos->setEnabled(SiteLogos::canFetchForVault(tabs->currentDatabaseWidget()));
            });
            QObject::connect(getLogos, &QAction::triggered, tabs, [tabs] {
                SiteLogos::backfillVault(tabs->currentDatabaseWidget());
            });
#endif
            overflowMenu->addMenu(vaultMenu);

            addIfPresent(overflowMenu, recordAction(command(window, "actionPasskeys")));

            QMenu* sshMenu = nullptr;
            QList<QAction*> sshActions;
            for (const char* name : {"actionEntryAddToAgent", "actionEntryRemoveFromAgent", "actionClearSSHAgent"}) {
                if (auto* action = recordAction(command(window, name))) {
                    sshActions.append(action);
                }
            }
            if (!sshActions.isEmpty()) {
                sshMenu = new QMenu(Text::tr("SSH agent"), overflowMenu);
                sshMenu->setObjectName(QStringLiteral("qaflMoreSshAgentMenu"));
                sshMenu->setIcon(icons()->icon(QStringLiteral("utilities-terminal")));
                for (auto* action : sshActions) {
                    sshMenu->addAction(action);
                }
                overflowMenu->addMenu(sshMenu);
                const auto syncSshVisibility = [sshMenu, sshActions] {
                    const bool anyVisible = std::any_of(sshActions.cbegin(), sshActions.cend(), [](const QAction* a) {
                        return a && a->isVisible();
                    });
                    sshMenu->menuAction()->setVisible(anyVisible);
                };
                for (auto* action : sshActions) {
                    QObject::connect(action, &QAction::changed, sshMenu, syncSshVisibility);
                }
                syncSshVisibility();
            }

            overflowMenu->addSeparator();
            auto* viewMenu = recordMenu(findMenu("menuView"));
            auto* entriesMenu = recordMenu(findMenu("menuEntries"));
            auto* groupsMenu = recordMenu(findMenu("menuGroups"));
            addMenuIfPresent(overflowMenu, viewMenu, "list");
            addMenuIfPresent(overflowMenu, entriesMenu, "entry-edit");
            addMenuIfPresent(overflowMenu, groupsMenu, "group-edit");
            auto* helpMenu = recordMenu(findMenu("menuHelp"));
            addMenuIfPresent(overflowMenu, helpMenu, "system-help");

            // Safety check is available in Help and the sidebar.
            recordAction(command(window, "actionWatchtower"));
            // Record the top-level actions before collecting unplaced Vault commands.
            auto* lockCurrent = recordAction(command(window, "actionLockDatabase"));
            auto* lockAll = recordAction(command(window, "actionLockAllDatabases"));
            auto* closeVault = recordAction(command(window, "actionDatabaseClose"));
            auto* quit = recordAction(command(window, "actionQuit"));

            if (auto* menuFile = findMenu("menuFile")) {
                for (auto* action : menuFile->actions()) {
                    if (!action->isSeparator() && !placed.contains(action)) {
                        vaultMenu->addAction(action);
                        placed.insert(action);
                    }
                }
            }
            QMenu* toolsMenu = nullptr;
            if (auto* upstreamTools = findMenu("menuTools")) {
                for (auto* action : upstreamTools->actions()) {
                    if (!action->isSeparator() && !placed.contains(action)) {
                        if (!toolsMenu) {
                            toolsMenu = new QMenu(Text::tr("Tools"), overflowMenu);
                            toolsMenu->setObjectName(QStringLiteral("qaflMoreToolsMenu"));
                            toolsMenu->setIcon(icons()->icon(QStringLiteral("hammer-wrench")));
                            overflowMenu->addMenu(toolsMenu);
                        }
                        toolsMenu->addAction(action);
                        placed.insert(action);
                    }
                }
            }

            menu->addMenu(overflowMenu);

            menu->addSeparator();

            addIfPresent(menu, lockCurrent);
            addIfPresent(menu, lockAll);
            addIfPresent(menu, closeVault);
            if (quit) {
                quit->setText(QCoreApplication::translate("MainWindow", "Quit Qafl"));
            }
            addIfPresent(menu, quit);

            new MoreMenuSync(
                menu,
                [newItemMenu = QPointer<QMenu>(newItemMenu), importMenu = QPointer<QMenu>(importMenu), overflowMenu = QPointer<QMenu>(overflowMenu), vaultMenu = QPointer<QMenu>(vaultMenu), sshMenu = QPointer<QMenu>(sshMenu), toolsMenu = QPointer<QMenu>(toolsMenu), focusMode = QPointer<QAction>(focusMode), quit = QPointer<QAction>(quit)
#ifdef KPXC_FEATURE_NETWORK
                 , openFromCloud = QPointer<QAction>(openFromCloud)
#endif
                ] {
                    if (newItemMenu) {
                        newItemMenu->setTitle(Text::tr("New item"));
                    }
                    if (importMenu) {
                        importMenu->setTitle(Text::tr("Import"));
                    }
                    if (overflowMenu) {
                        overflowMenu->setTitle(Text::tr("Power tools"));
                    }
                    if (vaultMenu) {
                        vaultMenu->setTitle(Text::tr("Vault"));
                    }
                    if (sshMenu) {
                        sshMenu->setTitle(Text::tr("SSH agent"));
                    }
                    if (toolsMenu) {
                        toolsMenu->setTitle(Text::tr("Tools"));
                    }
                    if (focusMode) {
                        focusMode->setText(Text::tr("Focus mode"));
                    }
                    if (quit) {
                        quit->setText(QCoreApplication::translate("MainWindow", "Quit Qafl"));
                    }
#ifdef KPXC_FEATURE_NETWORK
                    if (openFromCloud) {
                        openFromCloud->setText(Text::tr("Open from cloud…"));
                    }
#endif
                },
                [newItemMenu = QPointer<QMenu>(newItemMenu), importMenu = QPointer<QMenu>(importMenu), exportMenu = QPointer<QMenu>(exportMenu), helpMenu = QPointer<QMenu>(helpMenu), overflowMenu = QPointer<QMenu>(overflowMenu), vaultMenu = QPointer<QMenu>(vaultMenu), recentMenu = QPointer<QMenu>(recentMenu), remoteSyncMenu = QPointer<QMenu>(remoteSyncMenu), sshMenu = QPointer<QMenu>(sshMenu), viewMenu = QPointer<QMenu>(viewMenu), entriesMenu = QPointer<QMenu>(entriesMenu), groupsMenu = QPointer<QMenu>(groupsMenu), toolsMenu = QPointer<QMenu>(toolsMenu), focusMode = QPointer<QAction>(focusMode), mainWindow = QPointer<MainWindow>(window), restoreBackupCopy = QPointer<QAction>(restoreBackupCopy)
#ifdef KPXC_FEATURE_NETWORK
                 , getLogos = QPointer<QAction>(getLogos)
                 , openFromCloud = QPointer<QAction>(openFromCloud)
#endif
                ] {
                    if (newItemMenu) {
                        newItemMenu->setIcon(icons()->icon(QStringLiteral("entry-new")));
                    }
                    if (importMenu) {
                        importMenu->setIcon(icons()->icon(QStringLiteral("document-import")));
                    }
                    if (exportMenu) {
                        exportMenu->setIcon(icons()->icon(QStringLiteral("document-export")));
                    }
                    if (restoreBackupCopy) {
                        restoreBackupCopy->setIcon(icons()->icon(QStringLiteral("entry-restore")));
                    }
#ifdef KPXC_FEATURE_NETWORK
                    if (getLogos) {
                        getLogos->setIcon(icons()->icon(QStringLiteral("favicon-download")));
                    }
                    if (openFromCloud) {
                        openFromCloud->setIcon(IconTheme::outlineIcon(QStringLiteral("cloud")));
                    }
#endif
                    if (helpMenu) {
                        helpMenu->setIcon(icons()->icon(QStringLiteral("system-help")));
                    }
                    if (overflowMenu) {
                        overflowMenu->setIcon(icons()->icon(QStringLiteral("hammer-wrench")));
                    }
                    if (focusMode) {
                        // Mirrors in Arabic like the sidebar collapse button.
                        focusMode->setIcon(icons()->icon(panelIconName(mainWindow.data())));
                    }
                    if (vaultMenu) {
                        vaultMenu->setIcon(icons()->icon(QStringLiteral("database-settings")));
                    }
                    if (recentMenu) {
                        recentMenu->setIcon(icons()->icon(QStringLiteral("document-open-recent")));
                    }
                    if (remoteSyncMenu) {
                        remoteSyncMenu->setIcon(icons()->icon(QStringLiteral("remote-sync")));
                    }
                    if (sshMenu) {
                        sshMenu->setIcon(icons()->icon(QStringLiteral("utilities-terminal")));
                    }
                    if (viewMenu) {
                        viewMenu->setIcon(icons()->icon(QStringLiteral("list")));
                    }
                    if (entriesMenu) {
                        entriesMenu->setIcon(icons()->icon(QStringLiteral("entry-edit")));
                    }
                    if (groupsMenu) {
                        groupsMenu->setIcon(icons()->icon(QStringLiteral("group-edit")));
                    }
                    if (toolsMenu) {
                        toolsMenu->setIcon(icons()->icon(QStringLiteral("hammer-wrench")));
                    }
                });
        }
    } // namespace detail
} // namespace Qafl::Shell
