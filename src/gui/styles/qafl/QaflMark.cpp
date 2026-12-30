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

#include "gui/styles/qafl/QaflMark.h"

#include "gui/styles/qafl/QaflIcons.h"
#include "gui/styles/qafl/QaflTokens.h"

#include <QPaintDevice>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>

namespace Qafl::Mark
{
    namespace
    {
        // MASTER and SMALL in docs/design/qafl-logo/tools/build_brand_assets.py.
        struct Shape
        {
            qreal corner, stroke;
            QPointF ring;
            qreal ringRadius, bowlBottom, bowlTip;
            QPointF pins[2]; // left, right
            qreal pinRadius;
            QRectF bolt;
            qreal hole;
        };
        constexpr qreal BowlRadius = 64.0;
        constexpr Shape Master{58, 28, {165, 119}, 27, 146, 127, {{141, 51}, {189, 51}}, 17, {106, 32, 118, 38}, 8.5};
        constexpr Shape Small{52, 32, {168, 120}, 24, 144, 124, {{144, 48}, {192, 48}}, 17, {112, 32, 112, 32}, 0};

        QPainterPath bowlPath(const Shape& shape)
        {
            const qreal right = shape.ring.x() + shape.ringRadius;
            QPainterPath bowl(QPointF(right, shape.ring.y()));
            bowl.lineTo(right, shape.bowlBottom);
            bowl.arcTo(
                QRectF(right - 2 * BowlRadius, shape.bowlBottom - BowlRadius, 2 * BowlRadius, 2 * BowlRadius), 0, -180);
            bowl.lineTo(right - 2 * BowlRadius, shape.bowlTip);
            return bowl;
        }

        QColor blend(QRgb from, QRgb to, qreal t)
        {
            const auto mix = [t](int a, int b) { return qRound(a + (b - a) * t); };
            return QColor(mix(qRed(from), qRed(to)), mix(qGreen(from), qGreen(to)), mix(qBlue(from), qBlue(to)));
        }
    } // namespace

    void paint(QPainter& painter, const QRectF& rect, qreal bolt, bool rim)
    {
        if (rect.isEmpty()) {
            return;
        }
        bolt = std::clamp(bolt, Open, Locked);
        const qreal ratio = painter.device() ? painter.device()->devicePixelRatioF() : 1.0;
        const int devicePx = qRound(std::min(rect.width(), rect.height()) * ratio);
        const Shape& shape = devicePx <= IconTheme::SmallAppIconMaxPx ? Small : Master;
        constexpr auto colors = brandTokens(false);

        painter.save();
        painter.setRenderHint(QPainter::Antialiasing);
        painter.translate(rect.topLeft());
        painter.scale(rect.width() / 256.0, rect.height() / 256.0);

        // The tile darkens over the second half of the slide: one held pin is still an open vault.
        const qreal dark = std::max(0.0, (bolt - Half) / (Locked - Half));
        QPainterPath tile;
        tile.addRoundedRect(QRectF(0, 0, 256, 256), shape.corner, shape.corner);
        painter.fillPath(tile, blend(colors.tile, colors.door, dark));
        if (rim && dark > 0.0) {
            QColor edge(0x2F8F78);
            edge.setAlphaF(static_cast<float>(dark));
            painter.setPen(QPen(edge, 8));
            painter.setBrush(Qt::NoBrush);
            painter.drawRoundedRect(QRectF(4, 4, 248, 248), shape.corner - 4, shape.corner - 4);
        }

        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(Qt::white, shape.stroke, Qt::SolidLine, Qt::RoundCap));
        painter.drawEllipse(shape.ring, shape.ringRadius, shape.ringRadius);
        painter.drawPath(bowlPath(shape));

        painter.setPen(Qt::NoPen);
        if (bolt < Locked) {
            painter.setBrush(QColor(colors.pin));
            for (const auto& pin : shape.pins) {
                painter.drawEllipse(pin, shape.pinRadius, shape.pinRadius);
            }
        }
        if (bolt > Open) {
            // First half: a short bolt slides in from the edge to the near pin. Second half: it reaches the far one.
            const qreal end = shape.bolt.right();
            const qreal shortBolt = 2 * (end - shape.pins[1].x());
            qreal x = end - shortBolt;
            qreal width = shortBolt;
            if (bolt < Half) {
                x += (1.0 - bolt / Half) * (256.0 - x);
            } else {
                x += dark * (shape.bolt.x() - x);
                width = end - x;
            }
            painter.setClipPath(tile);
            painter.setBrush(QColor(colors.bolt));
            painter.drawRoundedRect(QRectF(x, shape.bolt.y(), width, shape.bolt.height()),
                                    shape.bolt.height() / 2.0,
                                    shape.bolt.height() / 2.0);
            if (shape.hole > 0) {
                painter.setBrush(blend(colors.tile, colors.door, dark));
                for (const auto& pin : shape.pins) {
                    // A hole appears once the bolt is over the whole pin.
                    if (pin.x() - shape.pinRadius >= x && pin.x() + shape.hole <= x + width) {
                        painter.drawEllipse(pin, shape.hole, shape.hole);
                    }
                }
            }
        }
        painter.restore();
    }

    void paintLetter(QPainter& painter, const QColor& ink, qreal ring, qreal bowl)
    {
        painter.setBrush(Qt::NoBrush);
        QPen pen(ink, Master.stroke, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        painter.setPen(pen);
        if (ring >= 1.0) {
            painter.drawEllipse(Master.ring, Master.ringRadius, Master.ringRadius);
        } else if (ring > 0.0) {
            // The hand starts where the bowl will leave the ring, and goes up and round.
            const QRectF circle(Master.ring.x() - Master.ringRadius,
                                Master.ring.y() - Master.ringRadius,
                                2 * Master.ringRadius,
                                2 * Master.ringRadius);
            painter.drawArc(circle, 0, qRound(360 * 16 * ring));
        }
        if (bowl > 0.0) {
            const QPainterPath path = bowlPath(Master);
            if (bowl < 1.0) {
                const qreal length = path.length() / Master.stroke;
                pen.setDashPattern({length * bowl, length * 2});
                painter.setPen(pen);
            }
            painter.drawPath(path);
        }
    }

    QPointF rightPin()
    {
        return Master.pins[1];
    }

    QPointF leftPin()
    {
        return Master.pins[0];
    }

    qreal pinRadius()
    {
        return Master.pinRadius;
    }

    qreal cornerShare()
    {
        return Master.corner / 256.0;
    }

    QIcon lockedIcon()
    {
        QIcon icon;
        for (const int side : {16, 20, 24, 32, 40, 48, 64, 128}) {
            QPixmap pixmap(side, side);
            pixmap.fill(Qt::transparent);
            QPainter painter(&pixmap);
            paint(painter, QRectF(0, 0, side, side), Locked);
            painter.end();
            icon.addPixmap(pixmap);
        }
        return icon;
    }
} // namespace Qafl::Mark
