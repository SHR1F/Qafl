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

#ifndef QAFL_PAINTER_H
#define QAFL_PAINTER_H

#include <QStyle>
#include <QStyleOptionButton>
#include <QStyleOptionHeader>
#include <QStyleOptionTab>

class QPainter;
class QWidget;

namespace Qafl::Painter
{
    // Called first in BaseStyle::drawPrimitive (QAFL-HOOK). Returns true when Qafl drew the
    // element, so the upstream code is skipped. Shapes follow DESIGN.md sections 4 and 5.
    bool drawPrimitive(QStyle::PrimitiveElement element,
                       const QStyleOption* option,
                       QPainter* painter,
                       const QWidget* widget);

    // Called first in BaseStyle::drawControl (QAFL-HOOK). Returns true when Qafl drew the
    // element (tab shapes, list headers), so the upstream code is skipped.
    bool drawControl(QStyle::ControlElement element,
                     const QStyleOption* option,
                     QPainter* painter,
                     const QWidget* widget);

    // Space for a changed copy of a style option (see adjustControlOption).
    struct OptionStorage
    {
        QStyleOptionButton button;
        QStyleOptionTab tab;
        QStyleOptionHeader header;
    };

    // Called first in BaseStyle::drawControl (QAFL-HOOK). Some controls only need different
    // colors for the upstream drawing code (button, tab and header labels); then this fills `storage`
    // and returns it, and the caller continues with it. Otherwise returns `option` unchanged.
    const QStyleOption* adjustControlOption(QStyle::ControlElement element,
                                            const QStyleOption* option,
                                            OptionStorage& storage);

    // Called first in BaseStyle::drawComplexControl (QAFL-HOOK). Returns true when Qafl drew
    // the control (scrollbars). `style` is the calling style, for sub-control geometry.
    bool drawComplexControl(QStyle::ComplexControl control,
                            const QStyleOptionComplex* option,
                            QPainter* painter,
                            const QWidget* widget,
                            const QStyle* style);
} // namespace Qafl::Painter

#endif // QAFL_PAINTER_H
