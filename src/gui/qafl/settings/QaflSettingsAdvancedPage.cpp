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
#include <QScrollBar>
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
#include <QTableView>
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
    namespace
    {
        // A page that is one long list is as tall as the window lets it be, so that only the list scrolls.
        class FillsThePage final : public QObject
        {
        public:
            FillsThePage(QWidget* list, QScrollArea* page, std::function<int()> above)
                : QObject(list)
                , m_list(list)
                , m_page(page)
                , m_above(std::move(above))
            {
                list->installEventFilter(this);
                page->viewport()->installEventFilter(this);
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                const bool wide = watched == m_page->viewport() && event->type() == QEvent::Resize && m_list->isVisible();
                if (wide || (watched == m_list && event->type() == QEvent::Show)) {
                    const auto around = m_page->widget()->layout()->contentsMargins();
                    const int room = m_page->viewport()->height() - around.top() - around.bottom() - m_above();
                    m_list->setMinimumHeight(qMax(room, Metrics::s(280)));
                }
                return QObject::eventFilter(watched, event);
            }

        private:
            QWidget* const m_list;
            QScrollArea* const m_page;
            const std::function<int()> m_above;
        };
    } // namespace

    void SettingsController::buildAdvancedPage(QWidget* generalWidget,
                                               QWidget* generalContents,
                                               QWidget* securityWidget,
                                               const QVector<DetachedPage>& initialExtras)
    {
        auto page = createScrollPage(m_stack, "qaflSettingsAdvancedScroll", "qaflSettingsAdvancedPage");
        m_advancedHost = page.host;
        m_advancedScroll = page.scroll;

        m_advancedBackBtn = new QPushButton(Text::tr("Back to Advanced"), page.column);
        m_advancedBackBtn->setObjectName(QStringLiteral("qaflAdvancedBackButton"));
        m_advancedBackBtn->setProperty("qaflSettingsBack", QStringLiteral("page"));
        Type::apply(m_advancedBackBtn, Type::captionStrong);
        m_advancedBackBtn->hide();
        connect(m_advancedBackBtn, &QPushButton::clicked, this, [this] {
            showAdvancedSubPage(nullptr, Text::tr("Advanced"));
        });
        page.layout->addWidget(m_advancedBackBtn, 0, Qt::AlignLeading);
        m_advancedTitle = makePageTitle(page, Text::tr("Advanced"));

        CalmPage overview;
        overview.column = new QWidget(page.column);
        overview.column->setObjectName(QStringLiteral("qaflAdvancedSections"));
        overview.layout = new QVBoxLayout(overview.column);
        overview.layout->setContentsMargins(0, 0, 0, 0);
        overview.layout->setSpacing(Metrics::s(SectionSpacing));
        auto* intro = makeCaption(overview.column,
                                  Text::tr("Things most people never need. They are fine as they are."));
        intro->setObjectName(QStringLiteral("qaflAdvancedIntro"));
        m_notInSearch.append(intro);
        overview.layout->addWidget(intro);

        buildPowerSections(overview, generalWidget, generalContents, securityWidget);
        buildAutoTypeSections(overview, generalWidget);
        m_advancedMore = addSection(overview, Text::tr("More"), "qaflSectionAdvancedMore");
        m_advancedMore.widget->hide();
        recordTabOrder(overview.tabOrder);
        m_advancedOverview = overview.column;
        m_advancedLayout = page.layout;
        page.layout->addWidget(overview.column);

        // Every option from the old General and Security tabs now has its own row on a Qafl page.
        // The upstream widgets stay alive (they load and save the settings) but are never shown.
        for (auto* hidden : {generalContents, generalWidget, securityWidget}) {
            if (hidden) {
                hidden->setParent(m_advancedHost);
                hidden->hide();
            }
        }
        // The pages that other parts of the app add (shortcuts, SSH agent, sharing) open from a row each.
        for (const auto& extra : initialExtras) {
            addAdvancedExtra(extra.title, extra.widget);
        }
        registerPage(AdvancedPage, Text::tr("Advanced"), "database-settings", page.scroll);
    }

    void SettingsController::showAdvancedSubPage(QWidget* extra, const QString& heading)
    {
        m_advancedOverview->setVisible(!extra);
        for (const auto& page : std::as_const(m_advancedExtras)) {
            if (page) {
                page->setVisible(page == extra);
            }
        }
        m_advancedBackBtn->setVisible(extra);
        m_advancedTitle->setText(heading);
        m_advancedScroll->verticalScrollBar()->setValue(0);
    }

    void SettingsController::addAdvancedExtra(const QString& title, QWidget* content)
    {
        if (!content || !m_advancedOverview) {
            return;
        }
        m_advancedLayout->addWidget(content);
        content->hide();
        m_advancedExtras.append(content);
        dressExtraPage(content);
        polishUpstreamWidgets(content);
        if (auto* layout = content->layout()) {
            const auto margins = layout->contentsMargins();
            layout->setContentsMargins(0, margins.top(), 0, margins.bottom());
        }

        if (content->findChild<QTableView*>(QString(), Qt::FindDirectChildrenOnly)) {
            new FillsThePage(content, m_advancedScroll, [this] {
                return m_advancedBackBtn->sizeHint().height() + m_advancedTitle->sizeHint().height()
                       + 2 * m_advancedLayout->spacing();
            });
        }

        // These pages come from KeePassXC with a name and no words of their own. The one for shortcuts keeps its
        // class to itself and says only that it is a widget.
        const QHash<QString, QString> known = {
            {QStringLiteral("QWidget"), Text::tr("Choose your own keys for every command.")},
            {QStringLiteral("AgentSettingsWidget"), Text::tr("Keys for servers, from items in your vault.")},
            {QStringLiteral("SettingsWidgetKeeShare"), Text::tr("KeeShare: share a folder with someone through a file.")},
            {QStringLiteral("SettingsWidgetFdoSecrets"), Text::tr("Lets other Linux apps ask Qafl for passwords.")},
        };
        const QHash<QString, QString> icons = {
            {QStringLiteral("QWidget"), QStringLiteral("keyboard-shortcuts")},
            {QStringLiteral("AgentSettingsWidget"), QStringLiteral("utilities-terminal")},
            {QStringLiteral("SettingsWidgetKeeShare"), QStringLiteral("preferences-system-network-sharing")},
            {QStringLiteral("SettingsWidgetFdoSecrets"), QStringLiteral("monitor")},
        };
        const auto kind = QString::fromLatin1(content->metaObject()->className());
        const QHash<QString, QString> names = {
            {QStringLiteral("SettingsWidgetKeeShare"), Text::tr("Shared folders")},
            {QStringLiteral("SettingsWidgetFdoSecrets"), Text::tr("Other Linux apps")},
        };
        const auto name = names.value(kind, title);
        CalmPage none;
        auto* row = addActionRow(
            none, m_advancedMore, "qaflAdvancedMoreRow", icons.value(kind, QStringLiteral("configure")), name, known.value(kind));
        row->setProperty("qaflOpensPage", QVariant::fromValue<QObject*>(content));
        connect(row, &ListRow::clicked, this, [this, content, name] {
            showAdvancedSubPage(content, name);
        });
        m_advancedMore.widget->show();
    }

    void SettingsController::buildAutoTypeSections(CalmPage& page, QWidget* generalWidget)
    {
        if (!autoType()->isAvailable()) {
            auto* unavailable = makeCaption(page.column, Text::tr("Auto-Type does not work on this computer."));
            unavailable->setObjectName(QStringLiteral("qaflAutoTypeUnavailable"));
            page.layout->addWidget(unavailable);
            return;
        }
        const auto check = [=](const char* name) { return findWidget<QCheckBox>(generalWidget, name); };

        auto typing = addSection(page, Text::tr("Auto-Type"), "qaflSectionShortcuts");
        addAutoTypeShortcut(page, typing, generalWidget);
        addSwitch(page,
                  typing,
                  check("autoTypeAskCheckBox"),
                  Text::tr("Ask before typing"),
                  Text::tr("Shows what will be typed, and where."));
        addSwitch(page,
                  typing,
                  check("autoTypeSkipMainWindowConfirmationCheckBox"),
                  Text::tr("But not when I start it from Qafl"),
                  Text::tr("You have already chosen the item there."),
                  true);
        addSwitch(page,
                  typing,
                  check("autoTypeEntryTitleMatchCheckBox"),
                  Text::tr("Find items by their title"),
                  Text::tr("When the window's title has the item's title in it."));
        addSwitch(page,
                  typing,
                  check("autoTypeEntryURLMatchCheckBox"),
                  Text::tr("Find items by their website"),
                  Text::tr("When the window's title has the website in it."));
        addSwitch(page,
                  typing,
                  check("autoTypeHideExpiredEntryCheckBox"),
                  Text::tr("Leave out expired items"),
                  Text::tr("The ones whose end date has passed."));
        addSwitch(page,
                  typing,
                  check("autoTypeRelockDatabaseCheckBox"),
                  Text::tr("Lock again afterwards"),
                  Text::tr("If the vault was opened only to type."));
        finalizeSection(typing);

        auto timing = addSection(page, Text::tr("Auto-Type's pace"), "qaflSectionAutoTypeTiming");
        const auto addNumber = [&](const char* name, const QString& title, const QString& text) {
            addLabeledOption(page, timing, new QLabel(title, timing.card), findWidget<QSpinBox>(generalWidget, name), text);
        };
        addNumber("autoTypeStartDelaySpinBox",
                  Text::tr("Wait before typing"),
                  Text::tr("Time for the other window to come to the front."));
        addNumber("autoTypeDelaySpinBox",
                  Text::tr("Wait between keys"),
                  Text::tr("Longer for programs that miss letters."));
        addNumber("autoTypeRetypeTimeSpinBox",
                  Text::tr("Remember the last item"),
                  Text::tr("Pressing the shortcut again within this time types the same item."));
        finalizeSection(timing);

        auto portals = addSection(page, Text::tr("Desktop portals"), "qaflSectionAutoTypePortals");
        addSwitch(page,
                  portals,
                  check("autoTypePreferDesktopPortalsCheckBox"),
                  Text::tr("Type through the desktop portal"),
                  Text::tr("For Wayland. Still an experiment."));
        addSwitch(page,
                  portals,
                  check("autoTypeDesktopPortalPersistConnectionCheckBox"),
                  Text::tr("Keep the portal open"),
                  Text::tr("So that the desktop does not ask each time."));
        addSwitch(page,
                  portals,
                  check("autoTypeDesktopPortalUseClipboardCheckBox"),
                  Text::tr("Clipboard through the portal"),
                  Text::tr("Only while Auto-Type works."));
        addLabeledOption(page,
                         portals,
                         new QLabel(Text::tr("Remember the permission"), portals.card),
                         findWidget<QComboBox>(generalWidget, "autoTypeDesktopPortalPersistModeComboBox"),
                         Text::tr("How long the desktop lets Qafl type without asking."));
        finalizeSection(portals);
    }

    void SettingsController::addAutoTypeShortcut(CalmPage& page, Section& section, QWidget* generalWidget)
    {
        const auto text = Text::tr("Types your username and password into the window you were in, from any app.");
        m_shortcutWidget = findWidget<QLineEdit>(generalWidget, "autoTypeShortcutWidget");
        auto* host = new QWidget(section.card);
        auto* line = new QHBoxLayout(host);
        line->setContentsMargins(0, 0, 0, 0);
        if (m_shortcutWidget) {
            m_shortcutWidget->setLayoutDirection(Qt::LeftToRight);
            m_shortcutWidget->setMinimumWidth(Metrics::s(170));
            m_shortcutWidget->setPlaceholderText(Text::tr("Press the keys"));
            m_shortcutWidget->setAccessibleName(Text::tr("Global shortcut"));
            m_shortcutWidget->setAccessibleDescription(text);
            line->addWidget(m_shortcutWidget);
            page.tabOrder.append(m_shortcutWidget);
        }
        // Where the desktop itself keeps the shortcuts, this shows the one it chose and opens its settings.
        if (auto* chosenOutside = findWidget<QWidget>(generalWidget, "autoTypeShortcutConfigureWidget")) {
            if (auto* chosen = findWidget<QLabel>(generalWidget, "autoTypeShortcutConfigureLabel")) {
                chosen->setLayoutDirection(Qt::LeftToRight);
            }
            m_shortcutConfigureButton = findWidget<QPushButton>(generalWidget, "autoTypeShortcutConfigureButton");
            if (m_shortcutConfigureButton) {
                m_shortcutConfigureButton->setAccessibleDescription(text);
                page.tabOrder.append(m_shortcutConfigureButton);
            }
            line->addWidget(chosenOutside);
        }
        addSettingsRow(page, section, Text::tr("Global shortcut"), text, host);
    }
} // namespace Qafl::SettingsPages::detail
