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

#include <QPainterPath>
#include <QStyle>
#include <QStyleOptionButton>
#include <QStyleOptionHeader>
#include <QStyleOptionTab>
#include <QStyleOptionViewItem>

class QAbstractButton;
class QAbstractItemView;
class QPainter;
class QScrollBar;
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
    // Lists without a colour for the chosen row show the ring on it while someone uses the keys there, and
    // not after a click or when the page only put the focus into the list.
    void followKeys(QAbstractItemView* view);
    // The same for a button that is only words (qaflLinkButton), which has its ring from the style sheet.
    void followKeys(QAbstractButton* words);
    // A dialog gives its first button the focus as if someone had pressed Tab. Nobody has used a key there yet.
    void forgetKeys(const QWidget* window);
    // What is under a scroll bar shows through its track.
    void seeThrough(QScrollBar* bar);
    bool shouldDrawRowRing(const QStyleOptionViewItem& option);

    // Text in several lines. QPainter moves every line but the last of a right to left text a few pixels in.
    // `alignment` is what QPainter::drawText() takes.
    void drawWrapped(QPainter* painter, const QRect& rect, int alignment, const QString& text);
    void drawFocusRing(QPainter& painter,
                       const QRectF& rect,
                       qreal radius,
                       bool outerOffset = false,
                       const QColor& color = QColor());
    void drawRoundFocusRing(QPainter& painter,
                            const QRectF& rect,
                            bool outerOffset = true,
                            const QColor& color = QColor());

    // The place you are in, for every sidebar: a strip that starts at the edge of the window and is
    // round where it ends. `row` is the full width of the sidebar; `hover` runs from 0 to 1.
    // `rail` is the narrow sidebar with icons only, where the strip is a rounded square.
    void drawPlace(QPainter& painter,
                   const QRectF& row,
                   bool selected,
                   qreal hover,
                   bool focus,
                   bool rightToLeft,
                   bool rail = false);

    // Takes away again what a page painted over the round corners of its sheet.
    void clearSheetCorner(QPainter& painter, const QRectF& sheet);
    // The surface of a page. `openTop` to `openBottom` is where its leading edge stays open because a
    // list row runs into it; nothing is open when the first is negative.
    void drawSheet(QPainter& painter,
                   const QRectF& rect,
                   bool rightToLeft = false,
                   qreal openTop = -1.0,
                   qreal openBottom = -1.0);

    // Insets around the visible card reserve space for its painted shadow.
    inline const QMargins popoverShadowMargins{14, 4, 14, 20};
    // `forRows`: the ground of a page, so tiles and groups of rows show on it in the dark theme too.
    void drawPopoverCard(QPainter& painter, const QRectF& cardRect, bool forRows = false);

    // The bolt shape: `start` is the corner radius on the leading side, `end` on the trailing side
    // (each is limited to half the height). Mirrored in a right-to-left layout.
    QPainterPath boltPath(const QRectF& rect, qreal start, qreal end, bool rightToLeft);
    QPainterPath boltPath(const QRectF& rect, bool rightToLeft);

    // One line of an item's own words in a painted row. It stands at the start of the row whichever language it is
    // in, and is cut at its own end.
    void drawItemText(QPainter& painter,
                      const QRectF& rect,
                      const QString& text,
                      const QFont& font,
                      const QColor& color,
                      bool rightToLeft);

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

    // Called at the end of BaseStyle::sizeFromContents (QAFL-HOOK): buttons and fields are never
    // lower than Metrics::buttonHeight(), so they line up in every dialog.
    QSize controlSize(QStyle::ContentsType type, const QSize& size, const QWidget* widget);

    // Called for the parts of a number box in BaseStyle::subControlRect (QAFL-HOOK): the field stays
    // inside the frame, and the arrows clear its round corners.
    QRect numberBoxPart(const QStyleOptionSpinBox* box, QStyle::SubControl part, const QRect& usual);

    // Called first in BaseStyle::drawComplexControl (QAFL-HOOK). Returns true when Qafl drew
    // the control (scrollbars). `style` is the calling style, for sub-control geometry.
    bool drawComplexControl(QStyle::ComplexControl control,
                            const QStyleOptionComplex* option,
                            QPainter* painter,
                            const QWidget* widget,
                            const QStyle* style);
} // namespace Qafl::Painter

#endif // QAFL_PAINTER_H
