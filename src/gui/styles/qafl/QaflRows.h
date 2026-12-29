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

#include <QFrame>
#include <QWidget>

namespace Qafl
{
    // Rows that belong together (DESIGN.md section 5): one quiet block cut into segments by thin gaps,
    // instead of a bordered card with lines in it. Put the rows and a RowGap between each two of them
    // straight into the group's QVBoxLayout; the group shows only the gaps that stand between two rows.
    class RowGroup : public QFrame
    {
    public:
        explicit RowGroup(QWidget* parent = nullptr);

    protected:
        bool event(QEvent* event) override;
        void paintEvent(QPaintEvent* event) override;

    private:
        void tidyGaps();
    };

    class RowGap : public QWidget
    {
    public:
        explicit RowGap(QWidget* parent = nullptr);
    };
} // namespace Qafl

#endif // QAFL_ROWS_H
