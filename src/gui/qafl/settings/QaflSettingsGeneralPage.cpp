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

#include "gui/qafl/settings/QaflSettingsPages.h"

#include "gui/styles/qafl/QaflDialogs.h"
#include "gui/styles/qafl/QaflIcons.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/qafl/shell/QaflLinks.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflMotion.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/qafl/entry/QaflSiteLogos.h"
#include "gui/styles/qafl/QaflType.h"

#include "autotype/AutoType.h"
#include "config-keepassx.h"
#include "core/Config.h"
#include "core/Database.h"
#include "core/Tools.h"
#include "gui/AboutDialog.h"
#include "gui/Application.h"
#include "gui/ApplicationSettingsWidget.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/EditWidget.h"
#include "gui/Icons.h"
#include "gui/MainWindow.h"
#include "quickunlock/QuickUnlockInterface.h"
#ifdef KPXC_FEATURE_NETWORK
#include "gui/qafl/vault/QaflOpenFromCloud.h"
#include "gui/qafl/updater/QaflUpdater.h"
#include "cloud/CloudSyncManager.h"
#include "cloud/DropboxProvider.h"
#include "cloud/GoogleDriveProvider.h"
#include "cloud/OAuthLoopback.h"
#include "cloud/SyncedFolderProvider.h"
#include "cloud/WebDavProvider.h"
#endif

#include <QAbstractButton>
#include <QAction>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QDir>
#include <QEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QFutureWatcher>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHash>
#include <QHostAddress>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QMessageBox>
#include <QMetaObject>
#include <QMouseEvent>
#ifdef KPXC_FEATURE_NETWORK
#include <QNetworkAccessManager>
#endif
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QPushButton>
#include <QResizeEvent>
#include <QScopeGuard>
#include <QScrollArea>
#include <QSet>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpacerItem>
#include <QSpinBox>
#include <QStackedWidget>
#include <QStringList>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QSvgRenderer>
#include <QTabWidget>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QUuid>
#include <QVBoxLayout>
#include <QVariantAnimation>
#include <QVector>
#include <QtConcurrent/QtConcurrentRun>

#include <algorithm>
#include <array>
#include <functional>
#include <memory>
#include <utility>

#include "gui/qafl/settings/QaflSettingsPages_p.h"

namespace Qafl::SettingsPages
{
    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::SettingsPages)
        };
    } // namespace

    namespace detail
    {
            void SettingsController::buildGeneralPage(QWidget* generalWidget, QWidget* generalContents)
            {
                auto page = createScrollPage(m_stack, "qaflSettingsGeneralScroll", "qaflSettingsGeneralPage");
                m_generalScroll = page.scroll;
                makePageTitle(page, Text::tr("General"));

                auto startup = addSection(page, Text::tr("Startup and tray"), "qaflSectionStartup");
                if (auto* openToCombo = findWidget<QComboBox>(generalContents, "qaflOpenTo")) {
                    connect(openToCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [openToCombo](int idx) {
                        if (idx >= 0) {
                            Settings::setOpenTo(static_cast<Settings::OpenTo>(openToCombo->itemData(idx).toInt()));
                        }
                    });
                    addLabeledOption(page,
                                     startup,
                                     findWidget<QLabel>(generalContents, "qaflOpenToLabel"),
                                     openToCombo,
                                     Text::tr("Choose what you see after you unlock a vault."));
                }
                addCheckOption(
                    page,
                    startup,
                    findWidget<QCheckBox>(generalContents, "launchAtStartup", generalWidget),
                    Text::tr("Open Qafl automatically when you sign in to your computer."));
                addCheckOption(
                    page,
                    startup,
                    findWidget<QCheckBox>(generalContents, "systrayShowCheckBox", generalWidget),
                    Text::tr("Keep Qafl in the notification area so you can open or lock your vault quickly."));
                addCheckOption(
                    page,
                    startup,
                    findWidget<QCheckBox>(generalContents, "systrayMinimizeToTrayCheckBox", generalWidget),
                    Text::tr("Hide the window to the notification area instead of the taskbar when minimized."),
                    true);
                addCheckOption(
                    page,
                    startup,
                    findWidget<QCheckBox>(generalContents, "minimizeOnCloseCheckBox", generalWidget),
                    Text::tr("Hide Qafl to the system tray when you close the window so browser autofill and cloud "
                             "sync stay active. Choose Quit Qafl from the tray or menu to exit."),
                    true);
                addCheckOption(
                    page,
                    startup,
                    findWidget<QCheckBox>(generalContents, "systrayMinimizeOnStartup", generalWidget),
                    Text::tr("Start Qafl minimized in the background."));
                finalizeSection(startup);

                auto vaults = addSection(page, Text::tr("Vaults and saving"), "qaflSectionVaults");
                addCheckOption(
                    page,
                    vaults,
                    findWidget<QCheckBox>(generalContents, "ConfirmMoveEntryToRecycleBinCheckBox", generalWidget),
                    Text::tr("Ask before moving an item to Recently deleted."));
                addCheckOption(
                    page,
                    vaults,
                    findWidget<QCheckBox>(generalContents, "autoSaveAfterEveryChangeCheckBox", generalWidget),
                    Text::tr("Write changes to your vault file right away so edits are never lost."));
                addCheckOption(
                    page,
                    vaults,
                    findWidget<QCheckBox>(generalContents, "autoSaveOnExitCheckBox", generalWidget),
                    Text::tr("Save pending changes before locking or closing a vault."));
                addCheckSpinOption(
                    page,
                    vaults,
                    findWidget<QCheckBox>(generalContents, "rememberLastDatabasesCheckBox", generalWidget),
                    findWidget<QSpinBox>(generalContents, "rememberLastDatabasesSpinbox", generalWidget),
                    Text::tr("Keep a list of recently opened vaults on the welcome screen and in the menu."));
                addCheckOption(
                    page,
                    vaults,
                    findWidget<QCheckBox>(generalContents, "openPreviousDatabasesOnStartupCheckBox", generalWidget),
                    Text::tr("Reopen the vaults that were open the last time you closed Qafl."),
                    true);
                addCheckOption(
                    page,
                    vaults,
                    findWidget<QCheckBox>(generalContents, "rememberLastKeyFilesCheckBox", generalWidget),
                    Text::tr("Pre-fill the last key file or hardware key used to unlock each vault."),
                    true);
                finalizeSection(vaults);

                recordTabOrder(page.tabOrder);
                registerPage(Text::tr("General"), "preferences-other", page.scroll);
            }
    } // namespace detail
} // namespace Qafl::SettingsPages
