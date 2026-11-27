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

#include "QaflPainter.h"

#include "QaflPalette.h"

#include <QAbstractItemView>
#include <QAbstractScrollArea>
#include <QPainter>
#include <QPainterPath>
#include <QStyleOption>
#include <QStyleOptionFrame>
#include <QStyleOptionViewItem>
#include <QTabBar>
#include <QTreeView>

namespace Qafl::Painter
{
    namespace
    {
        // DESIGN.md section 4.
        constexpr qreal RadiusSmall = 4.0; // checkbox
        constexpr qreal RadiusControl = 6.0; // buttons, inputs
        constexpr qreal RadiusContainer = 8.0; // group boxes, cards
        constexpr int SelectionBarWidth = 3;

        QColor c(QRgb rgb)
        {
            return QColor(rgb);
        }

        // Crisp 1px strokes: antialiased shapes on half-pixel edges.
        QRectF strokeRect(const QRect& r, qreal penWidth)
        {
            const qreal h = penWidth / 2.0;
            return QRectF(r).adjusted(h, h, -h, -h);
        }

        void fillRounded(QPainter* p, const QRectF& r, qreal radius, const QColor& fill)
        {
            p->setPen(Qt::NoPen);
            p->setBrush(fill);
            p->drawRoundedRect(r, radius, radius);
        }

        void strokeRounded(QPainter* p, const QRect& r, qreal radius, const QColor& color, qreal width)
        {
            p->setPen(QPen(color, width));
            p->setBrush(Qt::NoBrush);
            const qreal rr = qMax<qreal>(0.0, radius - width / 2.0);
            p->drawRoundedRect(strokeRect(r, width), rr, rr);
        }

        bool keyboardFocus(const QStyleOption* o)
        {
            return (o->state & QStyle::State_HasFocus) && (o->state & QStyle::State_KeyboardFocusChange);
        }

        // ---------------------------------------------------------------- buttons
        bool drawButtonPanel(const QStyleOption* option, QPainter* p)
        {
            auto button = qstyleoption_cast<const QStyleOptionButton*>(option);
            if (!button) {
                return false; // tool buttons etc. keep the upstream painting for now
            }
            const Tokens t = current();
            const bool enabled = option->state & QStyle::State_Enabled;
            const bool isDefault = (button->features & QStyleOptionButton::DefaultButton) && enabled;
            const bool isFlat = button->features & QStyleOptionButton::Flat;
            const bool down = option->state & QStyle::State_Sunken;
            const bool on = option->state & QStyle::State_On;
            const bool hover = enabled && (option->state & QStyle::State_MouseOver);

            QColor fill = c(t.bgControl);
            QColor border = c(t.borderSubtle);
            if (isDefault) {
                fill = c(hover || down ? t.accentHover : t.accent);
                border = fill;
            } else if (on) {
                // Toggle "on" (e.g. generator A-Z): calm subtle fill + accent border.
                fill = c(hover ? t.accentSelected : t.accentSubtle);
                border = c(t.accent);
            } else if (down) {
                fill = c(t.borderSubtle);
            } else if (hover) {
                fill = c(t.bgControlHover);
            } else if (isFlat) {
                return true; // flat, idle: nothing to draw
            }
            if (!enabled) {
                fill = c(t.bgControl);
                border = c(t.borderSubtle);
            }

            p->save();
            p->setRenderHint(QPainter::Antialiasing);
            QRect r = option->rect;
            if (keyboardFocus(option)) {
                // 2px accent ring, 1px gap, then the button (DESIGN.md section 4 "Focus").
                strokeRounded(p, r, RadiusControl, c(t.accent), 2.0);
                r.adjust(3, 3, -3, -3);
                fillRounded(p, QRectF(r), RadiusControl - 2, fill);
            } else {
                fillRounded(p, QRectF(r), RadiusControl, fill);
                strokeRounded(p, r, RadiusControl, border, 1.0);
            }
            p->restore();
            return true;
        }

        // ---------------------------------------------------------------- inputs
        bool drawLineEditFrame(const QStyleOption* option, QPainter* p)
        {
            const Tokens t = current();
            const bool enabled = option->state & QStyle::State_Enabled;
            const bool focus = option->state & QStyle::State_HasFocus;
            const bool hover = enabled && (option->state & QStyle::State_MouseOver);
            p->save();
            p->setRenderHint(QPainter::Antialiasing);
            if (focus && enabled) {
                strokeRounded(p, option->rect, RadiusControl, c(t.accent), 2.0);
            } else {
                QColor border = c(enabled ? t.borderInput : t.borderSubtle);
                if (hover) {
                    border = c(t.textSecondary);
                }
                strokeRounded(p, option->rect, RadiusControl, border, 1.0);
            }
            p->restore();
            return true;
        }

