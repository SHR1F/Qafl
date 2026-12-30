/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef QAFL_SAFETYLIST_H
#define QAFL_SAFETYLIST_H

#include "gui/qafl/safety/QaflWatchtower.h"

#include <QListView>

namespace Qafl::Watchtower
{
    enum class RowAction
    {
        Change, // the guided change of the password
        AddCode,
        UseHttps,
        Open,
        SecurityPage,
        LeaveOut,
        CheckAgain, // takes an item back in
    };

    QString actionText(RowAction action);
    // The one step a row offers: it is on the row's button and on the Space key.
    RowAction mainAction(Category category, const Item& item);
    QUrl securityPage(const Entry* entry);

    class IssueModel;

    // The items of one check as segmented rows, each with its reason and the one step that helps. A click or Enter
    // opens the item, Delete leaves it out. Only the rows on screen exist, so 5,000 of them are as quick as five.
    class IssueList : public QListView
    {
        Q_OBJECT

    public:
        explicit IssueList(QWidget* parent = nullptr);

        // Several categories stand one after the other, the first one with the first button filled.
        void setItems(const Report* report, const QList<Category>& categories, const QWeakPointer<Database>& database);
        int itemCount() const;
        // The button of a row as it is painted, for the pointer and the tests.
        QRect buttonRect(const QModelIndex& index) const;
        QRect moreRect(const QModelIndex& index) const;
        // The height that shows every row, up to a number of them.
        int heightFor(int rows) const;

    signals:
        void acted(Entry* entry, Qafl::Watchtower::RowAction action);

    protected:
        void mouseMoveEvent(QMouseEvent* event) override;
        void mousePressEvent(QMouseEvent* event) override;
        void mouseReleaseEvent(QMouseEvent* event) override;
        void mouseDoubleClickEvent(QMouseEvent* event) override;
        void keyPressEvent(QKeyEvent* event) override;
        void focusInEvent(QFocusEvent* event) override;
        void contextMenuEvent(QContextMenuEvent* event) override;
        bool viewportEvent(QEvent* event) override;

    private:
        enum class Part
        {
            Nothing,
            Row,
            Button,
            More,
        };

        Part partAt(const QPoint& position, const QModelIndex& index) const;
        void act(const QModelIndex& index, RowAction action);
        void showMenu(const QModelIndex& index, const QPoint& position);
        void light(const QModelIndex& index, Part part);
        void refresh();

        friend class IssueDelegate;

        IssueModel* m_model;
        QPersistentModelIndex m_lit;
        Part m_litPart = Part::Nothing;
        QPersistentModelIndex m_pressed;
        Part m_pressedPart = Part::Nothing;
    };
} // namespace Qafl::Watchtower

#endif // QAFL_SAFETYLIST_H
