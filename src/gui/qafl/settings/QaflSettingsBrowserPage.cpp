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

#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>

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
            void SettingsController::buildBrowserPage(QWidget* browserWidget)
            {
                auto page = createScrollPage(m_stack, "qaflSettingsBrowserScroll", "qaflSettingsBrowserPage");
                makePageTitle(page, Text::tr("Autofill & browser"));
                m_browserColumn = page.column;
                m_browserLayout = page.layout;

                if (browserWidget) {
                    attachBrowserWidget(browserWidget);
                } else {
                    m_browserUnavailableLabel =
                        makeCaption(page.column, Text::tr("Browser integration is not included in this build."));
                    page.layout->addWidget(m_browserUnavailableLabel);
                }
                registerPage(BrowserPage, Text::tr("Autofill & browser"), "passkey", page.scroll);
            }

            void SettingsController::attachBrowserWidget(QWidget* browserWidget)
            {
                if (!browserWidget || !m_browserLayout) {
                    return;
                }
                if (m_browserUnavailableLabel) {
                    m_browserUnavailableLabel->hide();
                }
                m_browserWidget = browserWidget;
                browserWidget->setParent(m_browserColumn);
                polishUpstreamWidgets(browserWidget);
                buildBrowserRows(browserWidget);
            }

            // The browser options as Qafl rows. The upstream BrowserSettingsWidget stays alive, hidden,
            // because it loads and saves these controls; only where they are shown changes.
            void SettingsController::buildBrowserRows(QWidget* browserWidget)
            {
                CalmPage page;
                page.column = m_browserColumn;
                page.layout = m_browserLayout;
                const auto check = [browserWidget](const char* name) {
                    return browserWidget->findChild<QCheckBox*>(QLatin1String(name));
                };

                // Warnings the widget shows (for example a missing proxy) stay visible above the rows.
                if (auto* message = browserWidget->findChild<QWidget*>(QStringLiteral("messageWidget"))) {
                    message->setParent(page.column);
                    page.layout->addWidget(message);
                }

                auto filling = addSection(page, Text::tr("Browser filling"), "qaflSectionBrowserFilling");
                auto* enable = check("enableBrowserSupport");
                if (enable) {
                    enable->setText(Text::tr("Fill logins in your browser"));
                    addCheckOption(page,
                                   filling,
                                   enable,
                                   Text::tr("Lets the Qafl browser extension find, fill and save your logins."));
                }
                finalizeSection(filling);

                auto browsers = addSection(page, Text::tr("Browsers"), "qaflSectionBrowsers");
                auto* browsersCaption =
                    makeCaption(browsers.card, Text::tr("Qafl connects itself to the browsers you turn on here."));
                browsersCaption->setContentsMargins(0, Metrics::s(12), 0, Metrics::s(10));
                addOptionRow(browsers, browsersCaption, false);
                ++browsers.visibleOptions;
                struct BrowserRow
                {
                    const char* name;
                    QString title;
                };
                const QVector<BrowserRow> browserRows = {
#ifdef Q_OS_WIN
                    // On Windows, Brave and Vivaldi share Chrome's registration and Tor Browser shares Firefox's.
                    {"chromeSupport", Text::tr("Chrome, Brave and Vivaldi")},
                    {"edgeSupport", Text::tr("Microsoft Edge")},
                    {"firefoxSupport", Text::tr("Firefox and Tor Browser")},
#else
                    {"chromeSupport", Text::tr("Google Chrome")},
                    {"edgeSupport", Text::tr("Microsoft Edge")},
                    {"firefoxSupport", Text::tr("Firefox")},
                    {"braveSupport", Text::tr("Brave")},
                    {"vivaldiSupport", Text::tr("Vivaldi")},
                    {"torBrowserSupport", Text::tr("Tor Browser")},
#endif
                    {"chromiumSupport", Text::tr("Chromium")},
                };
                for (const auto& row : browserRows) {
                    if (auto* box = check(row.name)) {
                        box->setText(row.title);
                        box->setProperty("qaflListRow", true);
                        addCheckOption(page, browsers, box, QString());
                    }
                }
                finalizeSection(browsers);

                auto asks = addSection(page, Text::tr("When a browser asks for a login"), "qaflSectionBrowserMatching");
                const auto addRow = [&](Section& section, const char* name, const QString& title, const QString& text) {
                    if (auto* box = check(name)) {
                        box->setText(title);
                        addCheckOption(page, section, box, text);
                    }
                };
                addRow(asks,
                       "unlockDatabase",
                       Text::tr("Ask to unlock"),
                       Text::tr("Bring up the unlock screen when the vault is locked."));
                addRow(asks,
                       "bestMatchOnly",
                       Text::tr("Offer only the best matches"),
                       Text::tr("Leave out logins whose website matches less closely."));
                addRow(asks,
                       "matchUrlScheme",
                       Text::tr("Keep http and https apart"),
                       Text::tr("A login saved for an https:// address is offered only on https:// pages."));
                addRow(asks,
                       "allowExpiredCredentials",
                       Text::tr("Offer expired logins"),
                       Text::tr("Include logins whose expiry date has passed."));
                addRow(asks,
                       "searchInAllDatabases",
                       Text::tr("Search every open vault"),
                       Text::tr("Look in all unlocked vaults, not only the one in front."));
                finalizeSection(asks);

                auto permissions = addSection(page, Text::tr("Permissions"), "qaflSectionBrowserPermissions");
                addRow(permissions,
                       "alwaysAllowAccess",
                       Text::tr("Never ask before giving a login"),
                       Text::tr("Skip the confirmation when a browser asks for a login. Less safe."));
                addRow(permissions,
                       "alwaysAllowUpdate",
                       Text::tr("Never ask before updating a login"),
                       Text::tr("Save a changed password from the browser without asking. Less safe."));
                addRow(permissions,
                       "httpAuthPermission",
                       Text::tr("Fill sign-in pop-ups without asking"),
                       Text::tr("For the browser's own sign-in boxes (HTTP Basic Auth)."));
                addRow(permissions,
                       "allowGetDatabaseEntriesRequest",
                       Text::tr("Let a browser list all items"),
                       Text::tr("A connected browser can read item titles and websites, never passwords."));
                addRow(permissions,
                       "allowLocalhostWithPasskeys",
                       Text::tr("Allow passkeys on localhost"),
                       Text::tr("For web developers testing passkeys on their own computer."));
                addRow(permissions,
                       "supportKphFields",
                       Text::tr("Send fields named KPH:"),
                       Text::tr("Also fill custom fields whose names begin with the KPH: prefix."));
                finalizeSection(permissions);

                auto custom = addSection(page, Text::tr("Custom setup"), "qaflSectionBrowserCustom");
                addRow(custom,
                       "updateBinaryPath",
                       Text::tr("Repair browser connections at startup"),
                       Text::tr("Rewrite the files that link your browsers to Qafl each time it starts."));
                if (auto* proxy = check("useCustomProxy")) {
                    proxy->setText(Text::tr("Use a custom proxy program"));
                    addCheckOption(page,
                                   custom,
                                   proxy,
                                   Text::tr("Only if you moved the keepassxc-proxy program somewhere else."));
                    if (auto* location = browserWidget->findChild<QLineEdit*>(QStringLiteral("customProxyLocation"))) {
                        auto* trailing = new QWidget(custom.card);
                        auto* trailingLayout = new QHBoxLayout(trailing);
                        trailingLayout->setContentsMargins(0, 0, 0, 0);
                        trailingLayout->setSpacing(Metrics::s(8));
                        location->setLayoutDirection(Qt::LeftToRight);
                        location->setMinimumWidth(Metrics::s(220));
                        location->setAccessibleName(Text::tr("Proxy program location"));
                        trailingLayout->addWidget(location);
                        page.tabOrder.append(location);
                        if (auto* browse =
                                browserWidget->findChild<QPushButton*>(QStringLiteral("customProxyLocationBrowseButton"))) {
                            browse->setText(Text::tr("Choose…"));
                            trailingLayout->addWidget(browse);
                            page.tabOrder.append(browse);
                        }
                        auto* row = addSettingsRow(page,
                                                   custom,
                                                   Text::tr("Proxy program location"),
                                                   Text::tr("The keepassxc-proxy file your browsers start."),
                                                   trailing,
                                                   true,
                                                   proxy->isHidden());
                        Q_UNUSED(row);
                    }
                }
#ifndef Q_OS_WIN
                if (auto* customBrowser = check("customBrowserSupport")) {
                    customBrowser->setText(Text::tr("Use a custom browser profile folder"));
                    addCheckOption(page,
                                   custom,
                                   customBrowser,
                                   Text::tr("For a browser installed somewhere its usual folder can't be found."));
                    if (auto* type = browserWidget->findChild<QComboBox*>(QStringLiteral("browserTypeComboBox"))) {
                        auto* label = new QLabel(Text::tr("Browser type"), custom.card);
                        addLabeledOption(page,
                                         custom,
                                         label,
                                         type,
                                         Text::tr("The browser family the custom folder belongs to."),
                                         false,
                                         true);
                    }
                    if (auto* folder = browserWidget->findChild<QLineEdit*>(QStringLiteral("customBrowserLocation"))) {
                        auto* label = new QLabel(Text::tr("Profile folder"), custom.card);
                        folder->setLayoutDirection(Qt::LeftToRight);
                        addLabeledOption(page,
                                         custom,
                                         label,
                                         folder,
                                         Text::tr("Where that browser keeps its native messaging files."),
                                         true,
                                         true);
                    }
                }
#endif
                if (auto* extensionId = browserWidget->findChild<QLineEdit*>(QStringLiteral("customExtensionId"))) {
                    if (!extensionId->isHidden()) {
                        auto* label = new QLabel(Text::tr("Custom extension ID"), custom.card);
                        addLabeledOption(page,
                                         custom,
                                         label,
                                         extensionId,
                                         Text::tr("For a copy of the extension you built yourself."),
                                         true);
                    }
                }
                finalizeSection(custom);

                // The rows below the switch follow it, as the upstream tabs did.
                const auto followEnable = [browsers, asks, permissions, custom](bool on) {
                    for (const auto* section : {&browsers, &asks, &permissions, &custom}) {
                        if (section->card) {
                            section->card->setEnabled(on);
                        }
                    }
                };
                if (enable) {
                    followEnable(enable->isChecked());
                    connect(enable, &QCheckBox::toggled, this, followEnable);
                }

                browserWidget->hide();
                recordTabOrder(page.tabOrder);
            }
    } // namespace detail
} // namespace Qafl::SettingsPages
