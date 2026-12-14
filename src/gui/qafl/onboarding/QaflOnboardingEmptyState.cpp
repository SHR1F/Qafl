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

#include "config-keepassx.h"
#include "gui/qafl/onboarding/QaflOnboarding.h"
#include "gui/qafl/onboarding/QaflOnboarding_p.h"
#include "gui/styles/qafl/QaflMetrics.h"

#include "gui/styles/qafl/QaflIcons.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/styles/qafl/QaflCards.h"
#include "gui/qafl/shell/QaflLayout.h"
#include "gui/styles/qafl/QaflMotion.h"
#ifdef KPXC_FEATURE_NETWORK
#include "gui/qafl/vault/QaflOpenFromCloud.h"
#include "cloud/CloudSyncManager.h"
#endif
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/styles/qafl/QaflType.h"
#include "ui_DatabaseOpenWidget.h"

#include "core/Config.h"
#include "core/Database.h"
#include "core/Group.h"
#include "core/Metadata.h"
#include "gui/DatabaseOpenWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/Icons.h"
#include "gui/SearchWidget.h"
#include "gui/WelcomeWidget.h"
#include "gui/entry/EntryView.h"
#ifndef Q_OS_WIN
#include "gui/osutils/OSUtils.h"
#endif

#include <QAbstractNativeEventFilter>
#include <QAction>
#include <QDir>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QGuiApplication>
#include <QInputMethod>
#include <QKeyEvent>
#include <QLocale>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPointer>
#include <QResizeEvent>
#include <QScrollArea>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QToolButton>
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

#include <algorithm>
#include <cmath>
#include <iterator>

namespace Qafl
{
    using namespace detail;

    namespace
    {
        bool hasVaultEntries(const Group* group, const Group* recycleBin)
        {
            if (!group || group == recycleBin) {
                return false;
            }
            if (!group->entries().isEmpty()) {
                return true;
            }
            const auto children = group->children();
            return std::any_of(children.cbegin(), children.cend(), [recycleBin](const Group* child) {
                return hasVaultEntries(child, recycleBin);
            });
        }

        class EmptyState : public QWidget
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::EmptyState)

        public:
            EmptyState(DatabaseWidget* database, EntryView* view, QLabel* searchBanner)
                : QWidget(view->viewport())
                , m_database(database)
                , m_view(view)
                , m_searchBanner(searchBanner)
            {
                setObjectName("qaflEmptyState");
                hide();
                auto layout = new QVBoxLayout(this);
                layout->setContentsMargins(Metrics::margins(16, 6));
                layout->setSpacing(Metrics::s(Metrics::Space2));
                layout->addStretch();
                m_icon = new QLabel(this);
                m_icon->setPixmap(icons()->icon("document-new").pixmap(Metrics::size(32, 32), devicePixelRatioF()));
                layout->addWidget(m_icon, 0, Qt::AlignHCenter);
                m_title = plainLabel(tr("Your vault is empty"), true);
                m_title->setObjectName("qaflEmptyTitle");
                m_title->setAlignment(Qt::AlignCenter);
                Type::apply(m_title, Type::title);
                layout->addWidget(m_title);
                m_message = plainLabel({}, true);
                m_message->setObjectName("qaflEmptyMessage");
                m_message->setAlignment(Qt::AlignCenter);
                m_message->setProperty("qaflSecondary", true);
                layout->addWidget(m_message, 0, Qt::AlignHCenter);
                m_create = addAction(layout, tr("Add your first login"), "qaflEmptyCreate", "actionEntryNew");
                m_create->setDefault(true);
                m_import = addAction(layout, tr("Import from another app"), "qaflEmptyImport", "actionImport");
                m_import->setProperty("qaflLinkButton", true);
                QWidget::setTabOrder(m_create, m_import);
                m_clear = new PageButton(QCoreApplication::translate("TagModel", "Clear Search"), this);
                m_clear->setObjectName("qaflEmptyClearSearch");
                m_clear->setMinimumHeight(Metrics::s(40));
                layout->addWidget(m_clear, 0, Qt::AlignHCenter);
                connect(m_clear, &QPushButton::clicked, this, [this] {
                    if (auto search = window()->findChild<SearchWidget*>()) {
                        search->clearSearch();
                        m_database->search({});
                        search->focusSearch();
                    }
                });
                layout->addStretch();

                m_refresh.setSingleShot(true);
                connect(&m_refresh, &QTimer::timeout, this, &EmptyState::refresh);
                auto schedule = [this] { m_refresh.start(0); };
                auto entries = view->findChild<EntryModel*>();
                connect(entries, &QAbstractItemModel::modelReset, this, schedule);
                connect(entries, &QAbstractItemModel::rowsInserted, this, schedule);
                connect(entries, &QAbstractItemModel::rowsRemoved, this, schedule);
                connect(database, &DatabaseWidget::searchModeActivated, this, schedule);
                connect(database, &DatabaseWidget::listModeActivated, this, schedule);
                connect(database, &DatabaseWidget::currentModeChanged, this, schedule);
                connect(database, &DatabaseWidget::entrySelectionChanged, this, schedule);
                connect(&Settings::changes(), &Settings::Changes::listStyleChanged, this, schedule);
                view->viewport()->installEventFilter(this);
                schedule();
            }

