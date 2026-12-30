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

#include "QaflCode.h"

#include "core/Clock.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflMotion.h"
#include "gui/styles/qafl/QaflPalette.h"

#include <QPainter>

namespace Qafl
{
    namespace
    {
        constexpr int BarHeight = 3;
        constexpr int DigitFall = 320;
        constexpr int DigitStep = 24;

        qint64 left(int period)
        {
            const qint64 whole = qint64(period) * 1000;
            return whole - Clock::currentMilliSecondsSinceEpoch() % whole;
        }
    } // namespace

    TimeBar::TimeBar(QWidget* parent)
        : QWidget(parent)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setFixedHeight(Metrics::s(BarHeight));
        connect(&m_tick, &QTimer::timeout, this, qOverload<>(&QWidget::update));
        installThemeRefresh(this, [this] { update(); });
    }

    void TimeBar::setPeriod(int seconds)
    {
        seconds = qMax(0, seconds);
        if (m_period != seconds) {
            m_period = seconds;
            run();
            update();
        }
    }

    int TimeBar::period() const
    {
        return m_period;
    }

    int TimeBar::secondsLeft() const
    {
        return m_period > 0 ? int((left(m_period) + 999) / 1000) : 0;
    }

    QSize TimeBar::sizeHint() const
    {
        return {Metrics::s(120), Metrics::s(BarHeight)};
    }

    void TimeBar::run()
    {
        if (!isVisible() || m_period <= 0) {
            m_tick.stop();
            return;
        }
        // One step per pixel is as smooth as it can look; more would only cost power.
        const int pixel = m_period * 1000 / qMax(1, qRound(width() * devicePixelRatioF()));
        m_tick.start(Motion::enabled() ? qBound(33, pixel, 1000) : 1000);
    }

    void TimeBar::resizeEvent(QResizeEvent* event)
    {
        QWidget::resizeEvent(event);
        run();
    }

    void TimeBar::showEvent(QShowEvent* event)
    {
        QWidget::showEvent(event);
        run();
    }

    void TimeBar::hideEvent(QHideEvent* event)
    {
        m_tick.stop();
        QWidget::hideEvent(event);
    }

    void TimeBar::paint(QPainter& painter, const QRectF& rect, qreal left, bool urgent, bool rightToLeft)
    {
        const auto colors = current();
        const qreal round = rect.height() / 2.0;
        painter.save();
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(colors.bgControlHover));
        painter.drawRoundedRect(rect, round, round);
        const qreal length = rect.width() * qBound(0.0, left, 1.0);
        if (length > 0.0) {
            QRectF rest(rect.left(), rect.top(), qMax(length, rect.height()), rect.height());
            if (rightToLeft) {
                rest.moveRight(rect.right());
            }
            painter.setBrush(QColor(urgent ? colors.warningIcon : colors.accent));
            painter.drawRoundedRect(rest, round, round);
        }
        painter.restore();
    }

    void TimeBar::paintEvent(QPaintEvent*)
    {
        if (m_period <= 0) {
            return;
        }
        QPainter painter(this);
        const qint64 rest = left(m_period);
        // Without motion the bar still tells the time, one step a second.
        const qreal shown = Motion::enabled() ? qreal(rest) / (m_period * 1000.0) : qreal(secondsLeft()) / m_period;
        paint(painter, QRectF(rect()), shown, rest <= UrgentSeconds * 1000, isRightToLeft());
    }

    CodeLabel::CodeLabel(QWidget* parent)
        : QLabel(parent)
    {
        setTextFormat(Qt::PlainText);
    }

    bool CodeLabel::isArriving() const
    {
        return m_arrival;
    }

    void CodeLabel::setCode(const QString& code, bool arrives)
    {
        if (text() == code) {
            return;
        }
        delete m_arrival;
        setText(code);
        if (!arrives || !Motion::enabled() || !isVisible() || code.isEmpty()) {
            return;
        }
        auto* arrival = new QVariantAnimation(this);
        m_arrival = arrival;
        m_elapsed = 0.0;
        const int whole = DigitFall + DigitStep * int(code.size() - 1);
        arrival->setDuration(whole);
        arrival->setStartValue(0.0);
        arrival->setEndValue(qreal(whole));
        connect(arrival, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
            m_elapsed = value.toReal();
            update();
        });
        connect(arrival, &QVariantAnimation::finished, this, [this, arrival] {
            m_arrival.clear();
            arrival->deleteLater();
            update();
        });
        arrival->start();
    }

    void CodeLabel::hideEvent(QHideEvent* event)
    {
        delete m_arrival;
        QLabel::hideEvent(event);
    }

    void CodeLabel::paintEvent(QPaintEvent* event)
    {
        if (!m_arrival) {
            QLabel::paintEvent(event);
            return;
        }
        const auto code = text();
        const QFontMetricsF metrics(font());
        const QRectF room(contentsRect());
        const bool atRight = alignment().testFlag(Qt::AlignRight);
        qreal x = atRight ? room.right() - metrics.horizontalAdvance(code) : room.left();
        const qreal baseline = room.top() + (room.height() - metrics.height()) / 2.0 + metrics.ascent();
        const auto settle = Motion::settle();
        QPainter painter(this);
        painter.setPen(palette().color(QPalette::WindowText));
        for (qsizetype i = 0; i < code.size(); ++i) {
            const qreal begins = DigitStep * qreal(code.size() - 1 - i);
            const qreal way = settle.valueForProgress(qBound(0.0, (m_elapsed - begins) / DigitFall, 1.0));
            painter.setOpacity(qBound(0.0, way, 1.0));
            painter.drawText(QPointF(x, baseline - (1.0 - way) * metrics.ascent() * 0.6), QString(code.at(i)));
            x += metrics.horizontalAdvance(code.at(i));
        }
    }
} // namespace Qafl
