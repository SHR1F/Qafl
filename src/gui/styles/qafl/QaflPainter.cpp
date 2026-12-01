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

#include "QaflMotion.h"
#include "QaflPalette.h"
#include "gui/Icons.h"
#include "gui/entry/EntryView.h"
#include "gui/tag/TagModel.h"

#include <QAbstractButton>
#include <QAbstractItemView>
#include <QAbstractScrollArea>
#include <QCursor>
#include <QHash>
#include <QPainter>
#include <QPainterPath>
#include <QStyleOption>
#include <QStyleOptionFrame>
#include <QStyleOptionViewItem>
#include <QTabBar>
#include <QToolBar>
#include <QToolButton>
#include <QTreeView>

namespace Qafl::Painter
{
    namespace
    {
        // DESIGN.md section 4.
        constexpr qreal RadiusSmall = 4.0; // checkbox
        constexpr qreal RadiusControl = 6.0; // buttons, inputs
        constexpr qreal RadiusSearch = 8.0; // the main search box (DESIGN.md section 5)
        constexpr qreal RadiusUnlock = 10.0;

        qreal inputRadius(const QWidget* widget)
        {
            if (widget && widget->property("qaflUnlockPassword").toBool()) {
                return RadiusUnlock;
            }
            return widget && widget->objectName() == QLatin1String("searchEdit") ? RadiusSearch : RadiusControl;
        }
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

        // ----------------------------------------------------------------- motion
        // Animated 0..1 progress for a state of `widget` (DESIGN.md section 14). Without a
        // widget (or for item views, which paint many things) the state just switches.
        qreal hoverValue(const QWidget* widget, bool on, quintptr subKey = 0)
        {
            return Motion::value(widget, Motion::Channel::Hover, on, Motion::Duration::Hover, -1, subKey);
        }

        qreal pressValue(const QWidget* widget, bool on)
        {
            return Motion::value(
                widget, Motion::Channel::Press, on, Motion::Duration::PressIn, Motion::Duration::PressOut);
        }

        qreal focusValue(const QWidget* widget, bool on)
        {
            return Motion::value(widget, Motion::Channel::Focus, on, Motion::Duration::Focus);
        }

        qreal checkValue(const QWidget* widget, bool on)
        {
            return Motion::value(widget, Motion::Channel::Check, on, Motion::Duration::State);
        }

        QColor withAlpha(QColor color, qreal alpha)
        {
            color.setAlphaF(static_cast<float>(color.alphaF() * qBound<qreal>(0.0, alpha, 1.0)));
            return color;
        }

        // The widget that owns an animation. Item views paint many indicators (row checkboxes)
        // with one widget, so those switch instantly instead of sharing one animation.
        const QWidget* ownWidget(const QWidget* widget)
        {
            return qobject_cast<const QAbstractItemView*>(widget) ? nullptr : widget;
        }

