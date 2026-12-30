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
#include "gui/qafl/entry/QaflPasskeys.h"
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
#include <QDesktopServices>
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
    void SettingsController::buildBrowserPage(QWidget* browserWidget)
    {
        auto page = createScrollPage(m_stack, "qaflSettingsBrowserScroll", "qaflSettingsBrowserPage");
        makePageTitle(page, Text::tr("Browsers and passkeys"));
        m_browserColumn = page.column;
        m_browserLayout = page.layout;

        if (browserWidget) {
            attachBrowserWidget(browserWidget);
        } else {
            m_browserUnavailableLabel =
                makeCaption(page.column, Text::tr("Browser integration is not included in this build."));
            page.layout->addWidget(m_browserUnavailableLabel);
        }
        registerPage(BrowserPage, Text::tr("Browsers and passkeys"), "passkey", page.scroll);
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

        auto filling = addSection(page, {}, "qaflSectionBrowserFilling");
        auto* enable = check("enableBrowserSupport");
        addSwitch(page,
                  filling,
                  enable,
                  Text::tr("Fill in my browsers"),
                  Text::tr("The Qafl extension can find, fill and save your logins while the vault is open."));
        auto* get = addActionRow(page, filling, "qaflSettingsGetExtension", {}, Text::tr("Get the extension"),
                                 Text::tr("For Chrome, Edge and Brave. Download it from the page of the latest release."));
        get->setEnd(ListRow::End::Outside);
        connect(get, &ListRow::clicked, this, [] {
            QDesktopServices::openUrl(QUrl(QString::fromLatin1(qaflRepo) + QStringLiteral("/releases/latest")));
        });
        addPasskeysRow(page, filling);
        finalizeSection(filling);

        const std::array<Section, 4> rest{addBrowserList(page, browserWidget),
                                          addBrowserAsking(page, browserWidget),
                                          addBrowserMatching(page, browserWidget),
                                          addBrowserSetup(page, browserWidget)};
        // With filling off there is nothing to choose. A search still finds these rows, and the switch with them.
        for (const auto& section : rest) {
            section.widget->setProperty("qaflNeedsSection", QVariant::fromValue<QObject*>(filling.widget));
        }
        const auto follow = [rest](bool on) {
            for (const auto& section : rest) {
                section.widget->setProperty("qaflOnlyInSearch", !on);
                section.card->setEnabled(on);
                section.widget->setVisible(on && section.visibleOptions > 0);
            }
        };
        if (enable) {
            follow(enable->isChecked());
            connect(enable, &QCheckBox::toggled, this, follow);
        }

        browserWidget->hide();
        recordTabOrder(page.tabOrder);
    }

    // They belong to the open vault, so without one there is nothing to show.
    void SettingsController::addPasskeysRow(CalmPage& page, Section& section)
    {
#ifdef KPXC_FEATURE_BROWSER
        auto* row = addActionRow(page, section, "qaflSettingsPasskeys", {}, Text::tr("Passkeys"), {});
        auto* window = qobject_cast<MainWindow*>(m_dialog->window());
        auto* tabs = window ? window->findChild<DatabaseTabWidget*>(QStringLiteral("tabWidget")) : nullptr;
        const auto read = [row, tabs] {
            const auto* vault = tabs ? tabs->currentDatabaseWidget() : nullptr;
            const bool open = vault && !vault->isLocked();
            const int saved = open ? int(Passkeys::all(vault->database().data()).size()) : 0;
            row->setEnabled(open);
            row->setWords(Text::tr("Passkeys"),
                          !open       ? Text::tr("Open a vault to see its passkeys.")
                          : saved > 0 ? Text::tr("%n saved. Copy one to a file, or bring one in.", nullptr, saved)
                                      : Text::tr("None yet. When a website offers one, Qafl can keep it for you."));
        };
        read();
        connect(m_dialog, &ApplicationSettingsWidget::settingsLoaded, row, read);
        if (tabs) {
            connect(tabs, &DatabaseTabWidget::activeDatabaseChanged, row, read);
            connect(tabs, &DatabaseTabWidget::databaseLocked, row, read);
            connect(tabs, &DatabaseTabWidget::databaseUnlocked, row, read);
            connect(row, &ListRow::clicked, this, [tabs] { Passkeys::open(tabs->currentDatabaseWidget()); });
        }
#endif
    }

    Section SettingsController::addBrowserList(CalmPage& page, QWidget* browserWidget)
    {
        auto section = addSection(page, Text::tr("Browsers"), "qaflSectionBrowsers");
        struct Browser
        {
            const char* objectName;
            QString name;
        };
        const QVector<Browser> browsers = {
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
        for (const auto& browser : browsers) {
            if (auto* box = browserWidget->findChild<QCheckBox*>(QLatin1String(browser.objectName))) {
                box->setProperty("qaflListRow", true);
                addSwitch(page, section, box, browser.name, {});
            }
        }
        finalizeSection(section);
        return section;
    }

    Section SettingsController::addBrowserAsking(CalmPage& page, QWidget* browserWidget)
    {
        auto section = addSection(page, Text::tr("When a site asks"), "qaflSectionBrowserPermissions");
        const auto check = [browserWidget](const char* name) {
            return browserWidget->findChild<QCheckBox*>(QLatin1String(name));
        };
        addSwitch(page,
                  section,
                  check("unlockDatabase"),
                  Text::tr("Ask me to open the vault"),
                  Text::tr("When it is locked, Qafl comes to the front."));
        addSwitch(page,
                  section,
                  check("alwaysAllowUpdate"),
                  Text::tr("Save changed passwords without asking"),
                  Text::tr("Less safe: a page could replace a saved password."));
        addSwitch(page,
                  section,
                  check("allowGetDatabaseEntriesRequest"),
                  Text::tr("Let a browser list all items"),
                  Text::tr("A connected browser can read titles and websites, never passwords."));
        finalizeSection(section);
        return section;
    }

    Section SettingsController::addBrowserMatching(CalmPage& page, QWidget* browserWidget)
    {
        auto section = addSection(page, Text::tr("Matching"), "qaflSectionBrowserMatching");
        const auto check = [browserWidget](const char* name) {
            return browserWidget->findChild<QCheckBox*>(QLatin1String(name));
        };
        addSwitch(page,
                  section,
                  check("bestMatchOnly"),
                  Text::tr("Best match only"),
                  Text::tr("Leaves out logins whose website matches less closely."));
        addSwitch(page,
                  section,
                  check("matchUrlScheme"),
                  Text::tr("Keep http and https apart"),
                  Text::tr("A login saved for an https:// address is offered only on https:// pages."));
        addSwitch(page,
                  section,
                  check("searchInAllDatabases"),
                  Text::tr("Search every open vault"),
                  Text::tr("Not only the one in front."));
        addSwitch(page,
                  section,
                  check("allowExpiredCredentials"),
                  Text::tr("Offer expired logins"),
                  Text::tr("The ones whose end date has passed."));
        finalizeSection(section);
        return section;
    }

    Section SettingsController::addBrowserSetup(CalmPage& page, QWidget* browserWidget)
    {
        auto section = addSection(page, Text::tr("Special setups"), "qaflSectionBrowserCustom");
        const auto check = [browserWidget](const char* name) {
            return browserWidget->findChild<QCheckBox*>(QLatin1String(name));
        };
        addSwitch(page,
                  section,
                  check("updateBinaryPath"),
                  Text::tr("Repair the connection at start"),
                  Text::tr("Writes the files that link your browsers to Qafl again each time it starts."));
        addSwitch(page,
                  section,
                  check("allowLocalhostWithPasskeys"),
                  Text::tr("Allow passkeys on localhost"),
                  Text::tr("For people who build websites."));
        addSwitch(page,
                  section,
                  check("supportKphFields"),
                  Text::tr("Send fields named KPH:"),
                  Text::tr("Also fills custom fields whose names begin with KPH:"));
        if (auto* proxy = check("useCustomProxy")) {
            addSwitch(page,
                      section,
                      proxy,
                      Text::tr("Use my own proxy program"),
                      Text::tr("Only if you moved the keepassxc-proxy program somewhere else."));
            if (auto* location = browserWidget->findChild<QLineEdit*>(QStringLiteral("customProxyLocation"))) {
                auto* path = new QWidget(section.card);
                auto* line = new QHBoxLayout(path);
                line->setContentsMargins(0, 0, 0, 0);
                line->setSpacing(Metrics::s(8));
                Qafl::setLtrText(location);
                location->setMinimumWidth(Metrics::s(180));
                location->setAccessibleName(Text::tr("Proxy program location"));
                line->addWidget(location, 1);
                page.tabOrder.append(location);
                if (auto* browse =
                        browserWidget->findChild<QPushButton*>(QStringLiteral("customProxyLocationBrowseButton"))) {
                    browse->setText(Text::tr("Choose…"));
                    line->addWidget(browse);
                    page.tabOrder.append(browse);
                }
                auto* row = addSettingsRow(page,
                                           section,
                                           Text::tr("Where it is"),
                                           Text::tr("The keepassxc-proxy file your browsers start."),
                                           path,
                                           true,
                                           !proxy->isChecked());
                connect(proxy, &QCheckBox::toggled, row, [row](bool on) { setRowShown(row, on); });
            }
        }
#ifndef Q_OS_WIN
        addCustomBrowser(page, section, browserWidget);
#endif
        if (auto* extensionId = browserWidget->findChild<QLineEdit*>(QStringLiteral("customExtensionId"))) {
            if (!extensionId->isHidden()) {
                addLabeledOption(page,
                                 section,
                                 new QLabel(Text::tr("Custom extension ID"), section.card),
                                 extensionId,
                                 Text::tr("For a copy of the extension you built yourself."),
                                 true);
            }
        }
        finalizeSection(section);
        return section;
    }

    void SettingsController::addCustomBrowser(CalmPage& page, Section& section, QWidget* browserWidget)
    {
        auto* custom = browserWidget->findChild<QCheckBox*>(QStringLiteral("customBrowserSupport"));
        if (!custom) {
            return;
        }
        addSwitch(page,
                  section,
                  custom,
                  Text::tr("Use my own browser folder"),
                  Text::tr("For a browser installed somewhere its usual folder can't be found."));
        if (auto* type = browserWidget->findChild<QComboBox*>(QStringLiteral("browserTypeComboBox"))) {
            addLabeledOption(page,
                             section,
                             new QLabel(Text::tr("Browser type"), section.card),
                             type,
                             Text::tr("The browser family the folder belongs to."),
                             false,
                             true);
        }
        if (auto* folder = browserWidget->findChild<QLineEdit*>(QStringLiteral("customBrowserLocation"))) {
            Qafl::setLtrText(folder);
            addLabeledOption(page,
                             section,
                             new QLabel(Text::tr("Profile folder"), section.card),
                             folder,
                             Text::tr("Where that browser keeps its native messaging files."),
                             true,
                             true);
        }
    }
} // namespace Qafl::SettingsPages::detail