        bool drawLineEditPanel(const QStyleOption* option, QPainter* p, const QWidget* widget)
        {
            auto panel = qstyleoption_cast<const QStyleOptionFrame*>(option);
            if (!panel) {
                return false;
            }
            const Tokens t = current();
            const bool enabled = option->state & QStyle::State_Enabled;
            p->save();
            p->setRenderHint(QPainter::Antialiasing);
            fillRounded(p, QRectF(option->rect), RadiusControl, c(enabled ? t.bgSurface : t.bgWindow));
            p->restore();
            if (panel->lineWidth > 0) {
                drawLineEditFrame(option, p);
            }
            Q_UNUSED(widget);
            return true;
        }

        // ---------------------------------------------------------------- check / radio
        void drawCheckMark(QPainter* p, const QRectF& r, const QColor& color)
        {
            QPainterPath path;
            path.moveTo(r.left() + r.width() * 0.24, r.top() + r.height() * 0.52);
            path.lineTo(r.left() + r.width() * 0.43, r.top() + r.height() * 0.70);
            path.lineTo(r.left() + r.width() * 0.77, r.top() + r.height() * 0.31);
            QPen pen(color, qMax<qreal>(1.5, r.width() / 9.0), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
            p->setPen(pen);
            p->setBrush(Qt::NoBrush);
            p->drawPath(path);
        }

        bool drawCheckBox(const QStyleOption* option, QPainter* p)
        {
            const Tokens t = current();
            const bool enabled = option->state & QStyle::State_Enabled;
            const bool on = option->state & QStyle::State_On;
            const bool partial = option->state & QStyle::State_NoChange;
            const bool down = option->state & QStyle::State_Sunken;
            const bool hover = enabled && (option->state & QStyle::State_MouseOver);

            // Square box, centred in the indicator rect.
            const int side = qMin(option->rect.width(), option->rect.height());
            QRect r(0, 0, side, side);
            r.moveCenter(option->rect.center());

            p->save();
            p->setRenderHint(QPainter::Antialiasing);
            if (on || partial) {
                const QColor fill = c(!enabled ? t.borderStrong : (hover || down ? t.accentHover : t.accent));
                fillRounded(p, QRectF(r), RadiusSmall, fill);
                const QColor mark = c(enabled ? t.accentOn : t.bgSurface);
                if (partial) {
                    const qreal y = r.center().y() + 0.5;
                    p->setPen(QPen(mark, qMax<qreal>(1.5, side / 9.0), Qt::SolidLine, Qt::RoundCap));
                    p->drawLine(QPointF(r.left() + side * 0.28, y), QPointF(r.right() + 1 - side * 0.28, y));
                } else {
                    drawCheckMark(p, QRectF(r), mark);
                }
            } else {
                fillRounded(p, QRectF(r), RadiusSmall, c(down ? t.accentSubtle : (enabled ? t.bgSurface : t.bgWindow)));
                QColor border = c(enabled ? t.borderInput : t.borderSubtle);
                if (hover) {
                    border = c(t.accent);
                }
                strokeRounded(p, r, RadiusSmall, border, 1.0);
            }
            if (keyboardFocus(option)) {
                strokeRounded(p, r.adjusted(-3, -3, 3, 3), RadiusSmall + 2, c(t.accent), 2.0);
            }
            p->restore();
            return true;
        }

        bool drawRadio(const QStyleOption* option, QPainter* p)
        {
            const Tokens t = current();
            const bool enabled = option->state & QStyle::State_Enabled;
            const bool on = option->state & QStyle::State_On;
            const bool hover = enabled && (option->state & QStyle::State_MouseOver);
            const int side = qMin(option->rect.width(), option->rect.height());
            QRectF r(0, 0, side, side);
            r.moveCenter(QRectF(option->rect).center());

            p->save();
            p->setRenderHint(QPainter::Antialiasing);
            if (on) {
                p->setPen(Qt::NoPen);
                p->setBrush(c(!enabled ? t.borderStrong : (hover ? t.accentHover : t.accent)));
                p->drawEllipse(r);
                p->setBrush(c(enabled ? t.accentOn : t.bgSurface));
                const qreal dot = side * 0.36;
                p->drawEllipse(r.center(), dot / 2, dot / 2);
            } else {
                p->setBrush(c(enabled ? t.bgSurface : t.bgWindow));
                p->setPen(QPen(c(hover ? t.accent : (enabled ? t.borderInput : t.borderSubtle)), 1.0));
                p->drawEllipse(r.adjusted(0.5, 0.5, -0.5, -0.5));
            }
            if (keyboardFocus(option)) {
                p->setBrush(Qt::NoBrush);
                p->setPen(QPen(c(t.accent), 2.0));
                p->drawEllipse(r.adjusted(-2, -2, 2, 2));
            }
            p->restore();
            return true;
        }

        // ---------------------------------------------------------------- containers
        bool drawGroupBoxFrame(const QStyleOption* option, QPainter* p)
        {
            bool flat = false;
            if (auto frame = qstyleoption_cast<const QStyleOptionFrame*>(option)) {
                flat = frame->features & QStyleOptionFrame::Flat;
            }
            if (flat) {
                return false; // upstream draws a single divider line
            }
            p->save();
            p->setRenderHint(QPainter::Antialiasing);
            strokeRounded(p, option->rect, RadiusContainer, c(current().borderSubtle), 1.0);
            p->restore();
            return true;
        }

        // ---------------------------------------------------------------- item views
        bool drawItemViewItem(const QStyleOption* option, QPainter* p, const QWidget* widget)
        {
            auto vopt = qstyleoption_cast<const QStyleOptionViewItem*>(option);
            if (!vopt) {
                return false;
            }
            const Tokens t = current();
            const bool selected = option->state & QStyle::State_Selected;
            const bool hover = (option->state & QStyle::State_MouseOver) && (option->state & QStyle::State_Enabled);

            if (vopt->backgroundBrush.style() != Qt::NoBrush) {
                p->fillRect(option->rect, vopt->backgroundBrush);
            }
            if (selected) {
                // Highlight here is the view's selection color (qafl.qss: accent.selected).
                p->fillRect(option->rect, option->palette.color(QPalette::Active, QPalette::Highlight));
            } else if (hover) {
                p->fillRect(option->rect, c(t.bgControlHover));
            }

            // Leading accent bar on the selected row, so selection never relies on a tint alone.
            const auto pos = vopt->viewItemPosition;
            const bool firstCell = pos == QStyleOptionViewItem::Beginning || pos == QStyleOptionViewItem::OnlyOne
                                   || pos == QStyleOptionViewItem::Invalid;
            if (selected && firstCell) {
                const bool rtl = option->direction == Qt::RightToLeft;
                int left = rtl ? option->rect.right() + 1 - SelectionBarWidth : option->rect.left();
                // Tree views indent the first cell; put the bar on the view's edge instead.
                auto tree = qobject_cast<const QTreeView*>(widget);
                const bool atViewEdge = tree && tree->viewport();
                if (atViewEdge) {
                    left = rtl ? tree->viewport()->width() - SelectionBarWidth : 0;
                }
                QRectF bar(left, option->rect.top() + 2, SelectionBarWidth, option->rect.height() - 4);
                p->save();
                if (atViewEdge) {
                    // Qt clips item painting to the (indented) cell, which would hide a bar placed
                    // in the expand-arrow area. Lift that clip for the bar only; the window's own
                    // update region still limits what gets painted.
                    p->setClipping(false);
                }
                p->setRenderHint(QPainter::Antialiasing);
                fillRounded(p, bar, SelectionBarWidth / 2.0, c(t.accent));
                p->restore();
            }
            return true;
        }

        // ------------------------------------------------------------------- tabs
        // DESIGN.md section 5: flat underline tabs. The edge of a tab that faces its page.
        bool tabInnerEdge(QTabBar::Shape shape, Qt::Edge& edge)
        {
            switch (shape) {
            case QTabBar::RoundedNorth:
                edge = Qt::BottomEdge;
                return true;
            case QTabBar::RoundedSouth:
                edge = Qt::TopEdge;
                return true;
            case QTabBar::RoundedWest:
                edge = Qt::RightEdge;
                return true;
            case QTabBar::RoundedEast:
                edge = Qt::LeftEdge;
                return true;
            default:
                return false; // triangular tabs: keep upstream
            }
        }

        // A strip `thickness` px wide along `edge`, inside `r`.
        QRect edgeStrip(const QRect& r, Qt::Edge edge, int thickness)
        {
            switch (edge) {
            case Qt::TopEdge:
                return QRect(r.left(), r.top(), r.width(), thickness);
            case Qt::BottomEdge:
                return QRect(r.left(), r.bottom() + 1 - thickness, r.width(), thickness);
            case Qt::LeftEdge:
                return QRect(r.left(), r.top(), thickness, r.height());
            case Qt::RightEdge:
            default:
                return QRect(r.right() + 1 - thickness, r.top(), thickness, r.height());
            }
        }

        bool drawTabShape(const QStyleOption* option, QPainter* p)
        {
            auto tab = qstyleoption_cast<const QStyleOptionTab*>(option);
            Qt::Edge inner;
            if (!tab || !tabInnerEdge(tab->shape, inner)) {
                return false;
            }
            const Tokens t = current();
            const bool selected = option->state & QStyle::State_Selected;
            const bool hover =
                !selected && (option->state & QStyle::State_Enabled) && (option->state & QStyle::State_MouseOver);
            const bool vertical = inner == Qt::LeftEdge || inner == Qt::RightEdge;

            p->save();
            p->setRenderHint(QPainter::Antialiasing);
            if (hover) {
                // Soft hover pill, kept clear of the page border that the tabs overlap.
                QRect pill = option->rect.adjusted(2, 2, -2, -2);
                pill = pill.marginsRemoved(QMargins(inner == Qt::LeftEdge ? 2 : 0,
                                                    inner == Qt::TopEdge ? 2 : 0,
                                                    inner == Qt::RightEdge ? 2 : 0,
                                                    inner == Qt::BottomEdge ? 2 : 0));
                fillRounded(p, QRectF(pill), RadiusControl, c(t.bgControlHover));
            }
            if (selected) {
                // 2px accent underline on the page border, inset from the tab's sides.
                QRect line = edgeStrip(option->rect, inner, 2);
                line = vertical ? line.adjusted(0, 4, 0, -4) : line.adjusted(4, 0, -4, 0);
                fillRounded(p, QRectF(line), 1.0, c(t.accent));
            }
            p->restore();
            return true;
        }

        bool drawTabWidgetFrame(const QStyleOption* option, QPainter* p)
        {
            // The page under the tabs: a card like the group boxes (8px radius, border.subtle).
            const Tokens t = current();
            p->save();
            p->setRenderHint(QPainter::Antialiasing);
            fillRounded(p, QRectF(option->rect), RadiusContainer, c(t.bgSurface));
            strokeRounded(p, option->rect, RadiusContainer, c(t.borderSubtle), 1.0);
            p->restore();
            return true;
        }

        bool drawTabBarBase(const QStyleOption* option, QPainter* p)
        {
            // Tab bars without a page (document mode): one subtle line where the page would be.
            auto base = qstyleoption_cast<const QStyleOptionTabBarBase*>(option);
            Qt::Edge inner;
            if (!base || !tabInnerEdge(base->shape, inner)) {
                return false;
            }
            p->fillRect(edgeStrip(option->rect, inner, 1), c(current().borderSubtle));
            return true;
        }

        // -------------------------------------------------------------- scrollbars
        // DESIGN.md section 5: slim, no arrows, rounded thumb that grows on hover / drag.
        constexpr qreal ScrollThumbIdle = 6.0;
        constexpr qreal ScrollThumbActive = 8.0;

        // The color behind the scrollbar: the scrolled view's own background, so the track
        // blends in (a white list gets a white track, not a gray strip).
        QColor scrollTrackColor(const QStyleOption* option, const QWidget* widget)
        {
            for (auto w = widget ? widget->parentWidget() : nullptr; w; w = w->parentWidget()) {
                if (auto area = qobject_cast<const QAbstractScrollArea*>(w)) {
                    if (auto viewport = area->viewport()) {
                        return viewport->palette().color(viewport->backgroundRole());
                    }
                    break;
                }
            }
            return option->palette.color(QPalette::Window);
        }

        bool drawScrollBar(const QStyleOptionComplex* option, QPainter* p, const QWidget* widget, const QStyle* style)
        {
            auto bar = qstyleoption_cast<const QStyleOptionSlider*>(option);
            if (!bar || !style) {
                return false;
            }
            const Tokens t = current();
            const bool enabled = option->state & QStyle::State_Enabled;
            const bool dragging =
                (bar->activeSubControls & QStyle::SC_ScrollBarSlider) && (option->state & QStyle::State_Sunken);
            const bool active = enabled && (dragging || (option->state & QStyle::State_MouseOver));

            p->fillRect(option->rect, scrollTrackColor(option, widget));
            if (!(bar->subControls & QStyle::SC_ScrollBarSlider) || bar->minimum == bar->maximum) {
                return true;
            }
            const QRect slider = style->subControlRect(QStyle::CC_ScrollBar, bar, QStyle::SC_ScrollBarSlider, widget);
            const qreal thick = active ? ScrollThumbActive : ScrollThumbIdle;
            QRectF thumb;
            if (bar->orientation == Qt::Horizontal) {
                thumb = QRectF(slider.left() + 2, slider.top() + (slider.height() - thick) / 2.0, slider.width() - 4, thick);
            } else {
                thumb = QRectF(slider.left() + (slider.width() - thick) / 2.0, slider.top() + 2, thick, slider.height() - 4);
            }
            // Idle thumb in border.input (>= 3:1 on surfaces), hover / drag in text.secondary.
            QColor color = c(active ? t.textSecondary : t.borderInput);
            if (!enabled) {
                color = c(t.borderStrong);
            }
            p->save();
            p->setRenderHint(QPainter::Antialiasing);
            fillRounded(p, thumb, thick / 2.0, color);
            p->restore();
            return true;
        }


        bool drawFocusRect(const QStyleOption* option, QPainter* p)
        {
            // Item views: the selected row already shows the accent bar; a second frame is noise.
            if ((option->state & QStyle::State_Item) && (option->state & QStyle::State_Selected)) {
                return true;
            }
            Q_UNUSED(p);
            return false;
        }
    } // namespace