        // ---------------------------------------------------------------- buttons
        bool drawButtonPanel(const QStyleOption* option, QPainter* p, const QWidget* widget)
        {
            auto button = qstyleoption_cast<const QStyleOptionButton*>(option);
            if (!button) {
                return false; // tool buttons etc. keep the upstream painting for now
            }
            const Tokens t = current();
            const bool enabled = option->state & QStyle::State_Enabled;
            const bool unlock = widget && widget->property("qaflUnlockPrimary").toBool();
            const bool primary = unlock || (widget && widget->property("qaflPrimaryButton").toBool());
            const bool isDefault = (primary || (button->features & QStyleOptionButton::DefaultButton)) && enabled;
            const qreal radius = unlock ? RadiusUnlock : (primary ? RadiusContainer : RadiusControl);
            const bool isFlat = button->features & QStyleOptionButton::Flat;
            const bool on = option->state & QStyle::State_On;
            const QWidget* w = enabled ? ownWidget(widget) : nullptr;
            const qreal hover = hoverValue(w, enabled && (option->state & QStyle::State_MouseOver));
            const qreal down = pressValue(w, enabled && (option->state & QStyle::State_Sunken));
            const qreal focus = focusValue(w, keyboardFocus(option));

            // Rest, hover and pressed looks; the animation blends between them.
            QColor rest = c(t.bgControl), hovered = c(t.bgControlHover), pressed = c(t.borderSubtle);
            QColor border = c(t.borderSubtle);
            if (isDefault) {
                rest = c(t.accent);
                hovered = pressed = c(t.accentHover);
            } else if (on) {
                // Toggle "on" (e.g. generator A-Z): calm subtle fill + accent border.
                rest = c(t.accentSubtle);
                hovered = pressed = c(t.accentSelected);
                border = c(t.accent);
            } else if (isFlat) {
                rest = withAlpha(hovered, 0.0);
                border = Qt::transparent;
                if (hover <= 0.0 && down <= 0.0) {
                    return true; // flat, idle: nothing to draw
                }
            }
            QColor fill = Motion::blend(Motion::blend(rest, hovered, hover), pressed, down);
            if (isDefault) {
                border = fill;
            }
            if (!enabled) {
                fill = c(t.bgControl);
                border = c(t.borderSubtle);
            }

            p->save();
            p->setRenderHint(QPainter::Antialiasing);
            QRect r = option->rect;
            if (focus > 0.0) {
                // 2px accent ring, 1px gap, then the button (DESIGN.md section 4 "Focus").
                strokeRounded(p, r, radius, withAlpha(c(t.accent), focus), 2.0);
                r.adjust(3, 3, -3, -3);
                fillRounded(p, QRectF(r), radius - 2, fill);
            } else {
                fillRounded(p, QRectF(r), radius, fill);
                strokeRounded(p, r, radius, border, 1.0);
            }
            p->restore();
            return true;
        }

