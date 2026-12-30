/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gui/qafl/safety/QaflSafetyPins.h"

#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflMotion.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflType.h"

#include <QAbstractButton>
#include <QCoreApplication>
#include <QEvent>
#include <QKeyEvent>
#include <QPainter>
#include <QPainterPath>

#include <algorithm>
#include <cmath>

namespace Qafl::Watchtower
{
    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::Watchtower)
        };

        constexpr int Side = 16;
        constexpr int WidestColumn = 128;
        constexpr int LeaveMs = 180; // the bolt, when a pin has to stand up again
        constexpr int RiseMs = 120;
        constexpr int TryMs = 1600; // up and down once
        constexpr int TryStagger = 260;

        struct Colors
        {
            QColor door, band, pin, up, text, quiet, bolt, hole, asleep, tab;
        };

        Colors colors()
        {
            const auto t = current();
            if (isHighContrast()) {
                return {QColor(t.bgWindow),
                        QColor(t.bgControlHover),
                        QColor(t.accent),
                        QColor(t.warning),
                        QColor(t.textPrimary),
                        QColor(t.textPrimary),
                        QColor(t.accent),
                        QColor(t.bgWindow),
                        QColor(t.borderStrong),
                        QColor(t.accent)};
            }
            const auto brand = brandTokens(isDark());
            const QColor door(brand.door);
            const QColor quiet(brand.doorText);
            return {door,
                    QColor(brand.doorRaised),
                    QColor(brand.pin),
                    QColor(brand.lamp),
                    Qt::white,
                    quiet,
                    QColor(brand.bolt),
                    door,
                    QColor(brand.bolt),
                    QColor(t.bgSurface)};
        }

        // Only a place to press and to focus: the chart paints all of it, because the bolt goes over the pins.
        class PinButton final : public QAbstractButton
        {
        public:
            using QAbstractButton::QAbstractButton;

        protected:
            void paintEvent(QPaintEvent*) override
            {
            }
        };
    } // namespace

    struct Pins::Shape
    {
        qreal pinWidth;
        qreal pinHeight; // at home
        qreal home; // the bottom of every pin
        QRectF band;
        qreal labelTop;
        qreal firstStep;
        qreal step;
    };

    Pins::Pins(QWidget* parent)
        : QWidget(parent)
    {
        setObjectName(QStringLiteral("qaflSafetyPins"));
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setAccessibleName(Text::tr("Checks"));
    }

    QSize Pins::sizeHint() const
    {
        return {Metrics::s(560), Metrics::s(m_compact ? 132 : 190)};
    }

    QSize Pins::minimumSizeHint() const
    {
        return {Metrics::s(260), sizeHint().height()};
    }

    void Pins::setCompact(bool compact)
    {
        if (m_compact == compact) {
            return;
        }
        m_compact = compact;
        updateGeometry();
        stop();
        snap();
    }

    Pins::Shape Pins::shape() const
    {
        const qreal label = Metrics::sf(m_compact ? 34 : 44);
        const qreal bandHeight = Metrics::sf(m_compact ? 34 : 44);
        const qreal pin = Metrics::sf(m_compact ? 22 : 28);
        const QRectF band(0, height() - label - Metrics::sf(m_compact ? 4 : 8) - bandHeight, width(), bandHeight);
        return {Metrics::sf(m_compact ? 22 : 26),
                pin,
                band.bottom() - (bandHeight - pin) / 2.0,
                band,
                height() - label,
                Metrics::sf(m_compact ? 12 : 18),
                Metrics::sf(m_compact ? 6 : 14)};
    }

    QRectF Pins::column(int index) const
    {
        const qreal count = qMax<qsizetype>(1, m_pins.size());
        const qreal wide = qMin(Metrics::sf(WidestColumn), (width() - 2.0 * Metrics::sf(Side)) / count);
        const qreal start = (width() - wide * count) / 2.0;
        const qreal at = isRightToLeft() ? count - 1 - index : index;
        return {start + at * wide, 0, wide, qreal(height())};
    }

    qreal Pins::target(int index) const
    {
        const auto& pin = m_pins.at(index);
        if (pin.count <= 0 || pin.asleep) {
            return 0.0;
        }
        const auto form = shape();
        return form.firstStep + qMin(3, pin.count) * form.step;
    }

    void Pins::setPins(const QList<Pin>& pins, bool closed)
    {
        while (m_buttons.size() > pins.size()) {
            delete m_buttons.takeLast();
        }
        while (m_buttons.size() < pins.size()) {
            auto* button = new PinButton(this);
            const int index = static_cast<int>(m_buttons.size());
            button->setCheckable(true);
            button->setCursor(Qt::PointingHandCursor);
            button->setAttribute(Qt::WA_Hover);
            button->setFocusPolicy(index == 0 ? Qt::StrongFocus : Qt::ClickFocus);
            button->installEventFilter(this);
            connect(button, &QAbstractButton::clicked, this, [this, index] {
                choose(index);
                emit picked(index);
            });
            m_buttons.append(button);
            button->show();
        }
        m_pins = pins;
        m_heights.resize(pins.size());
        m_closed = closed;
        for (int i = 0; i < pins.size(); ++i) {
            const auto& pin = pins.at(i);
            auto* button = m_buttons.at(i);
            button->setObjectName(QStringLiteral("qaflSafetyPin") + pin.key);
            button->setText(pin.name);
            const QString state = pin.trying   ? Text::tr("Checking…")
                                  : pin.asleep ? Text::tr("Not checked yet")
                                  : pin.count == 0 ? Text::tr("Nothing open")
                                                   : Text::tr("%n item(s)", nullptr, pin.count);
            button->setAccessibleName(pin.name + QStringLiteral(", ") + state);
        }
        placeButtons();
        if (m_seen && isVisible()) {
            move();
        } else if (!m_seen) {
            stop();
            snap();
            m_seen = isVisible();
            if (isTrying()) {
                move();
            }
        }
        update();
    }

    void Pins::forget()
    {
        m_seen = false;
        stop();
        choose(-1);
    }

    void Pins::choose(int index)
    {
        m_chosen = index >= 0 && index < m_buttons.size() ? index : -1;
        for (int i = 0; i < m_buttons.size(); ++i) {
            m_buttons.at(i)->setChecked(i == m_chosen);
            // One stop for the Tab key; the arrows go from pin to pin.
            m_buttons.at(i)->setFocusPolicy(i == qMax(0, m_chosen) ? Qt::StrongFocus : Qt::ClickFocus);
        }
        update();
    }

    int Pins::chosen() const
    {
        return m_chosen;
    }

    QAbstractButton* Pins::button(int index) const
    {
        return m_buttons.value(index);
    }

    bool Pins::isMoving() const
    {
        return m_move && m_move->state() == QAbstractAnimation::Running;
    }

    bool Pins::isClosed() const
    {
        return m_closed;
    }

    qreal Pins::raised(int index) const
    {
        return m_heights.value(index);
    }

    qreal Pins::bolt() const
    {
        return m_bolt;
    }

    bool Pins::isTrying() const
    {
        return std::any_of(m_pins.cbegin(), m_pins.cend(), [](const Pin& pin) { return pin.trying; });
    }

    void Pins::stop()
    {
        if (m_move) {
            m_move->stop();
            delete m_move;
        }
    }

    void Pins::snap()
    {
        for (int i = 0; i < m_pins.size(); ++i) {
            m_heights[i] = target(i);
        }
        m_bolt = m_closed ? 1.0 : 0.0;
        update();
    }

    // One line of time from where everything stands: the bolt leaves first when a pin has to stand up, the pins
    // rise and fall, and the bolt goes home last.
    void Pins::move()
    {
        QList<qreal> to;
        to.reserve(m_pins.size());
        bool pinsMove = false;
        for (int i = 0; i < m_pins.size(); ++i) {
            to.append(target(i));
            pinsMove = pinsMove || !qFuzzyCompare(1.0 + to.last(), 1.0 + m_heights.at(i));
        }
        const qreal boltTo = m_closed ? 1.0 : 0.0;
        const bool boltMoves = !qFuzzyCompare(1.0 + m_bolt, 1.0 + boltTo);
        const bool trying = isTrying();
        if (!pinsMove && !boltMoves && !trying) {
            stop();
            return;
        }
        if (!Motion::enabled() || !isVisible()) {
            stop();
            snap();
            return;
        }
        stop();
        const auto from = m_heights;
        const qreal boltFrom = m_bolt;
        const int leave = !m_closed && boltMoves ? qRound(LeaveMs * boltFrom) : 0;
        const int pins = pinsMove ? Motion::Lock::PinFall : 0;
        const int home = m_closed && boltMoves ? Motion::Duration::Bolt : 0;
        auto* run = new QVariantAnimation(this);
        m_move = run;
        const int whole = leave + pins + home;
        const int length = trying ? whole + TryMs * 1000 : whole;
        run->setStartValue(0.0);
        run->setEndValue(qreal(length));
        run->setDuration(length);
        connect(run, &QVariantAnimation::valueChanged, this, [=, this](const QVariant& value) {
            const qreal ms = value.toReal();
            for (int i = 0; i < m_pins.size() && i < from.size(); ++i) {
                const qreal at = ms - leave;
                if (m_pins.at(i).trying && at >= 0.0) {
                    // Feels for the right height, one pin after the other.
                    const qreal own = at - TryStagger * i;
                    const qreal wave = own <= 0.0 ? 0.0 : (1.0 - std::cos(2.0 * M_PI * own / TryMs)) / 2.0;
                    const qreal rest = from.at(i) * (1.0 - qBound(0.0, at / Motion::Lock::PinFall, 1.0));
                    m_heights[i] = qMax(rest, wave * shape().firstStep * 1.2);
                } else if (at <= 0.0) {
                    m_heights[i] = from.at(i);
                } else if (to.at(i) > from.at(i)) {
                    const qreal part = QEasingCurve(QEasingCurve::OutCubic).valueForProgress(qMin(1.0, at / RiseMs));
                    m_heights[i] = from.at(i) + (to.at(i) - from.at(i)) * part;
                } else {
                    const qreal part = Motion::Lock::fall(at, 0.0, 1.0);
                    m_heights[i] = to.at(i) + (from.at(i) - to.at(i)) * part;
                }
            }
            if (!m_closed) {
                m_bolt = leave > 0 ? boltFrom * (1.0 - QEasingCurve(QEasingCurve::InCubic).valueForProgress(qMin(1.0, ms / leave)))
                                   : boltFrom;
            } else if (home > 0) {
                const qreal part = Motion::settle().valueForProgress(qBound(0.0, (ms - leave - pins) / home, 1.0));
                m_bolt = boltFrom + (1.0 - boltFrom) * part;
            }
            update();
        });
        connect(run, &QVariantAnimation::finished, this, [this] { snap(); });
        run->start(QAbstractAnimation::DeleteWhenStopped);
    }

    void Pins::placeButtons()
    {
        for (int i = 0; i < m_buttons.size(); ++i) {
            m_buttons.at(i)->setGeometry(column(i).toRect());
        }
    }

    void Pins::resizeEvent(QResizeEvent* event)
    {
        QWidget::resizeEvent(event);
        placeButtons();
        if (!isMoving()) {
            snap();
        }
    }

    void Pins::changeEvent(QEvent* event)
    {
        QWidget::changeEvent(event);
        if (event->type() == QEvent::LayoutDirectionChange) {
            placeButtons();
            update();
        }
    }

    void Pins::showEvent(QShowEvent* event)
    {
        QWidget::showEvent(event);
        if (m_seen) {
            move();
        } else if (!m_pins.isEmpty()) {
            m_seen = true;
            if (isTrying()) {
                move();
            }
        }
    }

    void Pins::hideEvent(QHideEvent* event)
    {
        stop();
        if (m_seen) {
            snap();
        }
        QWidget::hideEvent(event);
    }

    bool Pins::eventFilter(QObject* watched, QEvent* event)
    {
        const auto index = m_buttons.indexOf(qobject_cast<QAbstractButton*>(watched));
        if (index >= 0) {
            if (event->type() == QEvent::KeyPress) {
                const int key = static_cast<QKeyEvent*>(event)->key();
                if (key == Qt::Key_Left || key == Qt::Key_Right || key == Qt::Key_Home || key == Qt::Key_End) {
                    const qsizetype last = m_buttons.size() - 1;
                    const int forward = (key == Qt::Key_Right) != isRightToLeft() ? 1 : -1;
                    const auto next = key == Qt::Key_Home  ? 0
                                      : key == Qt::Key_End ? last
                                                           : qBound<qsizetype>(0, index + forward, last);
                    if (next != index) {
                        m_buttons.at(next)->setFocusPolicy(Qt::StrongFocus);
                        m_buttons.at(next)->setFocus(Qt::TabFocusReason);
                        m_buttons.at(next)->click();
                    }
                    return true;
                }
                if (key == Qt::Key_Down) {
                    emit downPressed();
                    return true;
                }
                if ((key == Qt::Key_Return || key == Qt::Key_Enter) && !static_cast<QKeyEvent*>(event)->isAutoRepeat()) {
                    m_buttons.at(index)->click();
                    return true;
                }
            } else if (event->type() == QEvent::FocusIn || event->type() == QEvent::FocusOut
                       || event->type() == QEvent::HoverEnter || event->type() == QEvent::HoverLeave) {
                update();
            }
        }
        return QWidget::eventFilter(watched, event);
    }

    void Pins::paintPin(QPainter& painter, int index, const Shape& form) const
    {
        const auto tone = colors();
        const auto& pin = m_pins.at(index);
        const auto place = column(index);
        const auto* button = m_buttons.at(index);
        const bool lit = button->underMouse();
        const qreal tall = form.pinHeight + m_heights.at(index);
        const QRectF body(place.center().x() - form.pinWidth / 2.0, form.home - tall, form.pinWidth, tall);
        const qreal round = form.pinWidth / 2.0;
        if (pin.asleep && !pin.trying) {
            const qreal line = Metrics::sf(2.0);
            QPen dashed(lit ? tone.text : tone.asleep, line);
            dashed.setDashPattern({2.2, 1.9});
            painter.setPen(dashed);
            painter.setBrush(Qt::NoBrush);
            painter.drawRoundedRect(body.adjusted(line / 2, line / 2, -line / 2, -line / 2), round, round);
        } else {
            QColor fill = pin.count > 0 && !pin.advice && !pin.trying ? tone.up : tone.pin;
            painter.setPen(Qt::NoPen);
            painter.setBrush(lit ? fill.lighter(108) : fill);
            painter.drawRoundedRect(body, round, round);
        }
        const QString above = pin.asleep && !pin.trying ? QStringLiteral("?")
                              : pin.count > 0           ? formatNumber(pin.count)
                                                        : QString();
        if (!above.isEmpty() && m_bolt < 0.5) {
            const auto font = m_compact ? Type::bodyStrong() : Type::subtitle();
            const QFontMetricsF metrics(font);
            const QRectF at(place.left(), body.top() - metrics.height() - Metrics::sf(m_compact ? 1 : 3), place.width(), metrics.height());
            painter.setFont(font);
            painter.setPen(pin.asleep ? tone.quiet : pin.advice ? tone.pin : tone.up);
            painter.drawText(at, Qt::AlignCenter | Qt::TextForceLeftToRight, above);
        }
    }

    // It comes from the right in every language, because it is a picture of one lock and not a line of text.
    void Pins::paintBolt(QPainter& painter, const Shape& form) const
    {
        const auto tone = colors();
        const qreal round = Metrics::sf(Metrics::RadiusBoltStart);
        const qreal reach = form.band.width() + round;
        const QRectF body(form.band.right() - reach * m_bolt, form.band.top(), reach + round, form.band.height());
        QPainterPath path;
        path.addRoundedRect(body, round, round);
        painter.save();
        painter.setPen(Qt::NoPen);
        painter.setClipRect(QRectF(rect()));
        painter.fillPath(path, tone.bolt);
        painter.setClipPath(path, Qt::IntersectClip);
        const qreal side = Metrics::sf(m_compact ? 16 : 20);
        for (int i = 0; i < m_pins.size(); ++i) {
            const QRectF hole(column(i).center().x() - side / 2.0, form.band.center().y() - side / 2.0, side, side);
            if (m_pins.at(i).asleep) {
                const qreal line = Metrics::sf(2.0);
                QPen dashed(tone.hole, line);
                dashed.setDashPattern({1.9, 1.6});
                painter.setPen(dashed);
                painter.setBrush(Qt::NoBrush);
                painter.drawEllipse(hole.adjusted(line / 2, line / 2, -line / 2, -line / 2));
            } else {
                painter.setPen(Qt::NoPen);
                painter.setBrush(tone.hole);
                painter.drawEllipse(hole);
            }
        }
        painter.restore();
    }

    void Pins::paintEvent(QPaintEvent*)
    {
        const auto tone = colors();
        const auto form = shape();
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.fillRect(form.band, tone.band);
        for (int i = 0; i < m_pins.size(); ++i) {
            paintPin(painter, i, form);
        }
        if (m_bolt > 0.0) {
            paintBolt(painter, form);
        }
        for (int i = 0; i < m_pins.size(); ++i) {
            const auto place = column(i);
            const bool on = i == m_chosen;
            const auto font = on ? Type::bodyStrong() : m_compact ? Type::caption() : Type::body();
            const QRectF label(place.left(), form.labelTop, place.width(), height() - form.labelTop - Metrics::sf(4));
            painter.setFont(font);
            painter.setPen(on || m_buttons.at(i)->underMouse() ? tone.text : tone.quiet);
            painter.drawText(label,
                             Qt::AlignCenter | Qt::TextSingleLine,
                             QFontMetricsF(font).elidedText(m_pins.at(i).name, Qt::ElideRight, label.width()));
            if (on) {
                // The page below comes up to the chosen pin.
                const qreal wide = place.width() * 0.64;
                QPainterPath tab;
                const qreal tall = Metrics::sf(5);
                tab.addRoundedRect(QRectF(place.center().x() - wide / 2.0, height() - tall, wide, tall * 2), tall, tall);
                painter.setPen(Qt::NoPen);
                painter.fillPath(tab, tone.tab);
            }
            if (Painter::shouldDrawFocusRing(m_buttons.at(i))) {
                const qreal ring = focusRingWidth();
                painter.setPen(QPen(isHighContrast() ? tone.tab : tone.pin, ring));
                painter.setBrush(Qt::NoBrush);
                const qreal inset = ring / 2.0 + 2.0;
                painter.drawRoundedRect(place.adjusted(inset, inset, -inset, -Metrics::sf(6) - inset),
                                        Metrics::sf(Metrics::RadiusContainer),
                                        Metrics::sf(Metrics::RadiusContainer));
            }
        }
    }
} // namespace Qafl::Watchtower
