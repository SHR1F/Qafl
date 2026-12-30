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
        // Commands that only Qafl has. They live on the window like the ones from the menus, so the list of
        // commands, the shortcuts and the tests find them the same way.
        void installCommands(MainWindow* window, DatabaseTabWidget* tabs, QToolButton* button)
        {
            QObject::connect(button, &QToolButton::clicked, window, [window] { QaflCommandPalette::openCommands(window); });
            addThemeChoices(window);

            const auto add = [window](const char* name, const QString& text, const std::function<QIcon()>& icon) {
                auto* one = new QAction(icon(), text, window);
                one->setObjectName(QLatin1String(name));
                installThemeRefresh(window, [one = QPointer<QAction>(one), icon] {
                    if (one) {
                        one->setIcon(icon());
                    }
                });
                return one;
            };
#ifdef KPXC_FEATURE_NETWORK
            auto* openFromCloud = add("qaflOpenFromCloud", Text::tr("Open from cloud…"), [] {
                return IconTheme::outlineIcon(QStringLiteral("cloud"));
            });
            QObject::connect(openFromCloud, &QAction::triggered, window, [window] {
                const QString path = Qafl::OpenFromCloud::promptAndDownloadVault(window);
                if (!path.isEmpty()) {
                    showDatabasesPage(window);
                    window->openDatabase(path);
                }
            });
            auto* getLogos = add("qaflBackfillSiteLogos", SiteLogos::backfillTitle(), [] {
                return icons()->icon(QStringLiteral("favicon-download"));
            });
            QObject::connect(getLogos, &QAction::triggered, tabs, [tabs] {
                SiteLogos::backfillVault(tabs->currentDatabaseWidget());
            });
#endif
            auto* restoreBackupCopy = add("qaflRestoreBackupAsCopy", Text::tr("Restore a backup as a copy…"), [] {
                return icons()->icon(QStringLiteral("entry-restore"));
            });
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
            if (auto* focusMode = command(window, "qaflFocusMode")) {
                // Mirrors in Arabic like the sidebar collapse button.
                const auto refresh = [window, focusMode = QPointer<QAction>(focusMode)] {
                    if (focusMode) {
                        focusMode->setIcon(icons()->icon(panelIconName(window)));
                    }
                };
                refresh();
                installThemeRefresh(window, refresh);
            }
            if (auto* quit = command(window, "actionQuit")) {
                quit->setText(QCoreApplication::translate("MainWindow", "Quit Qafl"));
            }
        }
    } // namespace detail
} // namespace Qafl::Shell