        // ---------------------------------------------------------------- inputs
        bool drawLineEditFrame(const QStyleOption* option, QPainter* p, const QWidget* widget)
        {
            const Tokens t = current();
            const bool enabled = option->state & QStyle::State_Enabled;
            const QWidget* w = enabled ? ownWidget(widget) : nullptr;
            const qreal focus = focusValue(w, enabled && (option->state & QStyle::State_HasFocus));
            const qreal hover = hoverValue(w, enabled && (option->state & QStyle::State_MouseOver));
            p->save();
            p->setRenderHint(QPainter::Antialiasing);
            if (widget && widget->property("qaflUnlockError").toBool()) {
                strokeRounded(p, option->rect, inputRadius(widget), c(t.danger), focus > 0.0 ? 2.0 : 1.0);
                p->restore();
                return true;
            }
            if (focus < 1.0) {
                const QColor rest = c(enabled ? t.borderInput : t.borderSubtle);
                strokeRounded(p, option->rect, inputRadius(widget), Motion::blend(rest, c(t.textSecondary), hover), 1.0);
            }
            if (focus > 0.0) {
                // The 2px accent focus border fades in over the normal one.
                strokeRounded(p, option->rect, inputRadius(widget), withAlpha(c(t.accent), focus), 2.0);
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
            fillRounded(p, QRectF(option->rect), inputRadius(widget), c(enabled ? t.bgSurface : t.bgWindow));
            p->restore();
            if (panel->lineWidth > 0) {
                drawLineEditFrame(option, p, widget);
            }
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

        bool drawCheckBox(const QStyleOption* option, QPainter* p, const QWidget* widget)
        {
            const Tokens t = current();
            const bool enabled = option->state & QStyle::State_Enabled;
            const bool partial = option->state & QStyle::State_NoChange;
            const bool down = option->state & QStyle::State_Sunken;
            const QWidget* w = enabled ? ownWidget(widget) : nullptr;
            const qreal hover = hoverValue(w, enabled && (option->state & QStyle::State_MouseOver));
            const qreal check = checkValue(w, (option->state & QStyle::State_On) || partial);
            const qreal focus = focusValue(w, keyboardFocus(option));

            // Square box, centred in the indicator rect.
            const int side = qMin(option->rect.width(), option->rect.height());
            QRect r(0, 0, side, side);
            r.moveCenter(option->rect.center());

            p->save();
            p->setRenderHint(QPainter::Antialiasing);
            if (check < 1.0) {
                // Empty box (fades out as the accent fill fades in).
                fillRounded(p, QRectF(r), RadiusSmall, c(down ? t.accentSubtle : (enabled ? t.bgSurface : t.bgWindow)));
                const QColor rest = c(enabled ? t.borderInput : t.borderSubtle);
                strokeRounded(p, r, RadiusSmall, Motion::blend(rest, c(t.accent), hover), 1.0);
            }
            if (check > 0.0) {
                QColor fill = Motion::blend(c(t.accent), c(t.accentHover), down ? 1.0 : hover);
                if (!enabled) {
                    fill = c(t.borderStrong);
                }
                fillRounded(p, QRectF(r), RadiusSmall, withAlpha(fill, check));
                // The mark grows from 60% to full size while it fades in.
                const QColor mark = withAlpha(c(enabled ? t.accentOn : t.bgSurface), check);
                const qreal scale = 0.6 + 0.4 * check;
                QRectF markRect(0, 0, side * scale, side * scale);
                markRect.moveCenter(QRectF(r).center());
                if (partial) {
                    const qreal y = markRect.center().y() + 0.5;
                    p->setPen(QPen(mark, qMax<qreal>(1.5, side / 9.0), Qt::SolidLine, Qt::RoundCap));
                    p->drawLine(QPointF(markRect.left() + markRect.width() * 0.28, y),
                                QPointF(markRect.right() - markRect.width() * 0.28, y));
                } else {
                    drawCheckMark(p, markRect, mark);
                }
            }
            if (focus > 0.0) {
                strokeRounded(p, r.adjusted(-3, -3, 3, 3), RadiusSmall + 2, withAlpha(c(t.accent), focus), 2.0);
            }
            p->restore();
            return true;
        }

        bool drawRadio(const QStyleOption* option, QPainter* p, const QWidget* widget)
        {
            const Tokens t = current();
            const bool enabled = option->state & QStyle::State_Enabled;
            const QWidget* w = enabled ? ownWidget(widget) : nullptr;
            const qreal hover = hoverValue(w, enabled && (option->state & QStyle::State_MouseOver));
            const qreal check = checkValue(w, option->state & QStyle::State_On);
            const qreal focus = focusValue(w, keyboardFocus(option));
            const int side = qMin(option->rect.width(), option->rect.height());
            QRectF r(0, 0, side, side);
            r.moveCenter(QRectF(option->rect).center());

            p->save();
            p->setRenderHint(QPainter::Antialiasing);
            if (check < 1.0) {
                p->setBrush(c(enabled ? t.bgSurface : t.bgWindow));
                const QColor rest = c(enabled ? t.borderInput : t.borderSubtle);
                p->setPen(QPen(Motion::blend(rest, c(t.accent), hover), 1.0));
                p->drawEllipse(r.adjusted(0.5, 0.5, -0.5, -0.5));
            }
            if (check > 0.0) {
                p->setPen(Qt::NoPen);
                QColor fill = Motion::blend(c(t.accent), c(t.accentHover), hover);
                if (!enabled) {
                    fill = c(t.borderStrong);
                }
                p->setBrush(withAlpha(fill, check));
                p->drawEllipse(r);
                // The dot shrinks into place from the full circle as the radio turns on.
                p->setBrush(withAlpha(c(enabled ? t.accentOn : t.bgSurface), check));
                const qreal dot = side * (0.36 + 0.3 * (1.0 - check));
                p->drawEllipse(r.center(), dot / 2, dot / 2);
            }
            if (focus > 0.0) {
                p->setBrush(Qt::NoBrush);
                p->setPen(QPen(withAlpha(c(t.accent), focus), 2.0));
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
        const QAbstractItemView* sidebarView(const QWidget* widget)
        {
            if (widget && (widget->objectName() == QLatin1String("groupView")
                           || widget->objectName() == QLatin1String("tagView")
                           || widget->property("qaflSettingsCategories").toBool())) {
                return qobject_cast<const QAbstractItemView*>(widget);
            }
            return nullptr;
        }

        qreal itemHover(const QWidget* view, const QStyleOption* option, const QModelIndex& index, bool selected)
        {
            // All cells of a row share one animation.
            const auto rowKey = static_cast<quintptr>(qHashMulti(0, index.row(), index.parent().row(), index.internalId()));
            bool hovered = option->state & QStyle::State_MouseOver;
            if (const auto sidebar = sidebarView(view); qobject_cast<const QTreeView*>(sidebar)) {
                // The disclosure and content passes receive different hover flags. Use the row in both.
                const auto viewport = sidebar->viewport();
                const auto cursor = viewport->mapFromGlobal(QCursor::pos());
                hovered = viewport->underMouse() && cursor.y() >= option->rect.top()
                          && cursor.y() <= option->rect.bottom();
            }
            return hoverValue(view, !selected && hovered && (option->state & QStyle::State_Enabled), rowKey);
        }

        void drawSidebarPill(const QStyleOption* option,
                             QPainter* p,
                             const QAbstractItemView* view,
                             bool selected,
                             qreal hover)
        {
            const bool shellFolders = view->property("qaflShellFolders").toBool();
            if (shellFolders && view->property("qaflShellSuppressSelection").toBool()) {
                selected = false;
            }
            if (!selected && hover <= 0.0) {
                return;
            }
            const QRect row(0, option->rect.y(), view->viewport()->width(), option->rect.height());
            const auto t = current();
            p->save();
            // Qt paints a tree's branch and item separately. Clip each pass to its part of the pill.
            if (qobject_cast<const QTreeView*>(view)) {
                p->setClipRect(option->rect, Qt::IntersectClip);
            }
            p->setRenderHint(QPainter::Antialiasing);
            fillRounded(p,
                        row.adjusted(4, 1, -4, -1),
                        shellFolders ? 8.0 : RadiusControl,
                        selected ? c(shellFolders ? t.accentSubtle : t.accentSelected)
                                 : withAlpha(c(t.bgControlHover), hover));
            if (shellFolders && selected) {
                const bool rtl = option->direction == Qt::RightToLeft;
                const int barX = rtl ? row.right() - 4 - SelectionBarWidth + 1 : row.left() + 4;
                fillRounded(p,
                            QRectF(barX, row.top() + 9, SelectionBarWidth, qMax(8, row.height() - 18)),
                            SelectionBarWidth / 2.0,
                            c(t.accent));
            }
            p->restore();
        }

        void drawBranchIndicator(const QStyleOption* option, QPainter* p, const QWidget* widget)
        {
            if (const auto view = sidebarView(widget)) {
                // Paint under the chevron in the same branch rectangle that Qt uses for the arrow.
                const auto index = view->indexAt(
                    QPoint(view->viewport()->rect().center().x(), option->rect.center().y()));
                const bool selected = option->state & QStyle::State_Selected;
                drawSidebarPill(option, p, view, selected, itemHover(view, option, index, selected));
            }
            if (!(option->state & QStyle::State_Children)) {
                return;
            }

            constexpr qreal HalfSize = 4.0;
            constexpr qreal HalfDepth = 2.0;
            const auto center = QRectF(option->rect).center();
            QPainterPath chevron;
            if (option->state & QStyle::State_Open) {
                chevron.moveTo(center + QPointF(-HalfSize, -HalfDepth));
                chevron.lineTo(center + QPointF(0, HalfDepth));
                chevron.lineTo(center + QPointF(HalfSize, -HalfDepth));
            } else {
                const qreal depth = option->direction == Qt::RightToLeft ? -HalfDepth : HalfDepth;
                chevron.moveTo(center + QPointF(-depth, -HalfSize));
                chevron.lineTo(center + QPointF(depth, 0));
                chevron.lineTo(center + QPointF(-depth, HalfSize));
            }
            p->save();
            p->setRenderHint(QPainter::Antialiasing);
            p->setPen(QPen(c(current().textSecondary), 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p->setBrush(Qt::NoBrush);
            p->drawPath(chevron);
            p->restore();
        }

        bool drawItemViewItem(const QStyleOption* option, QPainter* p, const QWidget* widget)
        {
            auto vopt = qstyleoption_cast<const QStyleOptionViewItem*>(option);
            if (!vopt) {
                return false;
            }
            const Tokens t = current();
            const bool selected = option->state & QStyle::State_Selected;
            const qreal hover = itemHover(widget, option, vopt->index, selected);

            if (vopt->backgroundBrush.style() != Qt::NoBrush) {
                p->fillRect(option->rect, vopt->backgroundBrush);
            }
            if (const auto view = sidebarView(widget)) {
                drawSidebarPill(option, p, view, selected, hover);
                return true;
            }
            if (selected) {
                // Highlight here is the view's selection color (qafl.qss: accent.selected).
                p->fillRect(option->rect, option->palette.color(QPalette::Active, QPalette::Highlight));
            } else if (hover > 0.0) {
                p->fillRect(option->rect, withAlpha(c(t.bgControlHover), hover));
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
                p->save();
                if (atViewEdge) {
                    // Qt clips item painting to the (indented) cell, which would hide a bar placed
                    // in the expand-arrow area. Lift that clip for the bar only; the window's own
                    // update region still limits what gets painted.
                    p->setClipping(false);
                }
                if (qobject_cast<const EntryView*>(widget)) {
                    p->fillRect(QRect(left, option->rect.top(), SelectionBarWidth, option->rect.height()), c(t.accent));
                } else {
                    const QRectF bar(left, option->rect.top() + 2, SelectionBarWidth, option->rect.height() - 4);
                    p->setRenderHint(QPainter::Antialiasing);
                    fillRounded(p, bar, SelectionBarWidth / 2.0, c(t.accent));
                }
                p->restore();
            }
            return true;
        }

        bool drawMenuBarItem(const QStyleOption* option, QPainter* p, const QWidget* widget)
        {
            const auto item = qstyleoption_cast<const QStyleOptionMenuItem*>(option);
            if (!item) {
                return false;
            }
            const auto t = current();
            const bool enabled = item->state & QStyle::State_Enabled;
            p->save();
            p->fillRect(item->rect, c(t.bgWindow));
            if (enabled && (item->state & (QStyle::State_Selected | QStyle::State_Sunken | QStyle::State_MouseOver))) {
                p->setRenderHint(QPainter::Antialiasing);
                fillRounded(p, item->rect.adjusted(0, 2, 0, -2), RadiusControl, c(t.bgControlHover));
            }
            int alignment = Qt::AlignCenter | Qt::TextShowMnemonic | Qt::TextSingleLine;
            if (widget) {
                p->setFont(widget->font());
                if (!widget->style()->styleHint(QStyle::SH_UnderlineShortcut, item, widget)) {
                    alignment |= Qt::TextHideMnemonic;
                }
            }
            p->setPen(c(enabled ? t.textPrimary : t.textDisabled));
            p->drawText(item->rect, alignment, item->text);
            p->restore();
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

        bool drawTabShape(const QStyleOption* option, QPainter* p, const QWidget* widget)
        {
            auto tab = qstyleoption_cast<const QStyleOptionTab*>(option);
            Qt::Edge inner;
            if (!tab || !tabInnerEdge(tab->shape, inner)) {
                return false;
            }
            const Tokens t = current();
            const bool selected = option->state & QStyle::State_Selected;
            const auto tabKey = static_cast<quintptr>(qHashMulti(0, option->rect.x(), option->rect.y()));
            const qreal hover = hoverValue(
                widget,
                !selected && (option->state & QStyle::State_Enabled) && (option->state & QStyle::State_MouseOver),
                tabKey);
            const bool vertical = inner == Qt::LeftEdge || inner == Qt::RightEdge;

            p->save();
            p->setRenderHint(QPainter::Antialiasing);
            if (hover > 0.0) {
                // Soft hover pill, kept clear of the page border that the tabs overlap.
                QRect pill = option->rect.adjusted(2, 2, -2, -2);
                pill = pill.marginsRemoved(QMargins(inner == Qt::LeftEdge ? 2 : 0,
                                                    inner == Qt::TopEdge ? 2 : 0,
                                                    inner == Qt::RightEdge ? 2 : 0,
                                                    inner == Qt::BottomEdge ? 2 : 0));
                fillRounded(p, QRectF(pill), RadiusControl, withAlpha(c(t.bgControlHover), hover));
            }
            if (selected) {
                // 2px accent underline on the page border, inset from the tab's sides.
                // When the selected tab changes, the underline slides over to it.
                QRect line = edgeStrip(option->rect, inner, 2);
                line = vertical ? line.adjusted(0, 4, 0, -4) : line.adjusted(4, 0, -4, 0);
                const QRectF glide = Motion::rect(widget, QRectF(line), Motion::Duration::State);
                fillRounded(p, glide, 1.0, c(t.accent));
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
            const qreal active =
                hoverValue(widget, enabled && (dragging || (option->state & QStyle::State_MouseOver)));

            p->fillRect(option->rect, scrollTrackColor(option, widget));
            if (!(bar->subControls & QStyle::SC_ScrollBarSlider) || bar->minimum == bar->maximum) {
                return true;
            }
            const QRect slider = style->subControlRect(QStyle::CC_ScrollBar, bar, QStyle::SC_ScrollBarSlider, widget);
            const qreal thick = ScrollThumbIdle + (ScrollThumbActive - ScrollThumbIdle) * active;
            QRectF thumb;
            if (bar->orientation == Qt::Horizontal) {
                thumb = QRectF(slider.left() + 2, slider.top() + (slider.height() - thick) / 2.0, slider.width() - 4, thick);
            } else {
                thumb = QRectF(slider.left() + (slider.width() - thick) / 2.0, slider.top() + 2, thick, slider.height() - 4);
            }
            // Idle thumb in border.input (>= 3:1 on surfaces), hover / drag in text.secondary.
            QColor color = Motion::blend(c(t.borderInput), c(t.textSecondary), active);
            if (!enabled) {
                color = c(t.borderStrong);
            }
            p->save();
            p->setRenderHint(QPainter::Antialiasing);
            fillRounded(p, thumb, thick / 2.0, color);
            p->restore();
            return true;
        }


        // ---------------------------------------------------------------- tool buttons
        // Set while the upstream code paints a tool button's label after Qafl painted its
        // panel, so the upstream panel (PE_PanelButtonTool) is skipped.
        thread_local bool g_toolButtonPanelDone = false;

        QIcon tintedToolButtonIcon(const QStyleOptionToolButton* button, const QPainter* p, const QColor& color)
        {
            const qreal dpr = p->device() ? p->device()->devicePixelRatioF() : 1.0;
            const auto state = (button->state & QStyle::State_On) ? QIcon::On : QIcon::Off;
            QPixmap pm = button->icon.pixmap(button->iconSize, dpr, QIcon::Normal, state);
            if (pm.isNull()) {
                return button->icon;
            }
            QImage img = pm.toImage().convertToFormat(QImage::Format_ARGB32_Premultiplied);
            {
                QPainter ip(&img);
                ip.setCompositionMode(QPainter::CompositionMode_SourceIn);
                ip.fillRect(img.rect(), color);
            }
            QPixmap tinted = QPixmap::fromImage(img);
            tinted.setDevicePixelRatio(pm.devicePixelRatio());
            QIcon icon;
            for (const auto mode : {QIcon::Normal, QIcon::Active}) {
                icon.addPixmap(tinted, mode, QIcon::On);
                icon.addPixmap(tinted, mode, QIcon::Off);
            }
            return icon;
        }

        bool drawToolButton(const QStyleOptionComplex* option, QPainter* p, const QWidget* widget, const QStyle* style)
        {
            auto button = qstyleoption_cast<const QStyleOptionToolButton*>(option);
            if (!button || !style || g_toolButtonPanelDone) {
                return false;
            }
            const Tokens t = current();
            const bool enabled = option->state & QStyle::State_Enabled;
            const bool on = option->state & QStyle::State_On;
            const bool flat = (option->state & QStyle::State_AutoRaise)
                              || (widget && qobject_cast<const QToolBar*>(widget->parentWidget()));
            const bool reveal = widget && widget->objectName() == QLatin1String("togglePasswordButton");
            const bool favorite = widget && widget->objectName() == QLatin1String("qaflFavoriteButton");
            const QWidget* w = enabled ? ownWidget(widget) : nullptr;
            const qreal hover = hoverValue(w, enabled && (option->state & QStyle::State_MouseOver));
            const qreal down = pressValue(w, enabled && (option->state & QStyle::State_Sunken));
            const qreal focus = focusValue(w, keyboardFocus(option));

            // Ghost / tool button (DESIGN.md section 5): transparent, hover bg.control-hover,
            // checked accent.subtle. Tool buttons outside toolbars look like secondary buttons.
            QColor rest = c(t.bgControl), hovered = c(t.bgControlHover), pressed = c(t.borderSubtle);
            if (reveal) {
                rest = on ? hovered : withAlpha(hovered, 0.0);
            } else if (on) {
                rest = c(t.accentSubtle);
                hovered = pressed = c(t.accentSelected);
            } else if (flat) {
                rest = withAlpha(hovered, 0.0);
            }
            QColor fill = Motion::blend(rest, hovered, hover);
            if (!reveal) {
                fill = Motion::blend(fill, pressed, down);
            }
            if (!enabled) {
                fill = (flat && !on) ? Qt::transparent : (reveal ? rest : c(t.bgControl));
            }

            p->save();
            p->setRenderHint(QPainter::Antialiasing);
            QRect r = option->rect;
            if (focus > 0.0) {
                strokeRounded(p, r, RadiusControl, withAlpha(c(t.accent), focus), 2.0);
                r.adjust(3, 3, -3, -3);
                fillRounded(p, QRectF(r), RadiusControl - 2, fill);
            } else if (fill.alpha() > 0) {
                fillRounded(p, QRectF(r), RadiusControl, fill);
            }
            p->restore();

            // The upstream code paints the label (icon, text, menu arrow); its panel is skipped.
            QStyleOptionToolButton label = *button;
            if (enabled && (on || reveal) && !favorite) {
                label.icon = tintedToolButtonIcon(button, p, c(reveal ? t.textSecondary : t.accentSubtleText));
            }
            g_toolButtonPanelDone = true;
            style->drawComplexControl(QStyle::CC_ToolButton, &label, p, widget);
            g_toolButtonPanelDone = false;
            return true;
        }

        // ---------------------------------------------------------------- list headers
        // Lists / tables (DESIGN.md section 5): header on the list's own background, bottom
        // border only, no column lines. Vertical headers keep the upstream look.
        bool drawHeaderSection(const QStyleOption* option, QPainter* p, const QWidget* widget)
        {
            auto header = qstyleoption_cast<const QStyleOptionHeader*>(option);
            if (!header || header->orientation != Qt::Horizontal) {
                return false;
            }
            const Tokens t = current();
            QColor bg = option->palette.color(QPalette::Base);
            if (auto view = widget ? qobject_cast<const QAbstractItemView*>(widget->parentWidget()) : nullptr) {
                bg = view->viewport()->palette().color(view->viewport()->backgroundRole());
            }
            if ((option->state & QStyle::State_Enabled) && (option->state & QStyle::State_MouseOver)) {
                bg = c(t.bgControlHover);
            }
            p->fillRect(option->rect, bg);
            const QRect r = option->rect;
            p->fillRect(QRect(r.left(), r.bottom(), r.width(), 1), c(t.borderSubtle));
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
            return drawButtonPanel(option, painter, widget);
        case QStyle::PE_FrameLineEdit:
            return drawLineEditFrame(option, painter, widget);
        case QStyle::PE_PanelLineEdit:
            return drawLineEditPanel(option, painter, widget);
        case QStyle::PE_IndicatorCheckBox:
            return drawCheckBox(option, painter, widget);
        case QStyle::PE_IndicatorRadioButton:
            return drawRadio(option, painter, widget);
        case QStyle::PE_FrameGroupBox:
            return drawGroupBoxFrame(option, painter);
        case QStyle::PE_PanelItemViewItem:
            return drawItemViewItem(option, painter, widget);
        case QStyle::PE_PanelItemViewRow:
            return qobject_cast<const QTreeView*>(sidebarView(widget)) != nullptr;
        case QStyle::PE_IndicatorBranch:
            drawBranchIndicator(option, painter, widget);
            return true;
        case QStyle::PE_FrameFocusRect:
            return drawFocusRect(option, painter);
        case QStyle::PE_FrameTabWidget:
            return drawTabWidgetFrame(option, painter);
        case QStyle::PE_FrameTabBarBase:
            return drawTabBarBase(option, painter);
        case QStyle::PE_PanelButtonTool:
        case QStyle::PE_FrameButtonTool:
            return g_toolButtonPanelDone; // Qafl already painted the tool button panel
        case QStyle::PE_IndicatorToolBarSeparator:
            return true; // toolbar groups are split by space, not lines (DESIGN.md section 5)
        default:
            return false;
        }
    }

    bool drawControl(QStyle::ControlElement element,
                     const QStyleOption* option,
                     QPainter* painter,
                     const QWidget* widget)
    {
        if (!isActive() || !option || !painter) {
            return false;
        }
        if (element == QStyle::CE_TabBarTabShape) {
            return drawTabShape(option, painter, widget);
        }
        if (element == QStyle::CE_HeaderSection) {
            return drawHeaderSection(option, painter, widget);
        }
        if (element == QStyle::CE_MenuBarItem) {
            return drawMenuBarItem(option, painter, widget);
        }
        if (element == QStyle::CE_MenuBarEmptyArea) {
            painter->fillRect(option->rect, c(current().bgWindow));
            return true;
        }
        if (element == QStyle::CE_Splitter) {
            const auto& rect = option->rect;
            const bool horizontal = option->state & QStyle::State_Horizontal;
            const QRect line = horizontal ? QRect(rect.center().x(), rect.y(), 1, rect.height())
                                          : QRect(rect.x(), rect.center().y(), rect.width(), 1);
            painter->fillRect(line, c(current().borderSubtle));
            return true;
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
        if (control == QStyle::CC_ToolButton) {
            return drawToolButton(option, painter, widget, style);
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
        if (element == QStyle::CE_ItemViewItem) {
            const auto item = qstyleoption_cast<const QStyleOptionViewItem*>(option);
            const auto view = item ? sidebarView(item->widget) : nullptr;
            const auto model = view ? qobject_cast<TagModel*>(view->model()) : nullptr;
            if (model && item->index.isValid() && model->itemType(item->index) == TagModel::DEFAULT_SEARCH) {
                // Use the built-in queries as keys so labels can be translated.
                static const QHash<QString, QString> searchIcons{{QString(), QStringLiteral("dialog-close")},
                                                                {QStringLiteral("*"), QStringLiteral("list")},
                                                                {QStringLiteral("is:expired"), QStringLiteral("entry-expire")},
                                                                {QStringLiteral("is:weak"), QStringLiteral("shield-alert")},
                                                                {QStringLiteral("has:totp"), QStringLiteral("totp")}};
                const auto icon = searchIcons.constFind(item->index.data(Qt::UserRole).toString());
                if (icon != searchIcons.cend()) {
                    storage.item = *item;
                    storage.item.icon = icons()->icon(*icon);
                    if (icon.key().isEmpty()) {
                        // TagView makes Clear Search current at startup. Keep it navigable while
                        // omitting selection and current-row styling, including the focus frame.
                        storage.item.state &= ~(QStyle::State_Selected | QStyle::State_HasFocus);
                    }
                    return &storage.item;
                }
            }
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
        if (element == QStyle::CE_HeaderLabel) {
            auto header = qstyleoption_cast<const QStyleOptionHeader*>(option);
            if (!header || header->orientation != Qt::Horizontal || !(header->state & QStyle::State_Enabled)) {
                return option;
            }
            // Header captions in text.secondary (DESIGN.md section 5).
            storage.header = *header;
            const QColor text = c(current().textSecondary);
            storage.header.palette.setColor(QPalette::ButtonText, text);
            storage.header.palette.setColor(QPalette::WindowText, text);
            return &storage.header;
        }
        if (element != QStyle::CE_PushButtonLabel) {
            return option;
        }
        auto button = qstyleoption_cast<const QStyleOptionButton*>(option);
        if (!button || !(button->state & QStyle::State_Enabled)) {
            return option;
        }
        const Tokens t = current();
        const bool isDefault = (button->features & QStyleOptionButton::DefaultButton)
            || (button->styleObject && (button->styleObject->property("qaflUnlockPrimary").toBool()
                                        || button->styleObject->property("qaflPrimaryButton").toBool()));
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
