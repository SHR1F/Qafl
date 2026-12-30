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

#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflMotion.h"

#include "gui/styles/qafl/QaflPalette.h"
#include "gui/Icons.h"
#include "gui/entry/EntryView.h"
#include "gui/tag/TagModel.h"

#include <QAbstractButton>
#include <QAbstractItemView>
#include <QAbstractScrollArea>
#include <QAbstractSpinBox>
#include <QComboBox>
#include <QCursor>
#include <QFocusEvent>
#include <QHash>
#include <QLineEdit>
#include <QList>
#include <QListView>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QPixmap>
#include <QPixmapCache>
#include <QScrollBar>
#include <QSplitter>
#include <QStyleOption>
#include <QStyleOptionComboBox>
#include <QStyleOptionFrame>
#include <QStyleOptionSpinBox>
#include <QStyleOptionViewItem>
#include <QTabBar>
#include <QTextLayout>
#include <QToolBar>
#include <QToolButton>
#include <QTreeView>
#include <QTextOption>
#include <QWidget>

#include <cmath>

namespace Qafl
{
    void repolish(QWidget* widget)
    {
        if (!widget || !widget->style()) {
            return;
        }
        widget->style()->unpolish(widget);
        widget->style()->polish(widget);
        widget->update();
    }
} // namespace Qafl

namespace Qafl::Painter
{
    bool shouldDrawFocusRing(const QStyleOption* option)
    {
        if (!option || !(option->state & QStyle::State_Enabled) || !(option->state & QStyle::State_HasFocus)) {
            return false;
        }
        return Settings::alwaysShowFocusRings() || (option->state & QStyle::State_KeyboardFocusChange);
    }

    bool shouldDrawFocusRing(const QWidget* widget)
    {
        if (!widget || !widget->isEnabled() || !widget->hasFocus()) {
            return false;
        }
        if (Settings::alwaysShowFocusRings()) {
            return true;
        }
        const auto* window = widget->window();
        return window && window->testAttribute(Qt::WA_KeyboardFocusChange);
    }

    namespace
    {
        constexpr auto UsesKeys = "qaflUsesKeys";
        constexpr auto SeeThrough = "qaflSeeThrough";

        class KeyFollower final : public QObject
        {
        public:
            using QObject::QObject;

            bool eventFilter(QObject* watched, QEvent* event) override
            {
                auto* view = static_cast<QWidget*>(parent());
                const auto set = [view](bool keys) {
                    if (view->property(UsesKeys).toBool() == keys) {
                        return;
                    }
                    view->setProperty(UsesKeys, keys);
                    if (auto* list = qobject_cast<QAbstractItemView*>(view)) {
                        list->viewport()->update();
                    } else {
                        repolish(view); // its ring comes from the style sheet
                    }
                };
                if (event->type() == QEvent::KeyPress && watched == view) {
                    set(true);
                } else if (event->type() == QEvent::MouseButtonPress) {
                    set(false);
                } else if (event->type() == QEvent::FocusIn && watched == view) {
                    const auto reason = static_cast<QFocusEvent*>(event)->reason();
                    // A menu or another window gives the focus back to the list as it was.
                    if (reason != Qt::PopupFocusReason && reason != Qt::ActiveWindowFocusReason) {
                        set(reason == Qt::TabFocusReason || reason == Qt::BacktabFocusReason);
                    }
                }
                return QObject::eventFilter(watched, event);
            }
        };
    } // namespace

    void followKeys(QAbstractItemView* view)
    {
        auto* follower = new KeyFollower(view);
        view->installEventFilter(follower);
        view->viewport()->installEventFilter(follower);
    }

    void followKeys(QAbstractButton* words)
    {
        if (!words->property(UsesKeys).isValid()) {
            words->setProperty(UsesKeys, false);
            words->installEventFilter(new KeyFollower(words));
        }
    }

    void forgetKeys(const QWidget* window)
    {
        for (auto* button : window->findChildren<QAbstractButton*>()) {
            if (button->property(UsesKeys).toBool()) {
                button->setProperty(UsesKeys, false);
                repolish(button);
            }
        }
    }

    void seeThrough(QScrollBar* bar)
    {
        bar->setAttribute(Qt::WA_OpaquePaintEvent, false);
        bar->setProperty(SeeThrough, true);
    }

    bool shouldDrawRowRing(const QStyleOptionViewItem& option)
    {
        return option.state.testFlag(QStyle::State_HasFocus)
               && (Settings::alwaysShowFocusRings() || (option.widget && option.widget->property(UsesKeys).toBool()));
    }

    void drawWrapped(QPainter* painter, const QRect& rect, int alignment, const QString& text)
    {
        const bool shortcut = alignment & (Qt::TextShowMnemonic | Qt::TextHideMnemonic) && text.contains(QLatin1Char('&'));
        if (!(alignment & Qt::TextWordWrap) || !text.isRightToLeft() || shortcut) {
            painter->drawText(rect, alignment, text);
            return;
        }
        const QFont font(painter->font(), painter->device());
        QTextOption option(Qt::AlignAbsolute | (alignment & Qt::AlignHCenter ? Qt::AlignHCenter : alignment & Qt::AlignRight ? Qt::AlignRight : Qt::AlignLeft));
        option.setTextDirection(Qt::RightToLeft);
        option.setWrapMode(QTextOption::WordWrap);
        QTextLayout layout(QString(text).replace(QLatin1Char('\n'), QChar::LineSeparator), font);
        layout.setTextOption(option);
        // The same height that QPainter and QFontMetrics give the lines.
        const qreal leading = QFontMetricsF(font).leading();
        qreal height = -leading;
        layout.beginLayout();
        for (auto line = layout.createLine(); line.isValid(); line = layout.createLine()) {
            line.setLineWidth(rect.width());
            height += leading;
            line.setPosition(QPointF(0, height));
            height += line.height();
        }
        layout.endLayout();
        const qreal top = alignment & Qt::AlignVCenter  ? rect.top() + (rect.height() - height) / 2
                          : alignment & Qt::AlignBottom ? rect.top() + rect.height() - height
                                                        : rect.top();
        layout.draw(painter, QPointF(rect.left(), top));
    }

