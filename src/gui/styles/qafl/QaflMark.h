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

#ifndef QAFL_MARK_H
#define QAFL_MARK_H

#include <QColor>
#include <QIcon>
#include <QPointF>
#include <QRectF>

class QPainter;

// The live logo (DESIGN.md section 13). The two dots of the ق are lock pins: open, they stand free;
// locked, a bolt lies over them. This draws any moment in between, number for number from
// docs/design/qafl-logo (TestQaflLogo compares both ends with the files).
namespace Qafl::Mark
{
    // Where the bolt is. Values between these are frames of the slide.
    constexpr qreal Open = 0.0;
    constexpr qreal Half = 0.5; // one pin held: about to lock
    constexpr qreal Locked = 1.0;

    // rim: a thin light edge that keeps the dark locked tile visible on a dark surface.
    void paint(QPainter& painter, const QRectF& rect, qreal bolt, bool rim = false);
    QIcon lockedIcon();

    // The letter by itself, for a door that is one big logo. The painter is already in the logo's 256-unit
    // box. `ring` and `bowl` run from 0 to 1 while the letter is being written.
    void paintLetter(QPainter& painter, const QColor& ink, qreal ring = 1.0, qreal bowl = 1.0);
    QPointF rightPin();
    QPointF leftPin();
    qreal pinRadius();
    // The corner of the logo's tile, as a part of its side.
    qreal cornerShare();
} // namespace Qafl::Mark

#endif // QAFL_MARK_H
