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
} // namespace Qafl::SettingsPages

namespace Qafl::SettingsPages::detail
{
    void SettingsController::buildSiteLogosSection(CalmPage& page, QWidget* generalContents)
    {
#ifdef KPXC_FEATURE_NETWORK
        auto logos = addSection(page, Text::tr("Site logos"), "qaflSectionLogos");
        if (auto* fetch = findWidget<QCheckBox>(generalContents, "qaflFetchSiteLogos")) {
            connect(fetch, &QCheckBox::toggled, this, &Settings::setFetchSiteLogos);
            addSwitch(page,
                      logos,
                      fetch,
                      Text::tr("Ask websites for the logos Qafl doesn't have"),
                      Text::tr("Hundreds are built in and need no internet. For the others Qafl asks the website itself, "
                               "after you save an item. Only its name is used."));
        }
        auto* get = new QPushButton(Text::tr("Get them now"), logos.card);
        get->setObjectName(QStringLiteral("qaflBackfillSiteLogosButton"));
        get->setAccessibleDescription(Text::tr("Get the missing logos of the open vault."));
        addSettingsRow(page,
                       logos,
                       Text::tr("Missing logos"),
                       Text::tr("For the items that are already in the open vault."),
                       get);
        page.tabOrder.append(get);

        auto* window = qobject_cast<MainWindow*>(m_dialog->window());
        auto* tabs = window ? window->findChild<DatabaseTabWidget*>(QStringLiteral("tabWidget")) : nullptr;
        const auto read = [tabs, get] {
            get->setEnabled(tabs && SiteLogos::canFetchForVault(tabs->currentDatabaseWidget()));
        };
        if (tabs) {
            connect(tabs, &DatabaseTabWidget::activeDatabaseChanged, get, read);
            connect(tabs, &DatabaseTabWidget::databaseLocked, get, read);
            connect(tabs, &DatabaseTabWidget::databaseUnlocked, get, read);
            connect(get, &QPushButton::clicked, tabs, [tabs] {
                SiteLogos::backfillVault(tabs->currentDatabaseWidget());
            });
        }
        read();

        auto* forget = new QPushButton(Text::tr("Delete them"), logos.card);
        forget->setObjectName(QStringLiteral("qaflClearLogoCacheButton"));
        forget->setAccessibleDescription(Text::tr("Delete the logos that were downloaded to this computer."));
        connect(forget, &QPushButton::clicked, forget, [forget] {
            SiteLogos::clearLogoCache();
            forget->setEnabled(false);
            forget->setText(Text::tr("Deleted"));
        });
        addSettingsRow(page,
                       logos,
                       Text::tr("Downloaded logos"),
                       Text::tr("Kept on this computer for 30 days, then asked for again."),
                       forget);
        page.tabOrder.append(forget);
        finalizeSection(logos);
#else
        Q_UNUSED(page)
        Q_UNUSED(generalContents)
#endif
    }
} // namespace Qafl::SettingsPages::detail
