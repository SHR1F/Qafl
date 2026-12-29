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

#include "gui/styles/qafl/QaflRows.h"

#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflPalette.h"

#include <QPainter>
#include <QPainterPath>

#include <algorithm>

namespace Qafl
{
    namespace
    {
        constexpr int GapHeight = 2;
        constexpr qreal InnerRadius = 5.0;

        QPainterPath segment(const QRectF& r, qreal top, qreal bottom)
        {
            const qreal limit = std::min(r.width(), r.height()) / 2.0;
            top = std::min(top, limit);
            bottom = std::min(bottom, limit);
            QPainterPath path(QPointF(r.left() + top, r.top()));
            path.lineTo(r.right() - top, r.top());
            path.arcTo(QRectF(r.right() - 2 * top, r.top(), 2 * top, 2 * top), 90, -90);
            path.lineTo(r.right(), r.bottom() - bottom);
            path.arcTo(QRectF(r.right() - 2 * bottom, r.bottom() - 2 * bottom, 2 * bottom, 2 * bottom), 0, -90);
            path.lineTo(r.left() + bottom, r.bottom());
            path.arcTo(QRectF(r.left(), r.bottom() - 2 * bottom, 2 * bottom, 2 * bottom), 270, -90);
            path.lineTo(r.left(), r.top() + top);
            path.arcTo(QRectF(r.left(), r.top(), 2 * top, 2 * top), 180, -90);
            path.closeSubpath();
            return path;
        }
    } // namespace

    RowGroup::RowGroup(QWidget* parent)
        : QFrame(parent)
    {
        setFrameShape(QFrame::NoFrame);
    }

    void RowGroup::paintEvent(QPaintEvent*)
    {
        if (!isActive()) {
            return;
        }
        QList<QRect> gaps;
        for (auto* child : children()) {
            auto* widget = qobject_cast<QWidget*>(child);
            if (widget && !widget->isHidden() && dynamic_cast<RowGap*>(widget)) {
                gaps.append(widget->geometry());
            }
        }
        std::sort(gaps.begin(), gaps.end(), [](const QRect& a, const QRect& b) { return a.top() < b.top(); });

        const auto colors = current();
        const bool outlined = isHighContrast();
        const qreal outer = Metrics::sf(Metrics::RadiusContainer);
        const qreal inner = Metrics::sf(InnerRadius);
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(outlined ? QPen(QColor(colors.borderSubtle), 1.0) : QPen(Qt::NoPen));
        painter.setBrush(QColor(colors.bgSurfaceAlt));
        qreal top = 0;
        for (qsizetype i = 0; i <= gaps.size(); ++i) {
            const bool last = i == gaps.size();
            const QRectF row(0, top, width(), (last ? height() : gaps[i].top()) - top);
            if (row.height() > 0) {
                const qreal inset = outlined ? 0.5 : 0.0;
                painter.drawPath(
                    segment(row.adjusted(inset, inset, -inset, -inset), i == 0 ? outer : inner, last ? outer : inner));
            }
            if (!last) {
                if (isDark()) {
                    // The card's own dark is too close to the rows' to show as a cut; the window's is not.
                    painter.fillRect(gaps[i], QColor(colors.bgWindow));
                }
                top = gaps[i].bottom() + 1;
            }
        }
    }

    RowGap::RowGap(QWidget* parent)
        : QWidget(parent)
    {
        setFixedHeight(Metrics::s(GapHeight));
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setAttribute(Qt::WA_TransparentForMouseEvents);
    }
} // namespace Qafl
