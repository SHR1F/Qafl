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
#include "gui/styles/qafl/QaflRows.h"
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
} // namespace Qafl::SettingsPages

namespace Qafl::SettingsPages::detail
{
    void SettingsController::buildMovingPage(QPushButton* importSettings,
                                             QPushButton* exportSettings,
                                             QPushButton* resetSettings)
    {
        auto page = createScrollPage(m_stack, "qaflSettingsMovingScroll", "qaflSettingsMovingPage");
        makePageTitle(page, Text::tr("Import and export"));

        auto in = addSection(page, Text::tr("Bring in"), "qaflSectionVaultTransfer");
        opens(addActionRow(page,
                           in,
                           "qaflSettingsImportVaultButton",
                           QStringLiteral("document-import"),
                           Text::tr("From another app"),
                           Text::tr("1Password, Bitwarden, Proton Pass, a browser, CSV")),
              "actionImport",
              false);
        opens(addActionRow(page,
                           in,
                           "qaflSettingsMergeVaultButton",
                           QStringLiteral("database-merge"),
                           Text::tr("Merge another vault"),
                           Text::tr("Its items join the open vault. Nothing is lost on either side.")),
              "actionDatabaseMerge");
        finalizeSection(in);

        auto out = addSection(page, Text::tr("Take out"), "qaflSectionVaultExport");
        opens(addActionRow(page,
                           out,
                           "qaflSettingsExportKdbxButton",
                           QStringLiteral("database-lock"),
                           Text::tr("Encrypted copy"),
                           Text::tr("Opens with the same master password.")),
              "actionDatabaseSaveBackup");
        auto* plain = addActionRow(page,
                                   out,
                                   "qaflSettingsExportCsvButton",
                                   QStringLiteral("dialog-warning"),
                                   Text::tr("Plain CSV file"),
                                   Text::tr("Anyone who finds it can read everything. Delete it once you are done."));
        plain->setDanger(true);
        opens(plain, "actionExportCsv");
        auto* web = addActionRow(page,
                                 out,
                                 "qaflSettingsExportHtmlButton",
                                 QStringLiteral("dialog-warning"),
                                 Text::tr("Plain page to print"),
                                 Text::tr("An HTML file with every password in it."));
        web->setDanger(true);
        opens(web, "actionExportHtml");
        finalizeSection(out);

        auto own = addSection(page, Text::tr("Settings"), "qaflSectionSettingsFile");
        const auto presses = [](ListRow* row, QPushButton* original) {
            if (original) {
                connect(row, &ListRow::clicked, original, &QPushButton::click);
            }
        };
        presses(addActionRow(page,
                             own,
                             "qaflSettingsFileExport",
                             QStringLiteral("document-export"),
                             Text::tr("Copy settings to a file"),
                             Text::tr("Your choices, without anything from a vault.")),
                exportSettings);
        presses(addActionRow(page,
                             own,
                             "qaflSettingsFileImport",
                             QStringLiteral("document-import"),
                             Text::tr("Take settings from a file"),
                             Text::tr("One that you copied before, here or on another computer.")),
                importSettings);
        presses(addActionRow(page,
                             own,
                             "qaflSettingsFileReset",
                             QStringLiteral("refresh"),
                             Text::tr("Start again with default settings"),
                             Text::tr("Your vault is not touched.")),
                resetSettings);
        finalizeSection(own);

        recordTabOrder(page.tabOrder);
        registerPage(MovingPage, Text::tr("Import and export"), "document-import", page.scroll);
    }

    // The row leaves Settings and does what the window's own command does. Many commands rest while Settings
    // shows, so the row looks at the vault itself to know whether there is something to work on.
    void SettingsController::opens(ListRow* row, const char* actionName, bool needsVault)
    {
        auto* window = qobject_cast<MainWindow*>(m_dialog->window());
        auto* tabs = window ? window->findChild<DatabaseTabWidget*>(QStringLiteral("tabWidget")) : nullptr;
        if (!tabs) {
            row->setEnabled(false);
            return;
        }
        if (needsVault) {
            const auto read = [row, tabs] {
                const auto* vault = tabs->currentDatabaseWidget();
                row->setEnabled(vault && !vault->isLocked());
            };
            read();
            connect(m_dialog, &ApplicationSettingsWidget::settingsLoaded, row, read);
            connect(tabs, &DatabaseTabWidget::activeDatabaseChanged, row, read);
            connect(tabs, &DatabaseTabWidget::databaseLocked, row, read);
            connect(tabs, &DatabaseTabWidget::databaseUnlocked, row, read);
        }
        connect(row, &ListRow::clicked, this, [this, window, actionName] {
            leave();
            QTimer::singleShot(0, window, [window, actionName] {
                if (auto* action = window->findChild<QAction*>(QLatin1String(actionName)); action && action->isEnabled()) {
                    action->trigger();
                }
            });
        });
    }

    void SettingsController::leave()
    {
        m_dialog->flushExtraPages();
        emit m_dialog->rejected();
    }
} // namespace Qafl::SettingsPages::detail