    bool drawPrimitive(QStyle::PrimitiveElement element,
                       const QStyleOption* option,
                       QPainter* painter,
                       const QWidget* widget)
    {
        if (!isActive() || !option || !painter) {
            return false;
        }
        switch (element) {
        case QStyle::PE_PanelButtonCommand:
        case QStyle::PE_PanelButtonBevel:
            return drawButtonPanel(option, painter);
        case QStyle::PE_FrameLineEdit:
            return drawLineEditFrame(option, painter);
        case QStyle::PE_PanelLineEdit:
            return drawLineEditPanel(option, painter, widget);
        case QStyle::PE_IndicatorCheckBox:
            return drawCheckBox(option, painter);
        case QStyle::PE_IndicatorRadioButton:
            return drawRadio(option, painter);
        case QStyle::PE_FrameGroupBox:
            return drawGroupBoxFrame(option, painter);
        case QStyle::PE_PanelItemViewItem:
            return drawItemViewItem(option, painter, widget);
        case QStyle::PE_FrameFocusRect:
            return drawFocusRect(option, painter);
        case QStyle::PE_FrameTabWidget:
            return drawTabWidgetFrame(option, painter);
        case QStyle::PE_FrameTabBarBase:
            return drawTabBarBase(option, painter);
        default:
            return false;
        }
    }