        protected:
            void changeEvent(QEvent* event) override
            {
                QWidget::changeEvent(event);
                if (m_icon && (event->type() == QEvent::PaletteChange || event->type() == QEvent::StyleChange)) {
                    m_icon->setPixmap(icons()->icon("document-new").pixmap(Metrics::size(32, 32), devicePixelRatioF()));
                }
            }

            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (event->type() == QEvent::Resize || event->type() == QEvent::Show) {
                    setGeometry(m_view->viewport()->rect());
                    m_refresh.start(0);
                }
                return QWidget::eventFilter(watched, event);
            }

        private:
            PageButton* addAction(QVBoxLayout* layout, const QString& title, const char* name, const char* actionName)
            {
                auto button = new PageButton(title, this);
                button->setObjectName(name);
                button->setMinimumHeight(Metrics::s(40));
                button->setCursor(Qt::PointingHandCursor);
                connect(button, &QPushButton::clicked, this, [this, actionName] {
                    if (auto action = window()->findChild<QAction*>(actionName)) {
                        action->trigger();
                    }
                });
                layout->addWidget(button, 0, Qt::AlignHCenter);
                return button;
            }

            void refresh()
            {
                const auto database = m_database->database();
                if (m_observed != database.data()) {
                    disconnect(m_databaseChanged);
                    m_observed = database.data();
                    if (database) {
                        m_databaseChanged = connect(database.data(), &Database::modified, this, [this] {
                            m_refresh.start(0);
                        });
                    }
                }
                const auto query = m_database->getCurrentSearch();
                const bool sidebarSearch = Layout::isSidebarQuery(query);
                if (!database || !m_database->isEntryViewActive() || Cards::entryCount(m_view) != 0
                    || (!sidebarSearch && !Cards::isEntryListActive(m_view))) {
                    hide();
                    return;
                }

                const bool typeFiltered = Cards::activeTypeFilter(m_view) != nullptr;
                const bool search = m_database->isSearchActive();
                const bool noMatches = search && !sidebarSearch && !typeFiltered;
                const auto sidebarMessage = Layout::emptySearchText(query, {});
                const auto group = m_database->currentGroup();
                const bool firstRun = !typeFiltered && (!search || query == u"*") && group && !group->isRecycled()
                    && !hasVaultEntries(database->rootGroup(), database->metadata()->recycleBin());
                m_icon->setVisible(firstRun);
                m_title->setVisible(firstRun);
                m_create->setVisible(firstRun);
                m_import->setVisible(firstRun);
                m_clear->setVisible(noMatches);
                if (typeFiltered) {
                    m_searchBanner->hide();
                    m_message->setText(tr("No items of this type"));
                } else if (!sidebarMessage.isEmpty()) {
                    m_message->setText(sidebarMessage);
                } else if (search && !sidebarSearch) {
                    m_searchBanner->hide();
                    m_message->setText(tr("No matches for “%1”").arg(query));
                } else if (firstRun) {
                    m_message->setText(tr("Add your first login. It stays encrypted on this computer."));
                } else {
                    m_message->setText(tr("No items in this group"));
                }
                setGeometry(m_view->viewport()->rect());
                fitMessage();
                show();
            }

            // Keep longer messages to a readable line length, wrapped and fully shown, instead of
            // one line across the whole list.
            void fitMessage()
            {
                const auto margins = layout()->contentsMargins();
                const int available = (std::max)(Metrics::s(120), width() - margins.left() - margins.right());
                const int width = (std::min)(available, Metrics::s(440));
                m_message->setFixedWidth(width);
                m_message->setFixedHeight(m_message->heightForWidth(width));
            }

            DatabaseWidget* const m_database;
            EntryView* const m_view;
            QLabel* const m_searchBanner;
            QLabel* m_icon = nullptr;
            QLabel* m_title;
            QLabel* m_message;
            PageButton* m_create;
            PageButton* m_import;
            PageButton* m_clear;
            QPointer<Database> m_observed;
            QMetaObject::Connection m_databaseChanged;
            QTimer m_refresh;
        };
    } // namespace

    namespace Onboarding
    {
        void installEmptyState(DatabaseWidget* database, EntryView* view, QLabel* searchBanner)
        {
            new EmptyState(database, view, searchBanner);
        }
    } // namespace Onboarding
} // namespace Qafl
