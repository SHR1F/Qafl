/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-3.0-or-later
 */

#include "gui/qafl/shell/QaflUndo.h"

#include "core/Database.h"
#include "core/Entry.h"
#include "core/Group.h"
#include "gui/DatabaseTabWidget.h"
#include "gui/DatabaseWidget.h"
#include "gui/entry/EntryView.h"
#include "gui/group/GroupView.h"
#include "gui/qafl/entry/QaflEdit.h"
#include "gui/qafl/shell/QaflIsland.h"
#include "gui/qafl/shell/QaflLayout.h"
#include "gui/styles/qafl/QaflMotion.h"
#include "gui/styles/qafl/QaflPalette.h"

#include <QAction>
#include <QCoreApplication>
#include <QTimer>

#include <algorithm>

namespace Qafl::Undo
{
    using Shell::Island;

    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::Undo)
        };

        constexpr int StayMs = 10000;

        // The one thing that can be taken back right now. It lives in the window, so Ctrl+Z works wherever the
        // keyboard is; a text field that has something of its own to undo comes first.
        class Offer final : public QObject
        {
        public:
            Offer(QWidget* window,
                  Island* island,
                  DatabaseWidget* vault,
                  const QString& what,
                  std::function<void()> back)
                : QObject(window)
                , m_window(window)
                , m_island(island)
                , m_keys(new QAction(Text::tr("Undo"), window))
                , m_back(std::move(back))
            {
                setObjectName(QStringLiteral("qaflUndo"));
                m_keys->setObjectName(QStringLiteral("qaflUndoAction"));
                m_keys->setShortcut(QKeySequence::Undo);
                m_window->addAction(m_keys);
                connect(m_keys, &QAction::triggered, this, &Offer::take);
                connect(vault, &DatabaseWidget::databaseLockRequested, this, &Offer::end);
                connect(vault, &DatabaseWidget::databaseReplaced, this, &Offer::end);
                connect(vault, &QObject::destroyed, this, &Offer::end);
                if (auto* tabs = window->findChild<DatabaseTabWidget*>(QStringLiteral("tabWidget"))) {
                    connect(tabs, &DatabaseTabWidget::activeDatabaseChanged, this, &Offer::end);
                }

                Island::Message message;
                message.kind = Island::Kind::Undo;
                message.text = what;
                message.actionText = Text::tr("Undo");
                message.action = [offer = QPointer<Offer>(this)] {
                    if (offer) {
                        offer->take();
                    }
                };
                message.stayMs = StayMs;
                island->say(message);
                QTimer::singleShot(StayMs, this, &Offer::end);
            }

            ~Offer() override
            {
                delete m_keys;
            }

            void end()
            {
                if (m_ended) {
                    return;
                }
                m_ended = true;
                m_keys->setEnabled(false);
                if (m_island) {
                    m_island->quiet(Island::Kind::Undo);
                }
                deleteLater();
            }

        private:
            void take()
            {
                if (m_ended) {
                    return;
                }
                const auto back = std::move(m_back);
                const auto island = m_island;
                end();
                back();
                if (island) {
                    Island::Message message;
                    message.kind = Island::Kind::Undo;
                    message.text = Text::tr("Put back");
                    message.stayMs = 1800;
                    island->say(message);
                }
            }

            QWidget* const m_window;
            const QPointer<Island> m_island;
            const QPointer<QAction> m_keys;
            std::function<void()> m_back;
            bool m_ended = false;
        };
    } // namespace

    void offer(QWidget* where, const QString& what, std::function<void()> back)
    {
        auto* window = where ? where->window() : nullptr;
        if (!window) {
            return;
        }
        DatabaseWidget* vault = nullptr;
        for (auto* widget = where; widget && !vault; widget = widget->parentWidget()) {
            vault = qobject_cast<DatabaseWidget*>(widget);
        }
        if (auto* before = dynamic_cast<Offer*>(
                window->findChild<QObject*>(QStringLiteral("qaflUndo"), Qt::FindDirectChildrenOnly))) {
            before->end();
        }
        auto* island = window->findChild<Island*>(QStringLiteral("qaflIsland"));
        if (vault && island && island->isVisible() && isActive()) {
            new Offer(window, island, vault, what, std::move(back));
            return;
        }
        // Without the top bar, a line at the edge of the window says it.
        if (auto* line = Motion::showActionToast(where, what, Text::tr("Undo"), std::move(back)); line && vault) {
            QObject::connect(vault, &DatabaseWidget::databaseLocked, line, &QWidget::close);
            QObject::connect(vault, &DatabaseWidget::databaseReplaced, line, &QWidget::close);
        }
    }

    void offerItems(DatabaseWidget* vault, const QList<QPointer<Entry>>& moved)
    {
        QList<QPointer<Entry>> items;
        std::copy_if(moved.cbegin(), moved.cend(), std::back_inserter(items), [](const QPointer<Entry>& entry) {
            return entry && entry->isRecycled();
        });
        if (items.isEmpty() || vault->isLocked()) {
            return;
        }
        const auto what = items.size() == 1 ? Text::tr("Moved to Deleted")
                                            : Text::tr("%n moved to Deleted", nullptr, int(items.size()));
        offer(vault, what, [vault = QPointer<DatabaseWidget>(vault), items] {
            for (const auto& entry : items) {
                Layout::restoreRecycledEntry(vault, entry);
            }
            // The item is the chosen one again, as it was before, unless something is being written.
            const auto first = items.first();
            if (vault && first && !Edit::isEditing(vault) && vault->entryView()->indexFromEntry(first).isValid()) {
                vault->entryView()->setCurrentEntry(first);
            }
        });
    }

    void offerFolder(DatabaseWidget* vault, Group* folder, Group* parent, int place)
    {
        offer(vault,
              Text::tr("Moved to Deleted"),
              [vault = QPointer<DatabaseWidget>(vault),
               folder = QPointer<Group>(folder),
               parent = QPointer<Group>(parent),
               place] {
                  if (!vault || !folder || !folder->isRecycled()) {
                      return;
                  }
                  auto* home = parent && !parent->isRecycled() ? parent.data() : vault->database()->rootGroup();
                  folder->setParent(home, std::min(place, int(home->children().size())));
                  if (!Edit::isEditing(vault)) {
                      vault->groupView()->setCurrentGroup(folder);
                  }
              });
    }
} // namespace Qafl::Undo