    bool drawControl(QStyle::ControlElement element,
                     const QStyleOption* option,
                     QPainter* painter,
                     const QWidget* widget)
    {
        Q_UNUSED(widget);
        if (!isActive() || !option || !painter) {
            return false;
        }
        if (element == QStyle::CE_TabBarTabShape) {
            return drawTabShape(option, painter);
        }
        return false;
    }

    bool drawComplexControl(QStyle::ComplexControl control,
                            const QStyleOptionComplex* option,
                            QPainter* painter,
                            const QWidget* widget,
                            const QStyle* style)
    {
        if (!isActive() || !option || !painter) {
            return false;
        }
        if (control == QStyle::CC_ScrollBar) {
            return drawScrollBar(option, painter, widget, style);
        }
        return false;
    }

    const QStyleOption* adjustControlOption(QStyle::ControlElement element,
                                            const QStyleOption* option,
                                            OptionStorage& storage)
    {
        if (!isActive() || !option) {
            return option;
        }
        if (element == QStyle::CE_TabBarTabLabel) {
            auto tab = qstyleoption_cast<const QStyleOptionTab*>(option);
            if (!tab || !(tab->state & QStyle::State_Enabled)) {
                return option;
            }
            // Selected tab: text.primary; the others: text.secondary (DESIGN.md section 5).
            const Tokens t = current();
            storage.tab = *tab;
            const QColor text = c((tab->state & QStyle::State_Selected) ? t.textPrimary : t.textSecondary);
            storage.tab.palette.setColor(QPalette::WindowText, text);
            storage.tab.palette.setColor(QPalette::ButtonText, text);
            return &storage.tab;
        }
        if (element != QStyle::CE_PushButtonLabel) {
            return option;
        }
        auto button = qstyleoption_cast<const QStyleOptionButton*>(option);
        if (!button || !(button->state & QStyle::State_Enabled)) {
            return option;
        }
        const Tokens t = current();
        const bool isDefault = button->features & QStyleOptionButton::DefaultButton;
        const bool on = button->state & QStyle::State_On;
        if (!isDefault && !on) {
            return option;
        }
        storage.button = *button;
        const QColor text = isDefault ? c(t.accentOn) : c(t.accentSubtleText);
        storage.button.palette.setColor(QPalette::ButtonText, text);
        storage.button.palette.setColor(QPalette::WindowText, text);
        return &storage.button;
    }
} // namespace Qafl::Painter
