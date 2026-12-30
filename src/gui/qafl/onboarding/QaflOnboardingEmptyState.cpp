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
#include "gui/styles/qafl/QaflEmptyPlace.h"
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
#include <QCoreApplication>
#include <QDir>
#include <QEvent>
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
#include <QVBoxLayout>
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
                layout->setContentsMargins(0, 0, 0, 0);
                m_place = new EmptyPlace(this);
                m_place->findChild<QLabel*>("qaflEmptyPlaceSentence")->setObjectName("qaflEmptyMessage");
                layout->addWidget(m_place);
                m_import = m_place->addMainButton(tr("Bring my passwords"));
                m_create = m_place->addButton(tr("Add one"));
                m_add = m_place->addButton(tr("Add an item"));
                m_clear = m_place->addButton(QCoreApplication::translate("TagModel", "Clear Search"));
                prepare(m_import, "qaflEmptyImport", "actionImport");
                prepare(m_create, "qaflEmptyCreate", "actionEntryNew");
                prepare(m_add, "qaflEmptyAdd", "actionEntryNew");
                prepare(m_clear, "qaflEmptyClearSearch", nullptr);
                connect(m_clear, &QPushButton::clicked, this, [this] {
                    if (auto search = window()->findChild<SearchWidget*>()) {
                        search->clearSearch();
                        m_database->search({});
                        search->focusSearch();
                    }
                });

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
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (event->type() == QEvent::Resize || event->type() == QEvent::Show) {
                    setGeometry(m_view->viewport()->rect());
                    m_refresh.start(0);
                }
                return QWidget::eventFilter(watched, event);
            }

        private:
            void prepare(QPushButton* button, const char* name, const char* actionName)
            {
                button->setObjectName(name);
                button->setCursor(Qt::PointingHandCursor);
                button->setAutoDefault(true); // Enter presses the one that the keyboard is on
                if (actionName) {
                    connect(button, &QPushButton::clicked, this, [this, actionName] {
                        if (auto action = window()->findChild<QAction*>(actionName)) {
                            action->trigger();
                        }
                    });
                }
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

                const QString filtered = Cards::emptyFilterText(m_view);
                const bool search = m_database->isSearchActive();
                const bool noMatches = search && !sidebarSearch && filtered.isEmpty();
                const auto sidebarMessage = Layout::emptySearchText(query, {});
                const auto group = m_database->currentGroup();
                const bool firstRun = filtered.isEmpty() && (!search || query == u"*") && group && !group->isRecycled()
                    && !hasVaultEntries(database->rootGroup(), database->metadata()->recycleBin());
                const bool folder = filtered.isEmpty() && sidebarMessage.isEmpty() && !search && !firstRun;
                const bool deleted = folder && group && (group->isRecycled() || group == database->metadata()->recycleBin());
                m_create->setVisible(firstRun);
                m_import->setVisible(firstRun);
                m_add->setVisible(folder && !deleted);
                m_clear->setVisible(noMatches);
                if (!filtered.isEmpty()) {
                    m_searchBanner->hide();
                    say(filtered);
                } else if (!sidebarMessage.isEmpty()) {
                    say(sidebarMessage);
                } else if (noMatches) {
                    m_searchBanner->hide();
                    m_place->set(tr("No matches for “%1”").arg(query), {});
                } else if (firstRun) {
                    m_place->set(tr("Nothing in the vault yet"),
                                 tr("Bring what you already have, or add your first login. The browser extension can save "
                                    "them for you as you sign in."));
                } else if (deleted) {
                    m_place->set(tr("Nothing in Deleted"), tr("What you delete waits here until you empty the list."));
                } else {
                    m_place->set(tr("This folder is empty"), tr("Drag items here, or add one."));
                }
                setGeometry(m_view->viewport()->rect());
                show();
            }

            // The first sentence is what is so, the rest what to do about it.
            void say(const QString& words)
            {
                const auto end = words.indexOf(QLatin1String(". "));
                m_place->set(end < 0 ? words : words.left(end), end < 0 ? QString() : words.mid(end + 2));
            }

            DatabaseWidget* const m_database;
            EntryView* const m_view;
            QLabel* const m_searchBanner;
            EmptyPlace* m_place = nullptr;
            QPushButton* m_import = nullptr;
            QPushButton* m_create = nullptr;
            QPushButton* m_add = nullptr; // to a folder
            QPushButton* m_clear = nullptr;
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
