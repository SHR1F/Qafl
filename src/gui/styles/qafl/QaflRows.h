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

#ifndef QAFL_ROWS_H
#define QAFL_ROWS_H

#include <QAbstractButton>
#include <QFrame>
#include <QPainterPath>
#include <QPixmap>
#include <QPointer>
#include <QWidget>

class QVBoxLayout;

namespace Qafl
{
    // Rows that belong together (DESIGN.md section 5): one quiet block cut into segments by thin gaps,
    // instead of a bordered card with lines in it. Put the rows and a RowGap between each two of them
    // straight into the group's layout. Hidden gaps are ignored, so showing and hiding rows just works.
    class RowGroup : public QFrame
    {
        Q_OBJECT

    public:
        explicit RowGroup(QWidget* parent = nullptr);

        // The shape of one row: the group's own round corners outside, small ones where rows meet.
        static QPainterPath segment(const QRectF& row, bool first, bool last);

    protected:
        void paintEvent(QPaintEvent* event) override;
    };

    class RowGap : public QWidget
    {
        Q_OBJECT

    public:
        explicit RowGap(QWidget* parent = nullptr);
    };

    // A row group that puts the gaps in itself, also while rows come and go. Hidden while it has no rows.
    class RowList : public RowGroup
    {
        Q_OBJECT

    public:
        explicit RowList(QWidget* parent = nullptr);

        // The list owns the row from here on.
        void addRow(QWidget* row);
        void insertRow(qsizetype index, QWidget* row);
        // Deletes the row.
        void removeRow(QWidget* row);
        void clearRows();
        QList<QWidget*> rows() const;

    protected:
        bool eventFilter(QObject* watched, QEvent* event) override;

    private:
        void syncGaps();

        QVBoxLayout* const m_lines;
        QList<QWidget*> m_rows;
        QList<QWidget*> m_gaps;
    };

    // One row that is one button: a picture or a small icon, a title, quieter words under it, and at the
    // end an arrow, a word or a control of its own.
    class ListRow : public QAbstractButton
    {
        Q_OBJECT

    public:
        enum class End
        {
            Nothing,
            Arrow,
            Outside, // opens something outside Qafl
            Unfold, // opens more rows right under this one; checked while they show
        };

        explicit ListRow(QWidget* parent = nullptr);

        void setGlyph(const QString& iconName);
        // 32 px at its longer side; takes the place of the glyph.
        void setPicture(const QPixmap& picture);
        void setWords(const QString& title, const QString& detail = {});
        // Codes, addresses and numbers stay left to right inside Arabic.
        void setLeftToRight(bool title, bool detail);
        void setEnd(End end);
        void setEndText(const QString& text);
        // A switch, a choice or a button at the row's end. The row owns it.
        void setControl(QWidget* control);
        QWidget* control() const;
        // A small button that only shows while the pointer or the keyboard is on the row, before the arrow.
        void setHoverControl(QWidget* control);
        void setDanger(bool danger);
        // A row that only tells something is not a button: no hover, no focus.
        void setPressable(bool pressable);
        QString detail() const;

        bool hasHeightForWidth() const override;
        int heightForWidth(int width) const override;
        QSize sizeHint() const override;
        QSize minimumSizeHint() const override;

    protected:
        bool hitButton(const QPoint& position) const override;
        void paintEvent(QPaintEvent* event) override;
        void keyPressEvent(QKeyEvent* event) override;
        void resizeEvent(QResizeEvent* event) override;
        void changeEvent(QEvent* event) override;
        bool event(QEvent* event) override;
        void focusInEvent(QFocusEvent* event) override;
        void focusOutEvent(QFocusEvent* event) override;

    private:
        int arrowWidth() const;
        int endWidth() const;
        QRect wordsRect(int width) const;
        void placeControl();
        void syncHoverControl();

        QString m_glyph;
        QPixmap m_picture;
        QString m_detail;
        QString m_endText;
        End m_end = End::Nothing;
        QPointer<QWidget> m_control;
        bool m_controlOnHover = false;
        bool m_hovered = false;
        bool m_titleLtr = false;
        bool m_detailLtr = false;
        bool m_danger = false;
        bool m_pressable = true;
    };
} // namespace Qafl

#endif // QAFL_ROWS_H