    void drawFocusRing(QPainter& painter, const QRectF& rect, qreal radius, bool outerOffset, const QColor& color)
    {
        if (rect.isEmpty()) {
            return;
        }
        const qreal width = focusRingWidth();
        const qreal half = width / 2.0;
        const qreal delta = outerOffset ? (Metrics::FocusRingOffset + half) : -half;
        const qreal ringRadius = outerOffset ? (radius + delta) : qMax<qreal>(0.0, radius - half);
        painter.save();
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(color.isValid() ? color : QColor(current().accent), width));
        painter.setBrush(Qt::NoBrush);
        painter.drawRoundedRect(rect.adjusted(-delta, -delta, delta, delta), ringRadius, ringRadius);
        painter.restore();
    }

    void drawRoundFocusRing(QPainter& painter, const QRectF& rect, bool outerOffset, const QColor& color)
    {
        if (rect.isEmpty()) {
            return;
        }
        const qreal width = focusRingWidth();
        const qreal half = width / 2.0;
        const qreal delta = outerOffset ? (Metrics::FocusRingOffset + half) : -half;
        painter.save();
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(QPen(color.isValid() ? color : QColor(current().accent), width));
        painter.setBrush(Qt::NoBrush);
        painter.drawEllipse(rect.adjusted(-delta, -delta, delta, delta));
        painter.restore();
    }

    QPainterPath boltPath(const QRectF& rect, qreal start, qreal end, bool rightToLeft)
    {
        const qreal limit = qMin(rect.width(), rect.height()) / 2.0;
        const qreal left = 2.0 * qBound<qreal>(0.0, rightToLeft ? end : start, limit);
        const qreal right = 2.0 * qBound<qreal>(0.0, rightToLeft ? start : end, limit);
        QPainterPath path(QPointF(rect.left() + left / 2.0, rect.top()));
        path.lineTo(rect.right() - right / 2.0, rect.top());
        path.arcTo(QRectF(rect.right() - right, rect.top(), right, right), 90, -90);
        path.lineTo(rect.right(), rect.bottom() - right / 2.0);
        path.arcTo(QRectF(rect.right() - right, rect.bottom() - right, right, right), 0, -90);
        path.lineTo(rect.left() + left / 2.0, rect.bottom());
        path.arcTo(QRectF(rect.left(), rect.bottom() - left, left, left), 270, -90);
        path.lineTo(rect.left(), rect.top() + left / 2.0);
        path.arcTo(QRectF(rect.left(), rect.top(), left, left), 180, -90);
        path.closeSubpath();
        return path;
    }

    QPainterPath boltPath(const QRectF& rect, bool rightToLeft)
    {
        return boltPath(
            rect, Metrics::sf(Metrics::RadiusBoltStart), Metrics::sf(Metrics::RadiusBoltEnd), rightToLeft);
    }

    void drawPlace(QPainter& painter,
                   const QRectF& row,
                   bool selected,
                   qreal hover,
                   bool focus,
                   bool rightToLeft,
                   bool rail)
    {
        if (!selected && !focus && hover <= 0.005) {
            return;
        }
        const Tokens t = current();
        const qreal end = Metrics::sf(6.0);
        const QRectF body = rail ? row.adjusted(end, 1.0, -end, -1.0)
                                 : row.adjusted(rightToLeft ? end : 0.0, 1.0, rightToLeft ? 0.0 : -end, -1.0);
        const auto shape = [&](qreal inset) {
            const QRectF rect = body.adjusted(inset, inset, -inset, -inset);
            const qreal control = Metrics::sf(Metrics::RadiusControl);
            return rail ? boltPath(rect, control, control, rightToLeft)
                        : boltPath(rect, 0.0, Metrics::sf(Metrics::RadiusBoltEnd), rightToLeft);
        };
        painter.save();
        painter.setRenderHint(QPainter::Antialiasing);
        QColor fill(selected ? t.accentSubtle : t.bgControlHover);
        if (!selected) {
            fill.setAlphaF(fill.alphaF() * qBound<qreal>(0.0, hover, 1.0));
        }
        painter.fillPath(shape(0.0), fill);
        if (focus) {
            const qreal width = focusRingWidth();
            painter.strokePath(shape(width / 2.0 + 0.5), QPen(QColor(t.accent), width));
        } else if (isHighContrast()) {
            QColor edge(selected ? t.accent : t.borderStrong);
            edge.setAlphaF(edge.alphaF() * (selected ? 1.0 : qBound<qreal>(0.0, hover, 1.0)));
            painter.strokePath(shape(0.75), QPen(edge, 1.5));
        }
        painter.restore();
    }

    void clearSheetCorner(QPainter& painter, const QRectF& sheet)
    {
        const Tokens t = current();
        const qreal line = isHighContrast() ? 1.5 : 1.0;
        const qreal radius = Metrics::sf(Metrics::RadiusSheet);
        QPainterPath shape;
        shape.addRoundedRect(sheet.adjusted(line / 2.0, line / 2.0, -line / 2.0, -line / 2.0), radius, radius);
        QPainterPath around;
        around.addRect(sheet);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.fillPath(around.subtracted(shape), QColor(t.bgWindow));
        painter.strokePath(shape, QPen(QColor(isHighContrast() ? t.borderStrong : t.borderSubtle), line));
    }

    void drawSheet(QPainter& painter, const QRectF& rect, bool rightToLeft, qreal openTop, qreal openBottom)
    {
        const Tokens t = current();
        const qreal line = isHighContrast() ? 1.5 : 1.0;
        const QRectF body = rect.adjusted(line / 2.0, line / 2.0, -line / 2.0, -line / 2.0);
        const qreal radius = Metrics::sf(Metrics::RadiusSheet);
        const bool open = openTop >= 0.0 && openBottom > openTop;
        QPainterPath shape;
        shape.addRoundedRect(body, radius, radius);
        // A row at the very end of the sheet meets a straight edge, not a round corner.
        for (const bool top : {true, false}) {
            if (open && (top ? openTop < rect.top() + radius : openBottom > rect.bottom() - radius)) {
                const qreal x = rightToLeft ? body.right() - radius : body.left();
                const qreal y = top ? body.top() : body.bottom() - radius;
                QPainterPath corner;
                corner.addRect(QRectF(x, y, radius, radius));
                shape = shape.united(corner);
            }
        }
        painter.save();
        painter.setRenderHint(QPainter::Antialiasing);
        painter.fillPath(shape, QColor(t.bgSurface));
        if (open) {
            QPainterPath kept;
            kept.addRect(rect);
            QPainterPath gap;
            const qreal edge = 2.0 * line;
            gap.addRect(QRectF(rightToLeft ? rect.right() - edge : rect.left(), openTop, edge, openBottom - openTop));
            painter.setClipPath(kept.subtracted(gap), Qt::IntersectClip);
        }
        painter.strokePath(shape, QPen(QColor(isHighContrast() ? t.borderStrong : t.borderSubtle), line));
        painter.restore();
    }

    void drawItemText(QPainter& painter,
                      const QRectF& rect,
                      const QString& text,
                      const QFont& font,
                      const QColor& color,
                      bool rightToLeft)
    {
        if (text.isEmpty() || rect.width() <= 0) {
            return;
        }
        painter.setFont(font);
        painter.setPen(color);
        QTextOption option(Qt::AlignAbsolute | Qt::AlignVCenter | (rightToLeft ? Qt::AlignRight : Qt::AlignLeft));
        option.setWrapMode(QTextOption::NoWrap);
        option.setTextDirection(text.isRightToLeft() ? Qt::RightToLeft : Qt::LeftToRight);
        painter.drawText(rect, QFontMetricsF(font).elidedText(text, Qt::ElideRight, rect.width()), option);
    }

    void drawPopoverCard(QPainter& painter, const QRectF& cardRect, bool forRows)
    {
        struct PopoverCacheEntry
        {
            QSize size;
            int dprKey = 100;
            quint64 generation = 0;
            bool dark = false;
            bool highContrast = false;
            bool forRows = false;
            QPixmap pixmap;
        };

        const QSize logicalCardSize(qRound(cardRect.width()), qRound(cardRect.height()));
        if (logicalCardSize.isEmpty()) {
            return;
        }
        const qreal dpr = painter.device() ? painter.device()->devicePixelRatioF() : 1.0;
        const int dprKey = qRound(dpr * 100.0);
        const quint64 generation = themeGeneration();
        const bool dark = isDark();
        const bool highContrast = isHighContrast();

        static QList<PopoverCacheEntry> cache;
        const QPixmap* cached = nullptr;
        for (const auto& entry : std::as_const(cache)) {
            if (entry.size == logicalCardSize && entry.dprKey == dprKey && entry.generation == generation
                && entry.dark == dark && entry.highContrast == highContrast && entry.forRows == forRows) {
                cached = &entry.pixmap;
                break;
            }
        }

        if (!cached) {
            const qreal radius = Metrics::sf(Metrics::RadiusContainer);
            constexpr int layers = 6;
            const auto colors = current();
            QColor shadow = dark ? QColor(colors.bgWindow).darker(300) : QColor(colors.textPrimary);

            const QSize logicalTotal(logicalCardSize.width() + popoverShadowMargins.left() + popoverShadowMargins.right(),
                                     logicalCardSize.height() + popoverShadowMargins.top() + popoverShadowMargins.bottom());
            QPixmap pm(qCeil(logicalTotal.width() * dpr), qCeil(logicalTotal.height() * dpr));
            pm.setDevicePixelRatio(dpr);
            pm.fill(Qt::transparent);

            QPainter cp(&pm);
            cp.setRenderHint(QPainter::Antialiasing);
            cp.setPen(Qt::NoPen);
            const QRectF localCard(popoverShadowMargins.left(),
                                   popoverShadowMargins.top(),
                                   logicalCardSize.width(),
                                   logicalCardSize.height());
            for (int i = highContrast ? 0 : layers; i >= 1; --i) {
                const qreal spread = i * 2.0;
                const qreal yOffset = i * 1.5;
                shadow.setAlpha(qRound((layers - i + 1) * (dark ? 7.0 : 4.5)));
                cp.setBrush(shadow);
                const auto bounds = localCard.adjusted(-spread, -spread * 0.25 + yOffset, spread, spread * 0.75 + yOffset);
                cp.drawRoundedRect(bounds, radius + spread * 0.5, radius + spread * 0.5);
            }
            cp.setBrush(QColor(forRows ? colors.bgSurface : colors.bgElevated));
            cp.setPen(QPen(QColor(colors.borderStrong), 1.0));
            cp.drawRoundedRect(localCard.adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);
            cp.end();

            if (cache.size() >= 8) {
                cache.removeFirst();
            }
            cache.append({logicalCardSize, dprKey, generation, dark, highContrast, forRows, pm});
            cached = &cache.last().pixmap;
        }

        painter.drawPixmap(cardRect.topLeft() - QPointF(popoverShadowMargins.left(), popoverShadowMargins.top()),
                           *cached);
    }

    void drawCardShadow(QPainter& painter, const QRectF& cardRect, qreal radius)
    {
        if (isHighContrast() || cardRect.isEmpty()) {
            return;
        }
        const qreal blur = Metrics::sf(24.0);
        const qreal yOffset = Metrics::sf(8.0);
        const qreal totalAlpha = isDark() ? 0.30 : 0.08;
        constexpr int layers = 8;

        painter.save();
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        for (int i = layers; i >= 1; --i) {
            const qreal t = static_cast<qreal>(i) / layers;
            const qreal spread = blur * 0.5 * t;
            QColor shadow = isDark() ? QColor(current().bgWindow).darker(300) : QColor(current().textPrimary);
            shadow.setAlphaF(totalAlpha / layers);
            painter.setBrush(shadow);
            const QRectF bounds =
                cardRect.adjusted(-spread, -spread + yOffset * t, spread, spread + yOffset * t);
            painter.drawRoundedRect(bounds, radius + spread, radius + spread);
        }
        painter.restore();
    }

    namespace
    {
        // DESIGN.md section 4.
        constexpr qreal RadiusSmall = Metrics::RadiusSmall; // checkbox
        constexpr qreal RadiusControl = Metrics::RadiusControl; // buttons, inputs
        constexpr qreal RadiusSearch = 12.0; // the main search box (DESIGN.md section 5)

        bool isSearch(const QWidget* widget)
        {
            return widget && widget->objectName() == QLatin1String("searchEdit");
        }

        qreal inputRadius(const QWidget* widget)
        {
            return isSearch(widget) ? RadiusSearch : RadiusControl;
        }
        constexpr qreal RadiusContainer = Metrics::RadiusContainer; // group boxes, cards
        constexpr int SelectionBarWidth = 3;
        constexpr int ArrowsWidth = 20; // the two arrows of a number box
        constexpr int ArrowsGap = 4; // between them and the frame's round corner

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

        // ---------------------------------------------------------------- buttons
        // Buttons that stand on the door (Door::setButton): the door is green in every theme, so they take
        // their colours from the brand and not from the page.
        bool drawDoorButton(const QStyleOptionButton& button, QPainter* p, const QString& kind, bool busy)
        {
            const Tokens t = current();
            const auto brand = brandTokens(isDark());
            const bool plain = isHighContrast();
            // It takes no clicks while the key is worked out, but it does not go grey for that moment.
            const bool enabled = busy || (button.state & QStyle::State_Enabled);
            const bool hover = !busy && enabled && (button.state & QStyle::State_MouseOver);
            const bool down = enabled && (button.state & QStyle::State_Sunken);
            const bool on = button.state & QStyle::State_On;
            const bool focus = enabled && shouldDrawFocusRing(&button);
            const bool rtl = button.direction == Qt::RightToLeft;
            const QColor ring = c(plain ? t.accent : brand.bolt);
            p->save();
            p->setRenderHint(QPainter::Antialiasing);
            QRectF body(button.rect);
            if (kind == u"go") {
                // A round button with an arrow; it lies inside the field, on the page's own surface.
                if (focus) {
                    const qreal width = focusRingWidth();
                    p->setPen(QPen(c(t.accent), width));
                    p->setBrush(Qt::NoBrush);
                    p->drawEllipse(body.adjusted(width / 2, width / 2, -width / 2, -width / 2));
                    const qreal inset = width + Metrics::FocusRingOffset;
                    body.adjust(inset, inset, -inset, -inset);
                }
                p->setPen(Qt::NoPen);
                p->setBrush(c(!enabled ? t.bgControl : hover || down ? t.accentHover : t.accent));
                p->drawEllipse(body);
                if (button.icon.isNull()) {
                    const qreal half = Metrics::sf(6.5);
                    const qreal head = Metrics::sf(5.5);
                    p->translate(body.center());
                    if (rtl) {
                        p->scale(-1, 1);
                    }
                    p->setPen(QPen(
                        c(enabled ? t.accentOn : t.textDisabled), Metrics::sf(2.0), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                    p->drawLine(QPointF(-half, 0), QPointF(half, 0));
                    p->drawPolyline(
                        QPolygonF({QPointF(half - head, -head), QPointF(half, 0), QPointF(half - head, head)}));
                }
            } else if (kind == u"main") {
                if (focus) {
                    const qreal width = focusRingWidth();
                    p->setPen(QPen(plain ? ring : QColor(Qt::white), width));
                    p->setBrush(Qt::NoBrush);
                    p->drawPath(boltPath(body.adjusted(width / 2, width / 2, -width / 2, -width / 2), rtl));
                    const qreal inset = width + Metrics::FocusRingOffset;
                    body.adjust(inset, inset, -inset, -inset);
                }
                p->setPen(Qt::NoPen);
                p->setBrush(!enabled ? c(plain ? t.bgControl : brand.doorRaised) : hover || down ? c(brand.pin) : c(brand.bolt));
                p->drawPath(boltPath(body, rtl));
            } else {
                if (hover || down || on) {
                    fillRounded(p, body, Metrics::sf(RadiusControl), c(plain ? t.bgControlHover : brand.doorRaised));
                }
                if (focus) {
                    drawFocusRing(*p, body, Metrics::sf(RadiusControl), false, ring);
                }
            }
            p->restore();
            return true;
        }

        bool drawButtonPanel(const QStyleOption* option, QPainter* p, const QWidget* widget)
        {
            auto button = qstyleoption_cast<const QStyleOptionButton*>(option);
            if (!button) {
                return false; // tool buttons etc. keep the upstream painting for now
            }
            if (widget) {
                if (const auto kind = widget->property("qaflDoorButton").toString(); !kind.isEmpty()) {
                    return drawDoorButton(*button, p, kind, widget->property("qaflUnlockBusy").toBool());
                }
            }
            const Tokens t = current();
            const bool enabled = option->state & QStyle::State_Enabled;
            const bool primary = (widget && widget->property("qaflPrimaryButton").toBool());
            const bool secondary = widget && widget->property("qaflSecondaryButton").toBool();
            // The button that Enter presses is often the way out. It is only green when it is also the one that does it.
            const bool isDefault = (primary || (!secondary && (button->features & QStyleOptionButton::DefaultButton))) && enabled;
            const bool danger = widget && widget->property("qaflDanger").toBool();
            const qreal radius = RadiusControl;
            const bool isFlat = button->features & QStyleOptionButton::Flat;
            const bool on = option->state & QStyle::State_On;
            const bool hover = enabled && (option->state & QStyle::State_MouseOver);
            const bool down = enabled && (option->state & QStyle::State_Sunken);
            const bool focus = enabled && shouldDrawFocusRing(option);

            // Rest, hover and pressed fills.
            // On a tinted note the quiet fill would look dirty; the card's own ground stands clear of it.
            const bool onTint = widget && widget->property("qaflOnTint").toBool();
            QColor rest = c(onTint ? t.bgSurface : t.bgControl), hovered = c(onTint ? t.bgControl : t.bgControlHover);
            QColor pressed = c(isHighContrast() ? t.bgControlHover : t.borderSubtle);
            // Filled shapes, no outlines: only high contrast and a pressed-in toggle draw a border.
            QColor border = isHighContrast() ? c(t.borderSubtle) : QColor(Qt::transparent);
            if (isDefault) {
                rest = c(danger ? t.danger : t.accent);
                hovered = pressed = danger ? (isDark() ? rest.lighter(106) : rest.darker(115)) : c(t.accentHover);
            } else if (on) {
                // Toggle "on" (e.g. generator A-Z): calm subtle fill + accent border.
                rest = c(t.accentSubtle);
                hovered = pressed = c(t.accentSelected);
                border = c(t.accent);
            } else if (isFlat && !secondary) {
                rest = Qt::transparent;
                border = Qt::transparent;
                if (!hover && !down && !focus) {
                    return true; // flat, idle: nothing to draw
                }
            }
            QColor fill = down ? pressed : (hover ? hovered : rest);
            if (isDefault) {
                border = fill;
            }
            if (!enabled) {
                fill = c(t.bgControl);
                border = isHighContrast() ? c(t.borderSubtle) : QColor(Qt::transparent);
            }

            p->save();
            p->setRenderHint(QPainter::Antialiasing);
            QRect r = option->rect;
            if (isDefault || primary) {
                // The one filled button on a screen has the bolt's shape.
                const bool rtl = option->direction == Qt::RightToLeft;
                QRectF body(r);
                if (focus) {
                    const qreal width = focusRingWidth();
                    p->setPen(QPen(c(t.accent), width));
                    p->setBrush(Qt::NoBrush);
                    p->drawPath(boltPath(body.adjusted(width / 2, width / 2, -width / 2, -width / 2), rtl));
                    const qreal inset = width + Metrics::FocusRingOffset;
                    body.adjust(inset, inset, -inset, -inset);
                } else if (down && Motion::enabled()) {
                    const qreal inset = qMin(1.0, body.height() * 0.015 + 0.5);
                    body.adjust(inset, inset, -inset, -inset);
                }
                p->setPen(border.alpha() > 0 && !focus && !isDefault ? QPen(border, 1.0) : QPen(Qt::NoPen));
                p->setBrush(fill);
                p->drawPath(boltPath(body, rtl));
                p->restore();
                return true;
            }
            if (focus) {
                // Leave a FocusRingOffset (2 px) gap between the focus ring and the button fill.
                const int width = focusRingWidth();
                const int gap = qMin(r.width(), r.height()) >= (width + Metrics::FocusRingOffset) * 2 + 12
                                    ? Metrics::FocusRingOffset
                                    : 1;
                drawFocusRing(*p, QRectF(r), radius);
                const int inset = width + gap;
                r.adjust(inset, inset, -inset, -inset);
                fillRounded(p, QRectF(r), qMax<qreal>(0.0, radius - inset * 0.5), fill);
            } else {
                fillRounded(p, QRectF(r), radius, fill);
                if (border.alpha() > 0) {
                    strokeRounded(p, r, radius, border, 1.0);
                }
            }
            p->restore();
            return true;
        }

        // ---------------------------------------------------------------- inputs
        // The password field on the door paints one shape around the text, its icons and the arrow.
        bool isDoorField(const QWidget* widget)
        {
            return widget && widget->property("qaflUnlockPassword").toBool();
        }

        bool drawLineEditFrame(const QStyleOption* option, QPainter* p, const QWidget* widget)
        {
            if (isDoorField(widget)) {
                return true;
            }
            const Tokens t = current();
            const bool enabled = option->state & QStyle::State_Enabled;
            // Text inputs always show focus, also after a mouse click: the caret lives there.
            const bool focus = enabled && (option->state & QStyle::State_HasFocus);
            const bool hover = enabled && (option->state & QStyle::State_MouseOver);
            p->save();
            p->setRenderHint(QPainter::Antialiasing);
            if (!focus && (!isSearch(widget) || isHighContrast())) {
                const QColor rest = c(enabled ? t.borderInput : t.borderSubtle);
                strokeRounded(p, option->rect, inputRadius(widget), hover ? c(t.textSecondary) : rest, 1.0);
            }
            if (focus) {
                drawFocusRing(*p, QRectF(option->rect), inputRadius(widget));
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
            if (widget && widget->objectName() == u"qaflMenuFilterText") {
                return true; // The menu filter paints the shared background and border.
            }
            if (isDoorField(widget)) {
                return true;
            }
            const Tokens t = current();
            const bool enabled = option->state & QStyle::State_Enabled;
            p->save();
            p->setRenderHint(QPainter::Antialiasing);
            const bool search = isSearch(widget);
            const bool hover = enabled && (option->state & QStyle::State_MouseOver);
            fillRounded(p,
                        QRectF(option->rect),
                        inputRadius(widget),
                        c(!enabled ? t.bgWindow : !search ? t.bgSurface : hover ? t.bgControlHover : t.bgControl));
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

        bool drawToggleSwitch(const QStyleOption* option, QPainter* p, const QWidget* widget)
        {
            const Tokens t = current();
            const bool enabled = option->state & QStyle::State_Enabled;
            const bool hover = enabled && (option->state & QStyle::State_MouseOver);
            const bool checked = (option->state & QStyle::State_On) != 0;
            const bool focus = enabled && shouldDrawFocusRing(option);
            const bool rtl = option->direction == Qt::RightToLeft;

            const qreal ringPad = focusRingWidth() + Metrics::FocusRingOffset + 0.5;
            const QRectF bounds(option->rect);
            const qreal trackW = qMin(Metrics::sf(40.0), qMax<qreal>(16.0, bounds.width() - ringPad * 2.0));
            const qreal trackH = qMin(Metrics::sf(24.0), qMax<qreal>(12.0, bounds.height() - ringPad * 2.0));
            const qreal trackRadius = trackH / 2.0;
            const qreal thumbInset = Metrics::sf(3.0);
            const qreal thumbSize = trackH - thumbInset * 2.0;

            QRectF track(0.0, 0.0, trackW, trackH);
            track.moveCenter(QRectF(option->rect).center());

            const QColor offTrack = c(!enabled ? t.bgControl : (hover ? t.textSecondary : t.borderInput));
            const QColor onTrack = c(!enabled ? t.borderStrong : (hover ? t.accentHover : t.accent));
            const QColor trackFill = checked ? onTrack : offTrack;

            p->save();
            p->setRenderHint(QPainter::Antialiasing);

            p->setPen(Qt::NoPen);
            p->setBrush(trackFill);
            p->drawRoundedRect(track, trackRadius, trackRadius);

            if (isHighContrast()) {
                p->setPen(QPen(c(checked ? t.accent : t.textPrimary), 1.5));
                p->setBrush(Qt::NoBrush);
                p->drawRoundedRect(track.adjusted(0.5, 0.5, -0.5, -0.5), trackRadius - 0.5, trackRadius - 0.5);
            }

            const qreal travel = trackW - thumbSize - thumbInset * 2.0;
            const qreal thumbX = track.left() + thumbInset + (checked != rtl ? travel : 0.0);
            const qreal thumbY = track.top() + thumbInset;
            const QRectF thumbRect(thumbX, thumbY, thumbSize, thumbSize);

            if (enabled && !isHighContrast()) {
                p->setPen(Qt::NoPen);
                QColor thumbShadow = isDark() ? c(t.bgWindow).darker(300) : c(t.textPrimary);
                thumbShadow.setAlpha(isDark() ? 72 : 30);
                p->setBrush(thumbShadow);
                p->drawEllipse(thumbRect.translated(0.0, 0.8));
            }
            const QColor offThumb = isDark() ? c(enabled ? t.bgWindow : t.textDisabled)
                                             : c(enabled ? t.bgElevated : t.bgSurface2);
            const QColor onThumb = c(enabled ? t.accentOn : t.bgSurface2);
            p->setPen(isHighContrast() ? QPen(c(t.textPrimary), 1.0) : Qt::NoPen);
            p->setBrush(checked ? onThumb : offThumb);
            p->drawEllipse(thumbRect);

            if (focus) {
                drawFocusRing(*p, track, trackRadius, true);
            }

            p->restore();
            return true;
        }

        bool drawCheckBox(const QStyleOption* option, QPainter* p)
        {
            const Tokens t = current();
            const bool enabled = option->state & QStyle::State_Enabled;
            const bool partial = option->state & QStyle::State_NoChange;
            const bool down = option->state & QStyle::State_Sunken;
            const bool hover = enabled && (option->state & QStyle::State_MouseOver);
            const bool check = (option->state & QStyle::State_On) || partial;
            const bool focus = enabled && shouldDrawFocusRing(option);

            // Square box, centred in the indicator rect.
            const int side = qMin(option->rect.width(), option->rect.height());
            QRect r(0, 0, side, side);
            r.moveCenter(option->rect.center());

            p->save();
            p->setRenderHint(QPainter::Antialiasing);
            if (!check) {
                fillRounded(p, QRectF(r), RadiusSmall, c(down ? t.accentSubtle : (enabled ? t.bgSurface : t.bgWindow)));
                if (focus) {
                    drawFocusRing(*p, QRectF(r), RadiusSmall, false);
                } else {
                    const QColor rest = c(enabled ? t.borderInput : t.borderSubtle);
                    strokeRounded(p, r, RadiusSmall, hover ? c(t.accent) : rest, 1.0);
                }
            }
            if (check) {
                QColor fill = c(down || hover ? t.accentHover : t.accent);
                if (!enabled) {
                    fill = c(t.borderStrong);
                }
                QRect fillRect = r;
                qreal fillRadius = RadiusSmall;
                if (focus) {
                    drawFocusRing(*p, QRectF(r), RadiusSmall, false);
                    const int inset = focusRingWidth() + 1;
                    if (side > inset * 2 + 4) {
                        fillRect = r.adjusted(inset, inset, -inset, -inset);
                        fillRadius = qMax<qreal>(1.0, RadiusSmall - inset * 0.5);
                    }
                }
                fillRounded(p, QRectF(fillRect), fillRadius, fill);
                const QColor mark = c(enabled ? t.accentOn : t.bgSurface);
                const QRectF markRect(fillRect);
                if (partial) {
                    const qreal y = markRect.center().y() + 0.5;
                    p->setPen(QPen(mark, qMax<qreal>(1.5, fillRect.width() / 9.0), Qt::SolidLine, Qt::RoundCap));
                    p->drawLine(QPointF(markRect.left() + markRect.width() * 0.28, y),
                                QPointF(markRect.right() - markRect.width() * 0.28, y));
                } else {
                    drawCheckMark(p, markRect, mark);
                }
            }
            p->restore();
            return true;
        }

        bool drawRadio(const QStyleOption* option, QPainter* p)
        {
            const Tokens t = current();
            const bool enabled = option->state & QStyle::State_Enabled;
            const bool hover = enabled && (option->state & QStyle::State_MouseOver);
            const bool check = option->state & QStyle::State_On;
            const bool focus = enabled && shouldDrawFocusRing(option);
            const int side = qMin(option->rect.width(), option->rect.height());
            QRectF r(0, 0, side, side);
            r.moveCenter(QRectF(option->rect).center());

            p->save();
            p->setRenderHint(QPainter::Antialiasing);
            if (!check) {
                p->setBrush(c(enabled ? t.bgSurface : t.bgWindow));
                if (focus) {
                    p->setPen(Qt::NoPen);
                    p->drawEllipse(r);
                    drawRoundFocusRing(*p, r, false);
                } else {
                    const QColor rest = c(enabled ? t.borderInput : t.borderSubtle);
                    p->setPen(QPen(hover ? c(t.accent) : rest, 1.0));
                    p->drawEllipse(r.adjusted(0.5, 0.5, -0.5, -0.5));
                }
            }
            if (check) {
                QRectF fillRect = r;
                if (focus) {
                    drawRoundFocusRing(*p, r, false);
                    const qreal inset = focusRingWidth() + 1.0;
                    if (side > inset * 2.0 + 4.0) {
                        fillRect = r.adjusted(inset, inset, -inset, -inset);
                    }
                }
                p->setPen(Qt::NoPen);
                QColor fill = c(hover ? t.accentHover : t.accent);
                if (!enabled) {
                    fill = c(t.borderStrong);
                }
                p->setBrush(fill);
                p->drawEllipse(fillRect);
                p->setBrush(c(enabled ? t.accentOn : t.bgSurface));
                const qreal dot = fillRect.width() * 0.36;
                p->drawEllipse(fillRect.center(), dot / 2.0, dot / 2.0);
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
                           || widget->objectName() == QLatin1String("qaflSavedSearches")
                           || widget->objectName() == QLatin1String("qaflClassicSearches")
                           || widget->property("qaflSettingsCategories").toBool())) {
                return qobject_cast<const QAbstractItemView*>(widget);
            }
            return nullptr;
        }

        bool itemHover(const QStyleOption* option, const QAbstractItemView* sidebar, bool selected)
        {
            if (selected || !(option->state & QStyle::State_Enabled)) {
                return false;
            }
            bool hovered = option->state & QStyle::State_MouseOver;
            if (qobject_cast<const QTreeView*>(sidebar)) {
                // The disclosure and content passes receive different hover flags. Use the row in both.
                const auto viewport = sidebar->viewport();
                const auto cursor = viewport->mapFromGlobal(QCursor::pos());
                hovered = viewport->underMouse() && cursor.y() >= option->rect.top()
                          && cursor.y() <= option->rect.bottom();
            }
            return hovered;
        }

        qreal sidebarHoverAlpha(const QAbstractItemView* view, int rowY, bool fallbackHover)
        {
            if (view && view->property("qaflHoverAnim").toBool()) {
                if (view->property("qaflHoverY").toInt() == rowY) {
                    return view->property("qaflHoverT").toReal();
                }
                if (view->property("qaflFadeY").toInt() == rowY) {
                    return view->property("qaflFadeT").toReal();
                }
                return fallbackHover ? 1.0 : 0.0;
            }
            return fallbackHover ? 1.0 : 0.0;
        }

        void drawSidebarPill(const QStyleOption* option,
                             QPainter* p,
                             const QAbstractItemView* view,
                             bool selected,
                             bool hover)
        {
            const bool shellFolders = view->property("qaflShellFolders").toBool()
                                      || view->property("qaflSidebarSearches").toBool();
            if (shellFolders && view->property("qaflShellSuppressSelection").toBool()) {
                selected = false;
            }
            const qreal hoverT = selected ? 0.0 : sidebarHoverAlpha(view, option->rect.y(), hover);
            if (!selected && hoverT <= 0.005) {
                return;
            }
            const QRect row(0, option->rect.y(), view->viewport()->width(), option->rect.height());
            p->save();
            // Qt paints a tree's branch and item separately. Clip each pass to its part of the unified pill.
            if (qobject_cast<const QTreeView*>(view)) {
                p->setClipRect(option->rect, Qt::IntersectClip);
            }
            drawPlace(*p, QRectF(row), selected, hoverT, false, option->direction == Qt::RightToLeft);
            p->restore();
        }

        void drawBranchIndicator(const QStyleOption* option, QPainter* p, const QWidget* widget)
        {
            bool selected = option->state & QStyle::State_Selected;
            bool hovered = false;
            bool hideBranchChevron = false;
            if (const auto view = sidebarView(widget)) {
                const bool shellFolders = view->property("qaflShellFolders").toBool();
                hideBranchChevron = shellFolders;
                if (shellFolders && view->property("qaflShellSuppressSelection").toBool()) {
                    selected = false;
                }
                hovered = itemHover(option, view, selected);
                // Paint the unified row pill seamlessly across indented subfolder branch columns.
                drawSidebarPill(option, p, view, selected, hovered);
            }
            if (hideBranchChevron || !(option->state & QStyle::State_Children)) {
                return;
            }

            constexpr qreal HalfSize = 3.5;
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
            const auto t = current();
            const QColor chevColor = selected ? c(t.accentSubtleText)
                                              : (hovered ? c(t.textPrimary) : c(t.textSecondary));
            p->setPen(QPen(chevColor, 1.4, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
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
            const auto sidebar = sidebarView(widget);
            const bool hover = itemHover(option, sidebar, selected);

            if (vopt->backgroundBrush.style() != Qt::NoBrush) {
                p->fillRect(option->rect, vopt->backgroundBrush);
            }
            if (sidebar) {
                drawSidebarPill(option, p, sidebar, selected, hover);
                return true;
            }
            // Pictures and days stand in a grid, where a bar on the first one's edge says nothing: a tile.
            const auto* list = qobject_cast<const QListView*>(widget);
            if ((list && list->isWrapping())
                || (widget && widget->objectName() == QLatin1String("qt_calendar_calendarview"))) {
                if (selected || hover) {
                    p->save();
                    p->setRenderHint(QPainter::Antialiasing);
                    p->setPen(selected ? QPen(c(t.accent), 1.5) : QPen(Qt::NoPen));
                    p->setBrush(c(selected ? t.accentSelected : t.bgSurface2));
                    const qreal radius = Metrics::s(Metrics::RadiusSmall);
                    p->drawRoundedRect(QRectF(option->rect).adjusted(1, 1, -1, -1), radius, radius);
                    p->restore();
                }
                return true;
            }
            if (selected) {
                // Highlight here is the view's selection color (qafl.qss: accent.selected).
                p->fillRect(option->rect, option->palette.color(QPalette::Active, QPalette::Highlight));
            } else if (hover) {
                p->fillRect(option->rect, c(t.bgSurface2));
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
            const QRect pillRect = item->rect.adjusted(0, Metrics::s(2), 0, Metrics::s(-2));
            if (enabled && (item->state & (QStyle::State_Selected | QStyle::State_Sunken | QStyle::State_MouseOver))) {
                p->setRenderHint(QPainter::Antialiasing);
                fillRounded(p, pillRect, RadiusControl, c(t.bgControlHover));
                const bool menuKeyboard = (item->state & QStyle::State_Selected)
                                          && ((item->state & QStyle::State_KeyboardFocusChange)
                                              || Settings::alwaysShowFocusRings()
                                              || (widget && widget->window()
                                                  && widget->window()->testAttribute(Qt::WA_KeyboardFocusChange)));
                if (menuKeyboard) {
                    drawFocusRing(*p, QRectF(pillRect), RadiusControl);
                }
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
                QRect pill = option->rect.adjusted(Metrics::s(2), Metrics::s(2), Metrics::s(-2), Metrics::s(-2));
                pill = pill.marginsRemoved(QMargins(inner == Qt::LeftEdge ? 2 : 0,
                                                    inner == Qt::TopEdge ? 2 : 0,
                                                    inner == Qt::RightEdge ? 2 : 0,
                                                    inner == Qt::BottomEdge ? 2 : 0));
                fillRounded(p, QRectF(pill), RadiusControl, c(t.bgControlHover));
            }
            if (selected) {
                // 2px accent underline on the page border, inset from the tab's sides.
                QRect line = edgeStrip(option->rect, inner, 2);
                line = vertical ? line.adjusted(0, Metrics::s(4), 0, Metrics::s(-4))
                                : line.adjusted(Metrics::s(4), 0, Metrics::s(-4), 0);
                fillRounded(p, QRectF(line), 1.0, c(t.accent));
            }
            if (shouldDrawFocusRing(option)) {
                const QRect focusBounds = option->rect.adjusted(Metrics::s(2), Metrics::s(2), Metrics::s(-2), Metrics::s(-2));
                drawFocusRing(*p, QRectF(focusBounds), RadiusControl);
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
        // DESIGN.md sections 5 & 9: slim, no arrows, 4 px subtle idle thumb that grows to 8 px on hover / drag.
        constexpr qreal ScrollThumbIdle = 4.0;
        constexpr qreal ScrollThumbActive = 8.0;

        // The color behind the scrollbar: the scrolled view's own background, so the track
        // blends in (a white list gets a white track, not a gray strip).
        QColor scrollTrackColor(const QStyleOption* option, const QWidget* widget)
        {
            for (auto w = widget ? widget->parentWidget() : nullptr; w; w = w->parentWidget()) {
                if (auto area = qobject_cast<const QAbstractScrollArea*>(w)) {
                    if (area->property("qaflOnSurface").toBool()) {
                        return c(current().bgSurface);
                    }
                    auto viewport = area->viewport();
                    if (viewport && viewport->autoFillBackground()) {
                        const auto color = viewport->palette().color(viewport->backgroundRole());
                        if (color.alpha() == 255) {
                            return color;
                        }
                    }
                    // A see-through view (Settings pages, cards) shows whatever is behind it, and its
                    // palette can say black. Use the first ancestor that really paints a background.
                    for (auto behind = area->parentWidget(); behind; behind = behind->parentWidget()) {
                        if (behind->isWindow() && behind->testAttribute(Qt::WA_TranslucentBackground)) {
                            return c(current().bgElevated); // a popover, which paints its own card
                        }
                        if (behind->autoFillBackground() || behind->isWindow()) {
                            return behind->palette().color(behind->backgroundRole());
                        }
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

            // On a sheet the bar runs along round corners, so there the sheet itself shows through it.
            if (!widget || !widget->property(SeeThrough).toBool()) {
                p->fillRect(option->rect, scrollTrackColor(option, widget));
            }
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
            // Idle thumb in subtle border.strong (border.input in High Contrast), hover / drag in text.secondary.
            QColor color = c(active ? t.textSecondary : (isHighContrast() ? t.borderInput : t.borderStrong));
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
            const QString cacheKey = QStringLiteral("qafl_tb_%1_%2x%3_%4_%5_%6")
                                         .arg(button->icon.cacheKey())
                                         .arg(button->iconSize.width())
                                         .arg(button->iconSize.height())
                                         .arg(qRound(dpr * 100.0))
                                         .arg(static_cast<int>(state))
                                         .arg(static_cast<quint32>(color.rgba()), 8, 16, QLatin1Char('0'));
            QPixmap tinted;
            if (!QPixmapCache::find(cacheKey, &tinted)) {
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
                tinted = QPixmap::fromImage(img);
                tinted.setDevicePixelRatio(pm.devicePixelRatio());
                QPixmapCache::insert(cacheKey, tinted);
            }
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
            const bool ghostToggle = widget && widget->property("qaflGhostToggle").toBool();
            const bool favorite = widget && widget->objectName() == QLatin1String("qaflFavoriteButton");
            const bool hover = enabled && (option->state & QStyle::State_MouseOver);
            const bool down = enabled && (option->state & QStyle::State_Sunken);
            const bool focus = enabled && shouldDrawFocusRing(option);

            // Ghost / tool button (DESIGN.md section 5): transparent, hover bg.control-hover,
            // checked accent.subtle. Tool buttons outside toolbars look like secondary buttons.
            QColor rest = c(t.bgControl), hovered = c(t.bgControlHover);
            QColor pressed = c(isHighContrast() ? t.bgControlHover : t.borderSubtle);
            if (reveal) {
                rest = on ? hovered : QColor(Qt::transparent);
            } else if (ghostToggle || favorite) {
                rest = Qt::transparent;
            } else if (on) {
                rest = c(t.accentSubtle);
                hovered = pressed = c(t.accentSelected);
            } else if (flat) {
                rest = Qt::transparent;
            }
            QColor fill = hover ? hovered : rest;
            if (!reveal && down) {
                fill = pressed;
            }
            if (!enabled) {
                fill = ((flat || ghostToggle || favorite) && !on) ? Qt::transparent
                                                                   : ((reveal || ghostToggle || favorite) ? rest : c(t.bgControl));
            }

            p->save();
            p->setRenderHint(QPainter::Antialiasing);
            QRect r = option->rect;
            if (focus) {
                const int width = focusRingWidth();
                const int gap = qMin(r.width(), r.height()) >= (width + Metrics::FocusRingOffset) * 2 + 12
                                    ? Metrics::FocusRingOffset
                                    : 1;
                drawFocusRing(*p, QRectF(r), RadiusControl);
                const int inset = width + gap;
                r.adjust(inset, inset, -inset, -inset);
                if (fill.alpha() > 0) {
                    fillRounded(p, QRectF(r), qMax<qreal>(0.0, RadiusControl - inset * 0.5), fill);
                }
            } else if (fill.alpha() > 0) {
                fillRounded(p, QRectF(r), RadiusControl, fill);
            }
            p->restore();

            // The upstream code paints the label (icon, text, menu arrow); its panel is skipped.
            QStyleOptionToolButton label = *button;
            if (enabled && (on || reveal || ghostToggle) && !favorite) {
                label.icon = tintedToolButtonIcon(button, p, c((reveal || ghostToggle) ? t.textSecondary : t.accentSubtleText));
            }
            g_toolButtonPanelDone = true;
            style->drawComplexControl(QStyle::CC_ToolButton, &label, p, widget);
            g_toolButtonPanelDone = false;
            return true;
        }

        // ---------------------------------------------------------------- spinboxes & comboboxes
        void drawHairlineChevron(QPainter* p, const QRectF& rect, int direction, const QColor& color)
        {
            const QPointF center = rect.center();
            const qreal halfW = qMin<qreal>(3.6, rect.width() * 0.28);
            const qreal halfH = qMin<qreal>(2.0, rect.height() * 0.24);
            QPainterPath path;
            if (direction < 0) { // Up
                path.moveTo(center + QPointF(-halfW, halfH));
                path.lineTo(center + QPointF(0.0, -halfH));
                path.lineTo(center + QPointF(halfW, halfH));
            } else { // Down
                path.moveTo(center + QPointF(-halfW, -halfH));
                path.lineTo(center + QPointF(0.0, halfH));
                path.lineTo(center + QPointF(halfW, -halfH));
            }
            p->setPen(QPen(color, 1.5, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
            p->setBrush(Qt::NoBrush);
            p->drawPath(path);
        }

        bool drawSpinBox(const QStyleOptionComplex* option, QPainter* p, const QWidget* widget, const QStyle* style)
        {
            const auto* spinBox = qstyleoption_cast<const QStyleOptionSpinBox*>(option);
            if (!spinBox || !style) {
                return false;
            }
            const Tokens t = current();
            const bool enabled = option->state & QStyle::State_Enabled;
            // Text inputs always show focus, also after a mouse click: the caret lives there.
            const bool focus = enabled && (option->state & QStyle::State_HasFocus);
            const bool hover = enabled && (option->state & QStyle::State_MouseOver);
            const bool sunken = option->state & QStyle::State_Sunken;
            const qreal radius = inputRadius(widget);

            p->save();
            p->setRenderHint(QPainter::Antialiasing);

            if (spinBox->frame) {
                fillRounded(p, QRectF(spinBox->rect), radius, c(enabled ? t.bgSurface : t.bgWindow));
            }

            if (spinBox->buttonSymbols != QAbstractSpinBox::NoButtons) {
                const QRect upRect = style->subControlRect(QStyle::CC_SpinBox, spinBox, QStyle::SC_SpinBoxUp, widget);
                const QRect downRect = style->subControlRect(QStyle::CC_SpinBox, spinBox, QStyle::SC_SpinBoxDown, widget);
                const bool upCanStep = enabled && (spinBox->stepEnabled & QAbstractSpinBox::StepUpEnabled);
                const bool downCanStep = enabled && (spinBox->stepEnabled & QAbstractSpinBox::StepDownEnabled);
                const bool upActive = (spinBox->activeSubControls & QStyle::SC_SpinBoxUp) != 0;
                const bool downActive = (spinBox->activeSubControls & QStyle::SC_SpinBoxDown) != 0;

                const auto paintStepPill = [&](const QRect& rect, bool active, bool canStep) {
                    if (!canStep || !active || !rect.isValid()) {
                        return;
                    }
                    const QColor pillColor = c((hover && sunken) ? t.accentSubtle : t.bgControlHover);
                    fillRounded(
                        p,
                        QRectF(rect).adjusted(Metrics::sf(2.0), Metrics::sf(2.0), Metrics::sf(-2.0), Metrics::sf(-2.0)),
                        RadiusSmall,
                        pillColor);
                };
                if (hover || sunken) {
                    paintStepPill(upRect, upActive, upCanStep);
                    paintStepPill(downRect, downActive, downCanStep);
                }

                const auto glyphColor = [&](bool active, bool canStep) {
                    if (!canStep) {
                        return c(t.textDisabled);
                    }
                    if (active && (hover || sunken)) {
                        return c(t.textPrimary);
                    }
                    return c(t.textSecondary);
                };

                if (spinBox->buttonSymbols == QAbstractSpinBox::PlusMinus) {
                    auto drawCross = [&](const QRect& r, bool plus, const QColor& color) {
                        const QPointF center = QRectF(r).center();
                        p->setPen(QPen(color, 1.5, Qt::SolidLine, Qt::RoundCap));
                        p->drawLine(center - QPointF(3.0, 0.0), center + QPointF(3.0, 0.0));
                        if (plus) {
                            p->drawLine(center - QPointF(0.0, 3.0), center + QPointF(0.0, 3.0));
                        }
                    };
                    drawCross(upRect, true, glyphColor(upActive, upCanStep));
                    drawCross(downRect, false, glyphColor(downActive, downCanStep));
                } else {
                    drawHairlineChevron(
                        p, QRectF(upRect).adjusted(1, Metrics::sf(2), -1, 0), -1, glyphColor(upActive, upCanStep));
                    drawHairlineChevron(p,
                                        QRectF(downRect).adjusted(1, 0, -1, Metrics::sf(-2)),
                                        1,
                                        glyphColor(downActive, downCanStep));
                }
            }

            if (spinBox->frame) {
                if (focus) {
                    drawFocusRing(*p, QRectF(spinBox->rect), radius);
                } else {
                    const QColor border = c(enabled ? (hover ? t.textSecondary : t.borderInput) : t.borderSubtle);
                    strokeRounded(p, spinBox->rect, radius, border, 1.0);
                }
            }

            p->restore();
            return true;
        }

        bool drawComboBox(const QStyleOptionComplex* option, QPainter* p, const QWidget* widget, const QStyle* style)
        {
            const auto* combo = qstyleoption_cast<const QStyleOptionComboBox*>(option);
            if (!combo || !style) {
                return false;
            }
            const Tokens t = current();
            const bool enabled = option->state & QStyle::State_Enabled;
            const bool hover = enabled && (option->state & QStyle::State_MouseOver);
            const bool sunken = enabled && (option->state & (QStyle::State_Sunken | QStyle::State_On));
            const bool focus = enabled && (combo->editable ? (option->state & QStyle::State_HasFocus)
                                                           : shouldDrawFocusRing(option));
            const qreal radius = RadiusControl;

            p->save();
            p->setRenderHint(QPainter::Antialiasing);

            if (combo->subControls & QStyle::SC_ComboBoxFrame) {
                if (combo->frame) {
                    // On a tinted block a choice looks like the fields around it.
                    const bool onTint = widget && widget->property("qaflOnTint").toBool() && enabled && !hover && !sunken;
                    const QColor fill = combo->editable || onTint
                                            ? c(enabled ? t.bgSurface : t.bgWindow)
                                            : c(!enabled ? t.bgControl : (sunken ? t.borderSubtle : (hover ? t.bgControlHover : t.bgControl)));
                    fillRounded(p, QRectF(combo->rect), radius, fill);
                    if (focus) {
                        drawFocusRing(*p, QRectF(combo->rect), radius);
                    } else {
                        const QColor restBorder = c(combo->editable || onTint ? t.borderInput : t.borderStrong);
                        const QColor border = !enabled ? c(t.borderSubtle) : (hover ? c(t.textSecondary) : restBorder);
                        strokeRounded(p, combo->rect, radius, border, 1.0);
                    }
                }
            }

            if (combo->subControls & QStyle::SC_ComboBoxArrow) {
                const QRect arrowRect = style->subControlRect(QStyle::CC_ComboBox, combo, QStyle::SC_ComboBoxArrow, widget);
                if (arrowRect.isValid()) {
                    if (combo->editable && (hover || sunken)) {
                        const QColor pill = c(sunken ? t.accentSubtle : t.bgControlHover);
                        fillRounded(p,
                                    QRectF(arrowRect).adjusted(
                                        Metrics::sf(2.0), Metrics::sf(2.0), Metrics::sf(-2.0), Metrics::sf(-2.0)),
                                    RadiusSmall,
                                    pill);
                    }
                    const QColor arrowColor = c(!enabled ? t.textDisabled : (hover || sunken ? t.textPrimary : t.textSecondary));
                    drawHairlineChevron(p, QRectF(arrowRect), 1, arrowColor);
                }
            }

            p->restore();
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

        bool drawFocusRect(const QStyleOption* option, QPainter* p, const QWidget* widget)
        {
            // Tab bars and toggle switches paint their own focus rings in drawTabShape / drawToggleSwitch.
            if (qobject_cast<const QTabBar*>(widget)) {
                return true;
            }
            if (widget && (widget->property("qaflToggleSwitch").toBool() || widget->property("qaflToggleOnly").toBool())) {
                return true;
            }
            // The style sheet draws the ring of a button of words, outside its text and not across it.
            if (qobject_cast<const QPushButton*>(widget) && widget->property("qaflLinkButton").toBool()) {
                return true;
            }
            if (isHighContrast() || (option->state & QStyle::State_KeyboardFocusChange)
                || Settings::alwaysShowFocusRings()) {
                drawFocusRing(*p, QRectF(option->rect), RadiusControl);
            }
            return true;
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
            if (widget && (widget->property("qaflToggleSwitch").toBool() || widget->property("qaflToggleOnly").toBool())) {
                return drawToggleSwitch(option, painter, widget);
            }
            return drawCheckBox(option, painter);
        case QStyle::PE_IndicatorRadioButton:
            return drawRadio(option, painter);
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
            return drawFocusRect(option, painter, widget);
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
        if (element == QStyle::CE_CheckBox && widget && widget->property("qaflToggleOnly").toBool()) {
            return drawToggleSwitch(option, painter, widget);
        }
        if (element == QStyle::CE_TabBarTabShape) {
            return drawTabShape(option, painter);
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
        if (element == QStyle::CE_ToolBar) {
            painter->fillRect(option->rect, c(current().bgWindow));
            return true;
        }
        if (element == QStyle::CE_Splitter) {
            const auto* splitter = qobject_cast<const QSplitter*>(widget);
            if (splitter && !isHighContrast() && !(option->state & QStyle::State_MouseOver)
                && splitter->findChild<QWidget*>(QStringLiteral("qaflSheetHost"), Qt::FindDirectChildrenOnly)) {
                return true; // the sheet's own edge already ends the sidebar
            }
            const auto& rect = option->rect;
            const bool horizontal = option->state & QStyle::State_Horizontal;
            const QRect line = horizontal ? QRect(rect.center().x(), rect.y(), 1, rect.height())
                                          : QRect(rect.x(), rect.center().y(), rect.width(), 1);
            painter->fillRect(line, c(current().borderSubtle));
            return true;
        }
        return false;
    }

    QSize controlSize(QStyle::ContentsType type, const QSize& size, const QWidget* widget)
    {
        if (!isActive() || !widget) {
            return size;
        }
        switch (type) {
        case QStyle::CT_PushButton:
        case QStyle::CT_ComboBox:
            break;
        case QStyle::CT_SpinBox:
            return {size.width() + Metrics::s(ArrowsGap), qMax(size.height(), Metrics::buttonHeight())};
        case QStyle::CT_LineEdit:
            // An editor inside a spin box, a combo box or a table row gets its size from there.
            if (qobject_cast<const QAbstractSpinBox*>(widget->parentWidget())
                || qobject_cast<const QComboBox*>(widget->parentWidget())
                || !qobject_cast<const QLineEdit*>(widget)) {
                return size;
            }
            break;
        default:
            return size;
        }
        return {size.width(), qMax(size.height(), Metrics::buttonHeight())};
    }

    QRect numberBoxPart(const QStyleOptionSpinBox* box, QStyle::SubControl part, const QRect& usual)
    {
        if (!isActive() || !box || !box->frame) {
            return usual;
        }
        const QRect inside = box->rect.marginsRemoved(Metrics::margins(3, 3, 3, 3));
        const bool arrows = box->buttonSymbols != QAbstractSpinBox::NoButtons;
        const QRect both(inside.right() + 1 - Metrics::s(ArrowsWidth + ArrowsGap),
                         inside.top(),
                         Metrics::s(ArrowsWidth),
                         inside.height());
        QRect rect;
        switch (part) {
        case QStyle::SC_SpinBoxEditField:
            rect = inside;
            if (arrows) {
                rect.setRight(both.left() - 1);
            }
            break;
        case QStyle::SC_SpinBoxUp:
            rect = arrows ? both.adjusted(0, 0, 0, -(both.height() - both.height() / 2)) : QRect();
            break;
        case QStyle::SC_SpinBoxDown:
            rect = arrows ? both.adjusted(0, both.height() / 2, 0, 0) : QRect();
            break;
        default:
            return usual;
        }
        return QStyle::visualRect(box->direction, box->rect, rect);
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
        if (control == QStyle::CC_SpinBox) {
            return drawSpinBox(option, painter, widget, style);
        }
        if (control == QStyle::CC_ComboBox) {
            return drawComboBox(option, painter, widget, style);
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
            auto item = qstyleoption_cast<const QStyleOptionViewItem*>(option);
            if (item && isHighContrast() && (item->state & QStyle::State_Selected)) {
                const auto t = current();
                storage.item = *item;
                storage.item.palette.setColor(QPalette::All, QPalette::Highlight, c(t.accentSelected));
                storage.item.palette.setColor(QPalette::All, QPalette::HighlightedText, c(t.textPrimary));
                storage.item.palette.setColor(QPalette::Disabled, QPalette::HighlightedText, c(t.textDisabled));
                item = &storage.item;
            }
            if (item && item->direction == Qt::RightToLeft && !item->text.isEmpty() && !item->text.isRightToLeft()) {
                // Dates, numbers and addresses keep their own reading order inside an Arabic table.
                if (item != &storage.item) {
                    storage.item = *item;
                    item = &storage.item;
                }
                storage.item.text = QChar(0x2068) + storage.item.text + QChar(0x2069);
            }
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
                    if (item != &storage.item) {
                        storage.item = *item;
                    }
                    storage.item.icon = icons()->icon(*icon);
                    if (icon.key().isEmpty()) {
                        // Clear Search is current at startup. Suppress its selection tint and
                        // keep the focus state so keyboard navigation still has an indicator.
                        storage.item.state &= ~QStyle::State_Selected;
                    }
                    return &storage.item;
                }
            }
            return item ? item : option;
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
        if (button && button->styleObject) {
            if (const auto kind = button->styleObject->property("qaflDoorButton").toString(); !kind.isEmpty()) {
                storage.button = *button;
                const Tokens t = current();
                const auto brand = brandTokens(isDark());
                QColor text = c(kind == u"main" ? brand.boltText : isHighContrast() ? t.textPrimary : brand.doorText);
                if (!(button->state & QStyle::State_Enabled)) {
                    text = c(isHighContrast() ? t.textDisabled : brand.doorText);
                    text.setAlphaF(kind == u"quiet" ? 0.8F : 0.6F);
                }
                storage.button.palette.setColor(QPalette::ButtonText, text);
                storage.button.palette.setColor(QPalette::WindowText, text);
                if (kind == u"go") {
                    storage.button.text.clear();
                }
                return &storage.button;
            }
        }
        if (!button || !(button->state & QStyle::State_Enabled)) {
            return option;
        }
        const Tokens t = current();
        const auto is = [button](const char* what) { return button->styleObject && button->styleObject->property(what).toBool(); };
        const bool isDefault = is("qaflPrimaryButton")
                               || (!is("qaflSecondaryButton") && (button->features & QStyleOptionButton::DefaultButton));
        const bool on = button->state & QStyle::State_On;
        if (!isDefault && !on) {
            return option;
        }
        storage.button = *button;
        const bool danger = isDefault && is("qaflDanger");
        const QColor text = danger ? c(isDark() ? t.bannerDanger : t.accentOn) : c(isDefault ? t.accentOn : t.accentSubtleText);
        storage.button.palette.setColor(QPalette::ButtonText, text);
        storage.button.palette.setColor(QPalette::WindowText, text);
        return &storage.button;
    }
} // namespace Qafl::Painter
