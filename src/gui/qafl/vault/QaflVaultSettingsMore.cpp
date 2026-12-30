/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

// The rest of a vault's settings: the browsers it is connected to, its icons, commands and sharing.

#include "gui/qafl/settings/QaflSettingsPages_p.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/qafl/vault/QaflVaultSettings_p.h"
#include "gui/styles/qafl/QaflIcons.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflRows.h"
#include "gui/styles/qafl/QaflType.h"

#include "config-keepassx.h"
#ifdef KPXC_FEATURE_BROWSER
#include "browser/BrowserSettings.h"
#endif
#ifdef KPXC_FEATURE_FDOSECRETS
#include "fdosecrets/FdoSecretsSettings.h"
#endif
#include "gui/dbsettings/DatabaseSettingsDialog.h"

#include <QCoreApplication>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QItemSelectionModel>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QTableView>
#include <QTreeView>
#include <QVBoxLayout>

namespace Qafl::VaultSettings
{
    using namespace SettingsPages;

    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::VaultSettings)
        };

        // A block of KeePassXC's own under a row, with room around it.
        QVBoxLayout* framed(QWidget* host)
        {
            auto* lines = new QVBoxLayout(host);
            lines->setContentsMargins(Metrics::margins(RowPadding, 12));
            lines->setSpacing(Metrics::s(Metrics::Space3));
            return lines;
        }

        ListRow* addWords(CalmPage& page, Section& section, const char* name, const QString& icon, const QString& title, const QString& detail)
        {
            auto* row = addActionRow(page, section, name, icon, title, detail);
            row->setEnd(ListRow::End::Nothing);
            row->setPressable(false);
            return row;
        }
    } // namespace

    void Controller::buildMorePage(QWidget* browser, QWidget* icons, QWidget* commands, QWidget* sharing, QWidget* secretService)
    {
        auto page = createScrollPage(m_stack, "qaflVaultMaintenanceScroll", "qaflVaultMaintenancePage");
        m_moreScroll = page.scroll;
        detail::makePageTitle(page, Text::tr("Advanced"));
        if (browser) {
            addBrowsers(page, browser);
        }
        if (icons) {
            addIcons(page, icons);
        }
        if (sharing) {
            addSharing(page, sharing, secretService);
        }
        if (commands) {
            addCommands(page, commands);
        }
        registerPage(Text::tr("Advanced"), "database-settings", page);
    }

    void Controller::addBrowsers(CalmPage& page, QWidget* browser)
    {
        m_browserPage = browser;
        m_browserKeys = browser->findChild<QTableView*>(QStringLiteral("customDataTable"));
        m_browsers = addSection(page, Text::tr("Browsers"), "qaflVaultSectionBrowsers");
        const auto act = [&](const char* name, const char* original, const QString& icon, const QString& title, const QString& detail) {
            auto* row = addActionRow(page, m_browsers, name, icon, title, detail);
            auto* button = browser->findChild<QPushButton*>(QLatin1String(original));
            connect(row, &QAbstractButton::clicked, button, &QPushButton::click);
            return row;
        };
        act("qaflVaultForgetSites",
            "removeStoredPermissions",
            QStringLiteral("edit-clear-history"),
            Text::tr("Forget what websites may use"),
            Text::tr("Qafl asks again the next time a website wants a login."));
        act("qaflVaultNewId",
            "refreshDatabaseID",
            QStringLiteral("edit-copy"),
            Text::tr("This vault is a copy of another"),
            Text::tr("Gives it an identity of its own, when a browser mixes the two up."));
        finalizeSection(m_browsers);
        connect(m_browserKeys->model(), &QAbstractItemModel::modelReset, this, &Controller::listConnections, Qt::QueuedConnection);
        connect(m_browserKeys->model(), &QAbstractItemModel::rowsInserted, this, &Controller::listConnections, Qt::QueuedConnection);
        browser->hide();
    }

    // What is connected to this vault now: one row for each browser that has a key to it, above the actions.
    void Controller::listConnections()
    {
#ifdef KPXC_FEATURE_FDOSECRETS
        if (m_secretService) {
            const bool on = FdoSecrets::settings()->isEnabled();
            setRowShown(m_secretService, on);
            m_secretService->setChecked(on && m_secretService->isChecked());
        }
#endif
        if (!m_browserKeys) {
            return;
        }
#ifdef KPXC_FEATURE_BROWSER
        // With filling off nothing here does anything.
        m_browsers.widget->setVisible(browserSettings()->isEnabled());
#endif
        for (auto* row : std::as_const(m_browserRows)) {
            row->hide();
            row->deleteLater();
        }
        m_browserRows.clear();
        const auto* model = m_browserKeys->model();
        for (int i = model->rowCount() - 1; i >= 0; --i) {
            const auto name = model->index(i, 0).data().toString();
            const auto since = model->index(i, 2).data().toString();
            auto* row = new ListRow(m_browsers.card);
            row->setObjectName(QStringLiteral("qaflVaultBrowser"));
            row->setGlyph(QStringLiteral("internet-web-browser"));
            row->setPressable(false);
            row->setWords(name, since.isEmpty() ? QString() : Text::tr("Connected %1").arg(since));
            auto* disconnectButton = new QPushButton(Text::tr("Disconnect"), row);
            disconnectButton->setAccessibleName(QStringLiteral("%1: %2").arg(disconnectButton->text(), name));
            disconnectButton->setAutoDefault(false);
            row->setControl(disconnectButton);
            connect(disconnectButton, &QPushButton::clicked, this, [this, name] {
                const auto found = m_browserKeys->model()->match(m_browserKeys->model()->index(0, 0), Qt::DisplayRole, name, 1, Qt::MatchExactly);
                if (!found.isEmpty()) {
                    m_browserKeys->setCurrentIndex(found.first());
                    m_browserPage->findChild<QPushButton*>(QStringLiteral("removeCustomDataButton"))->click();
                }
            });
            m_browsers.optionsLayout->insertWidget(0, row);
            m_browserRows.append(row);
            row->show();
            if (m_browsers.optionsLayout->count() > 1) {
                auto* gap = new RowGap(m_browsers.card);
                m_browsers.optionsLayout->insertWidget(1, gap);
                m_browserRows.append(gap);
                gap->show();
            }
        }
    }

    void Controller::addIcons(CalmPage& page, QWidget* icons)
    {
        auto section = addSection(page, Text::tr("Icons"), "qaflVaultSectionCustomIcons");
        auto* none = addWords(page,
                              section,
                              "qaflVaultNoIcons",
                              QStringLiteral("preferences-desktop-icons"),
                              Text::tr("No pictures of its own"),
                              Text::tr("Icons that you add to items and folders are kept here."));
        auto* view = icons->findChild<QListView*>(QStringLiteral("customIconsView"));
        auto* host = new QWidget(section.card);
        auto* lines = framed(host);
        view->setMinimumHeight(Metrics::s(120));
        view->setMaximumHeight(Metrics::s(220));
        view->setAccessibleName(Text::tr("Icons"));
        view->setAccessibleDescription(Text::tr("Choose the ones to delete."));
        lines->addWidget(view);
        page.tabOrder.append(view);
        auto* line = new QHBoxLayout;
        line->setSpacing(Metrics::s(Metrics::Space2));
        const auto add = [&](const char* name, const QString& words, const QString& detail) {
            auto* button = icons->findChild<QPushButton*>(QLatin1String(name));
            button->setText(words);
            button->setToolTip({});
            button->setAccessibleName(words);
            button->setAccessibleDescription(detail);
            button->setAutoDefault(false);
            line->addWidget(button);
            page.tabOrder.append(button);
        };
        add("deleteButton", Text::tr("Delete"), Text::tr("Deletes the chosen icons from this vault."));
        add("purgeButton", Text::tr("Delete the unused ones"), Text::tr("Deletes icons that no item and no folder has."));
        line->addStretch(1);
        lines->addLayout(line);
        detail::addOptionRow(section, host, false);
        finalizeSection(section);
        polishUpstreamWidgets(host);
        icons->hide();

        const auto show = [none, host, view] {
            const bool any = view->model()->rowCount() > 0;
            setRowShown(none, !any);
            setRowShown(host, any);
        };
        show();
        connect(view->model(), &QAbstractItemModel::modelReset, host, show);
        connect(view->model(), &QAbstractItemModel::rowsRemoved, host, show);
        connect(view->model(), &QAbstractItemModel::rowsInserted, host, show);
    }

    ListRow* Controller::addFolded(CalmPage& page,
                                   Section& section,
                                   const char* name,
                                   const QString& icon,
                                   const QString& title,
                                   const QString& detail,
                                   QWidget* content)
    {
        auto* row = addActionRow(page, section, name, icon, title, detail);
        row->setEnd(ListRow::End::Unfold);
        row->setCheckable(true);
        auto* host = new QWidget(section.card);
        framed(host)->addWidget(content);
        content->setMinimumWidth(0);
        content->show();
        polishUpstreamWidgets(content);
        if (auto* lines = content->layout()) {
            lines->setContentsMargins(0, 0, 0, 0);
        }
        detail::addOptionRow(section, host, false, true);
        host->hide();
        connect(row, &ListRow::toggled, host, [host](bool open) { setRowShown(host, open); });
        return row;
    }

    void Controller::addSharing(CalmPage& page, QWidget* sharing, QWidget* secretService)
    {
        auto section = addSection(page, Text::tr("Sharing"), "qaflVaultSectionKeeShare");
        auto* table = sharing->findChild<QTableView*>(QStringLiteral("sharedGroupsView"));
        table->setMinimumHeight(Metrics::s(110));
        table->setMaximumHeight(Metrics::s(200));
        table->setShowGrid(false);
        table->setAccessibleName(Text::tr("Shared folders"));
        auto* none = addWords(page,
                              section,
                              "qaflVaultNoSharing",
                              QStringLiteral("preferences-system-network-sharing"),
                              Text::tr("No shared folders"),
                              Text::tr("You share a folder with someone in the folder's own settings."));
        auto* shared = addFolded(page,
                                 section,
                                 "qaflVaultSharing",
                                 QStringLiteral("preferences-system-network-sharing"),
                                 Text::tr("Shared folders"),
                                 Text::tr("The folders of this vault that you share through a file."),
                                 sharing);
        page.tabOrder.append(table);
        const auto show = [none, shared, table] {
            const bool any = table->model() && table->model()->rowCount() > 0;
            setRowShown(none, !any);
            setRowShown(shared, any);
            if (!any) {
                shared->setChecked(false);
            }
        };
        show();
        connect(table->model(), &QAbstractItemModel::modelReset, shared, show);
        connect(table->model(), &QAbstractItemModel::rowsInserted, shared, show);
        connect(table->model(), &QAbstractItemModel::rowsRemoved, shared, show);
        if (secretService) {
            m_secretService = addFolded(page,
                      section,
                      "qaflVaultSecretService",
                      QStringLiteral("utilities-terminal"),
                      Text::tr("Other Linux apps"),
                      Text::tr("Which folder they may take passwords from."),
                      secretService);
            if (auto* folders = secretService->findChild<QTreeView*>(QStringLiteral("selectGroup"))) {
                folders->setMinimumHeight(Metrics::s(110));
                folders->setMaximumHeight(Metrics::s(200));
            }
        }
        finalizeSection(section);
    }

    void Controller::addCommands(CalmPage& page, QWidget* commands)
    {
        m_commandsPage = commands;
        auto section = addSection(page, Text::tr("Sync with commands"), "qaflVaultSectionRemoteSync");
        m_commands = addFolded(page,
                               section,
                               "qaflVaultCommands",
                               QStringLiteral("utilities-terminal"),
                               Text::tr("Commands of your own"),
                               Text::tr("Programs such as scp that fetch this vault and send it back."),
                               commands);
        for (const auto* name : {"downloadCommand", "uploadCommand"}) {
            if (auto* edit = commands->findChild<QLineEdit*>(QLatin1String(name))) {
                setLtrText(edit);
            }
        }
        for (auto* edit : commands->findChildren<QPlainTextEdit*>()) {
            edit->setLayoutDirection(Qt::LeftToRight);
            edit->setMinimumHeight(Metrics::s(88));
            edit->setMaximumHeight(Metrics::s(140));
        }
        if (auto* list = commands->findChild<QListWidget*>(QStringLiteral("settingsListWidget"))) {
            list->setMinimumHeight(Metrics::s(96));
            list->setMaximumHeight(Metrics::s(160));
        }
        const auto name = [commands](const char* object, const QString& words) {
            if (auto* control = commands->findChild<QWidget*>(QLatin1String(object)); control && control->accessibleName().isEmpty()) {
                control->setAccessibleName(words);
            }
        };
        name("nameLineEdit", Text::tr("Name of the command"));
        name("downloadTimeoutSec", Text::tr("How long fetching may take"));
        name("uploadTimeoutSec", Text::tr("How long sending may take"));
        finalizeSection(section);
    }

    void Controller::showCommands()
    {
        buildPages();
        m_dialog->setCurrentPage(MorePage);
        if (m_commands) {
            m_commands->setChecked(true);
            QMetaObject::invokeMethod(
                this, [this] { m_moreScroll->ensureWidgetVisible(m_commands, 0, Metrics::s(40)); }, Qt::QueuedConnection);
        }
    }
} // namespace Qafl::VaultSettings
