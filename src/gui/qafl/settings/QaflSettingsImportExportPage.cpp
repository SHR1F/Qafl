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
            void SettingsController::buildImportExportPage(QPushButton* importSettingsBtn,
                                                           QPushButton* exportSettingsBtn,
                                                           QPushButton* resetSettingsBtn)
            {
                auto page = createScrollPage(m_stack, "qaflSettingsImportScroll", "qaflSettingsImportPage");
                makePageTitle(page, Text::tr("Import & export"));

                auto vaultSection = addSection(page, Text::tr("Vault data"), "qaflSectionVaultTransfer");
                auto* mw = qobject_cast<MainWindow*>(m_dialog->window());
                auto makeActionTrigger = [mw](const char* actionName) {
                    return [mw, actionName] {
                        if (mw) {
                            if (auto* act = mw->findChild<QAction*>(QLatin1String(actionName)); act && act->isEnabled()) {
                                act->trigger();
                            }
                        }
                    };
                };

                auto* importVaultBtn = new QPushButton(Text::tr("Import…"), vaultSection.card);
                importVaultBtn->setObjectName(QStringLiteral("qaflSettingsImportVaultButton"));
                importVaultBtn->setProperty("qaflDialogAction", QStringLiteral("primary"));
                importVaultBtn->setAccessibleName(Text::tr("Import from another app"));
                importVaultBtn->setAccessibleDescription(
                    Text::tr("Import passwords from 1Password, Bitwarden, Proton Pass, Chrome, Edge, Firefox, or CSV."));
                connect(importVaultBtn, &QPushButton::clicked, this, makeActionTrigger("actionImport"));
                addSettingsRow(page,
                               vaultSection,
                               Text::tr("Import from another app"),
                               Text::tr("From 1Password, Bitwarden, Proton Pass, browsers or KeePass."),
                               importVaultBtn);
                page.tabOrder.append(importVaultBtn);

                auto* backupCopyBtn = new QPushButton(Text::tr("Save copy…"), vaultSection.card);
                backupCopyBtn->setObjectName(QStringLiteral("qaflSettingsExportKdbxButton"));
                backupCopyBtn->setAccessibleName(Text::tr("Save encrypted vault copy"));
                backupCopyBtn->setAccessibleDescription(
                    Text::tr("Save a full encrypted .kdbx backup copy of your open vault."));
                connect(backupCopyBtn, &QPushButton::clicked, this, makeActionTrigger("actionDatabaseSaveBackup"));
                addSettingsRow(page,
                               vaultSection,
                               Text::tr("Encrypted vault copy (.kdbx)"),
                               Text::tr("Save a full encrypted .kdbx copy of your open vault."),
                               backupCopyBtn);
                page.tabOrder.append(backupCopyBtn);

                auto* exportCsvBtn = new QPushButton(Text::tr("Export CSV…"), vaultSection.card);
                exportCsvBtn->setObjectName(QStringLiteral("qaflSettingsExportCsvButton"));
                exportCsvBtn->setAccessibleName(Text::tr("Export unencrypted CSV"));
                exportCsvBtn->setAccessibleDescription(
                    Text::tr("CSV exports are not encrypted. Anyone with the file can read every password."));
                connect(exportCsvBtn, &QPushButton::clicked, this, makeActionTrigger("actionExportCsv"));
                addSettingsRow(page,
                               vaultSection,
                               Text::tr("Unencrypted CSV export"),
                               Text::tr("CSV files are not encrypted. Delete the file as soon as you finish using it."),
                               exportCsvBtn);
                page.tabOrder.append(exportCsvBtn);
                finalizeSection(vaultSection);
                buildApplicationSettingsSection(page, importSettingsBtn, exportSettingsBtn, resetSettingsBtn);

                recordTabOrder(page.tabOrder);
                registerPage(Text::tr("Import & export"), "document-import", page.scroll);
            }

            void SettingsController::buildApplicationSettingsSection(CalmPage& page,
                                                                     QPushButton* importSettingsBtn,
                                                                     QPushButton* exportSettingsBtn,
                                                                     QPushButton* resetSettingsBtn)
            {
                auto fileSection = addSection(page, Text::tr("Application settings"), "qaflSectionSettingsFile");
                if (importSettingsBtn) {
                    importSettingsBtn->setAccessibleDescription(
                        Text::tr("Load Qafl application preferences from an exported .ini file."));
                    addSettingsRow(page,
                                   fileSection,
                                   Text::tr("Import settings"),
                                   Text::tr("Restore preferences from a saved .ini file."),
                                   importSettingsBtn);
                    page.tabOrder.append(importSettingsBtn);
                }
                if (exportSettingsBtn) {
                    exportSettingsBtn->setAccessibleDescription(
                        Text::tr("Save current Qafl application preferences to an .ini file."));
                    addSettingsRow(page,
                                   fileSection,
                                   Text::tr("Export settings"),
                                   Text::tr("Save your application preferences to an .ini file."),
                                   exportSettingsBtn);
                    page.tabOrder.append(exportSettingsBtn);
                }
                if (resetSettingsBtn) {
                    resetSettingsBtn->setAccessibleDescription(
                        Text::tr("Reset all Qafl application preferences back to their defaults."));
                    addSettingsRow(page,
                                   fileSection,
                                   Text::tr("Reset all settings"),
                                   Text::tr("Restore defaults. Your vaults are untouched."),
                                   resetSettingsBtn);
                    page.tabOrder.append(resetSettingsBtn);
                }
                finalizeSection(fileSection);
            }
    } // namespace detail
} // namespace Qafl::SettingsPages
