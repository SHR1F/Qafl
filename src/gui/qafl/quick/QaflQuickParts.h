/*
 *  Copyright (C) 2026 Qafl contributors
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 2 or (at your option)
 *  version 3 of the License.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#ifndef QAFL_QUICKPARTS_H
#define QAFL_QUICKPARTS_H

#include "core/Entry.h"

#include <QIcon>
#include <QListView>
#include <QPointer>
#include <QPushButton>
#include <QStyledItemDelegate>
#include <QWidget>

#include <functional>

class QVariantAnimation;

// What Quick Access is made of. The window that holds them is QaflQuickAccess.
namespace Qafl::Quick
{
    struct Row
    {
        enum class Kind
        {
            Item,
            Note, // why the results are not for the text as it stands
            Nothing, // nothing was found, or there is nothing to look in
            Command
        };

        Kind kind = Kind::Item;
        QString title;
        QString username;
        QString host;
        QString detail; // the sentence under a title that says nothing was found
        QList<int> highlights;
        QPointer<Entry> entry;
        QString sequence; // what filling types
        QIcon icon;
        std::function<void()> run; // a command
        bool pickable() const
        {
            return kind == Kind::Item || kind == Kind::Command;
        }
    };

    // The results. Rows are painted, so a keystroke changes the data and builds nothing.
    class ResultList final : public QListView
    {
        Q_OBJECT

    public:
        explicit ResultList(QWidget* parent);
        ~ResultList() override;

        void setRows(QList<Row> rows);
        const QList<Row>& rows() const;
        const Row* chosenRow() const;
        void choose(int row);
        // The next row in that direction that can be chosen; stays at the ends.
        void move(int offset);
        // How high the list wants to be at this width, and at most: whole rows only.
        int heightFor(int width, int room) const;

    signals:
        // Pressed the word at the end of the row, or the row twice.
        void ran();
        void chosen();

    protected:
        void mousePressEvent(QMouseEvent* event) override;
        void mouseMoveEvent(QMouseEvent* event) override;
        void mouseReleaseEvent(QMouseEvent* event) override;
        void mouseDoubleClickEvent(QMouseEvent* event) override;

    private:
        class Model;
        class Delegate;
        bool onRun(const QPoint& point) const;
        Model* const m_model;
        QPersistentModelIndex m_pressed;
    };

    // One thing to do with the chosen item: an icon, the words and the keys, as wide as the page.
    class ActionRow final : public QPushButton
    {
        Q_OBJECT

    public:
        ActionRow(const QString& name, const QString& icon, const QString& text, const QString& keys, QWidget* parent);
        QSize sizeHint() const override;

    protected:
        void paintEvent(QPaintEvent* event) override;

    private:
        const QString m_icon;
        const QString m_keys;
    };

    // The item an actions page is about, with the way back in front of it.
    class ItemHeader final : public QPushButton
    {
        Q_OBJECT

    public:
        explicit ItemHeader(QWidget* parent);
        void setItem(const Row& row);
        QSize sizeHint() const override;

    protected:
        void paintEvent(QPaintEvent* event) override;

    private:
        Row m_row;
    };

    // Keys and what they do, at the foot of the panel. A press does the same thing.
    class Hint final : public QPushButton
    {
        Q_OBJECT

    public:
        Hint(const QString& name, const QString& keys, const QString& text, QWidget* parent);
        QSize sizeHint() const override;

    protected:
        void paintEvent(QPaintEvent* event) override;

    private:
        const QString m_keys;
    };

    // Qafl's own tile in front of the search. When something was copied the bolt comes out of it with the
    // words, over the whole search field (DESIGN.md section 14).
    class Bolt final : public QWidget
    {
        Q_OBJECT

    public:
        explicit Bolt(QWidget* parent);

        void say(const QString& text);
        void quiet();
        QString text() const;
        // Where the tile stands inside this widget.
        QRect tile() const;

    protected:
        void paintEvent(QPaintEvent* event) override;

    private:
        QPointer<QVariantAnimation> m_slide;
        QString m_text;
        qreal m_reveal = 0.0;
    };
} // namespace Qafl::Quick

#endif // QAFL_QUICKPARTS_H
