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
#include <QStyleOptionViewItem>

class QPainter;
class QWidget;

namespace Qafl
{
    // Unpolish + polish + update. Dynamic properties only reach the stylesheet after a repolish.
    void repolish(QWidget* widget);
} // namespace Qafl

namespace Qafl::Painter
{
    // Keyboard focus ring (redesign-spec section 2.2, DESIGN.md sections 4 and 22):
    // 2 px accent ring with 2 px offset (3 px in High Contrast), keyboard-only unless
    // Settings::alwaysShowFocusRings() is enabled.
    bool shouldDrawFocusRing(const QStyleOption* option);
    bool shouldDrawFocusRing(const QWidget* widget);
    void drawFocusRing(QPainter& painter,
                       const QRectF& rect,
                       qreal radius,
                       bool outerOffset = false,
                       const QColor& color = QColor());
    void drawRoundFocusRing(QPainter& painter,
                            const QRectF& rect,
                            bool outerOffset = true,
                            const QColor& color = QColor());

    // Insets around the visible card reserve space for its painted shadow.
    inline const QMargins popoverShadowMargins{14, 4, 14, 20};
    void drawPopoverCard(QPainter& painter, const QRectF& cardRect);

    // Soft card shadow: blur Metrics::s(24), y offset Metrics::s(8), 8% black in light
    // themes and 30% black in dark themes. Drawn behind the card (the caller paints the
    // card fill and border over it). Skipped in high-contrast themes.
    void drawCardShadow(QPainter& painter, const QRectF& cardRect, qreal radius);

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
        QStyleOptionViewItem item;
    };

    // Called in BaseStyle::drawControl (QAFL-HOOK) to adjust label colors and sidebar search icons.
    // Returns the modified option in `storage` or the original option.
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
