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

                auto startup = addSection(page, Text::tr("Startup"), "qaflSectionStartup");
                if (auto* openToCombo = findWidget<QComboBox>(generalContents, "qaflOpenTo")) {
                    connect(openToCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [openToCombo](int idx) {
                        if (idx >= 0) {
                            Settings::setOpenTo(static_cast<Settings::OpenTo>(openToCombo->itemData(idx).toInt()));
                        }
                    });
                    auto* openToLabel = findWidget<QLabel>(generalContents, "qaflOpenToLabel");
                    if (openToLabel) {
                        openToLabel->setText(Text::tr("Open to"));
                    }
                    addLabeledOption(page, startup, openToLabel, openToCombo, QString());
                }
                if (auto* launch = findWidget<QCheckBox>(generalContents, "launchAtStartup", generalWidget)) {
                    launch->setText(Text::tr("Start when you sign in"));
                    addCheckOption(page, startup, launch, QString());
                }
                if (auto* systrayShow = findWidget<QCheckBox>(generalContents, "systrayShowCheckBox", generalWidget)) {
                    systrayShow->setText(Text::tr("Show in system tray"));
                    addCheckOption(page, startup, systrayShow, QString());
                }
                if (auto* minimizeOnClose =
                        findWidget<QCheckBox>(generalContents, "minimizeOnCloseCheckBox", generalWidget)) {
                    minimizeOnClose->setText(Text::tr("Keep running when closed"));
                    addCheckOption(page,
                                   startup,
                                   minimizeOnClose,
                                   Text::tr("Browser autofill and cloud sync keep working. Quit from the tray."),
                                   true);
                }
                finalizeSection(startup);

                auto saving = addSection(page, Text::tr("Saving"), "qaflSectionVaults");
                if (auto* autoSave =
                        findWidget<QCheckBox>(generalContents, "autoSaveAfterEveryChangeCheckBox", generalWidget)) {
                    autoSave->setText(Text::tr("Save changes automatically"));
                    addCheckOption(page, saving, autoSave, QString());
                }
                if (auto* confirmDelete =
                        findWidget<QCheckBox>(generalContents, "ConfirmMoveEntryToRecycleBinCheckBox", generalWidget)) {
                    confirmDelete->setText(Text::tr("Ask before deleting items"));
                    addCheckOption(page, saving, confirmDelete, QString());
                }
                if (auto* remember =
                        findWidget<QCheckBox>(generalContents, "rememberLastDatabasesCheckBox", generalWidget)) {
                    remember->setText(Text::tr("Remember recent vaults"));
                    addCheckSpinOption(page,
                                       saving,
                                       remember,
                                       findWidget<QSpinBox>(generalContents, "rememberLastDatabasesSpinbox", generalWidget),
                                       QString());
                }
                if (auto* reopen =
                        findWidget<QCheckBox>(generalContents, "openPreviousDatabasesOnStartupCheckBox", generalWidget)) {
                    reopen->setText(Text::tr("Reopen them at startup"));
                    addCheckOption(page, saving, reopen, QString(), true);
                }
                finalizeSection(saving);

                recordTabOrder(page.tabOrder);
                registerPage(Text::tr("General"), "preferences-other", page.scroll);
            }

            void SettingsController::buildStartupAndSavingSection(CalmPage& page,
                                                                  QWidget* generalWidget,
                                                                  QWidget* generalContents)
            {
                auto startup = addSection(page, Text::tr("Startup and saving"), "qaflSectionAdvancedStartup");
                if (auto* minimizeToTray =
                        findWidget<QCheckBox>(generalContents, "systrayMinimizeToTrayCheckBox", generalWidget)) {
                    minimizeToTray->setText(Text::tr("Hide to tray when minimized"));
                    addCheckOption(
                        page,
                        startup,
                        minimizeToTray,
                        Text::tr("Hide the window to the notification area instead of the taskbar when minimized."));
                }
                if (auto* minimizeOnStartup =
                        findWidget<QCheckBox>(generalContents, "systrayMinimizeOnStartup", generalWidget)) {
                    minimizeOnStartup->setText(Text::tr("Start minimized"));
                    addCheckOption(page, startup, minimizeOnStartup, Text::tr("Start Qafl minimized in the background."));
                }
                if (auto* saveOnExit = findWidget<QCheckBox>(generalContents, "autoSaveOnExitCheckBox", generalWidget)) {
                    saveOnExit->setText(Text::tr("Save before locking"));
                    addCheckOption(
                        page, startup, saveOnExit, Text::tr("Save pending changes before locking or closing a vault."));
                }
                if (auto* rememberKeyFiles =
                        findWidget<QCheckBox>(generalContents, "rememberLastKeyFilesCheckBox", generalWidget)) {
                    rememberKeyFiles->setText(Text::tr("Remember key files and hardware keys"));
                    addCheckOption(page,
                                   startup,
                                   rememberKeyFiles,
                                   Text::tr("Pre-fill the last key file or hardware key used to unlock each vault."));
                }
                finalizeSection(startup);
            }
    } // namespace detail
} // namespace Qafl::SettingsPages
