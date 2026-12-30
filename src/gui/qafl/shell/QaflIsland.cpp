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

#include "gui/qafl/shell/QaflIsland.h"

#include "gui/styles/qafl/QaflMark.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflMotion.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflTokens.h"
#include "gui/styles/qafl/QaflType.h"

#include <QAccessible>
#include <QEvent>
#include <QHBoxLayout>
#include <QPainter>
#include <QPainterPath>
#include <QStyle>
#include <QTimer>
#include <QVariantAnimation>

#include <algorithm>
#include <cmath>
#include <utility>

namespace Qafl::Shell
{
    namespace
    {
        constexpr int MarkSide = 32;
        constexpr int MarkPadding = 4;
        constexpr int LeadingCorner = 12;
        constexpr int TrailingCorner = 20;
        constexpr int DrainHeight = 3;
        constexpr int TextGap = 6;
        constexpr int TrailingPad = 14;

        QFont messageFont()
        {
            return Type::controlLabel();
        }

        QFont countFont()
        {
            return Type::keycapMono();
        }
    } // namespace

    MarkButton::MarkButton(QWidget* parent)
        : QToolButton(parent)
    {
        setObjectName(QStringLiteral("qaflLock"));
        setFocusPolicy(Qt::StrongFocus);
        setCursor(Qt::PointingHandCursor);
        updateMetrics();
    }

    QSize MarkButton::sizeHint() const
    {
        return Metrics::size(MarkSide + 2 * MarkPadding, MarkSide + 2 * MarkPadding);
    }

    void MarkButton::updateMetrics()
    {
        setFixedSize(sizeHint());
        update();
    }

    qreal MarkButton::bolt() const
    {
        return m_target;
    }

    void MarkButton::setBolt(qreal bolt)
    {
        if (qFuzzyCompare(1.0 + m_target, 1.0 + bolt)) {
            return;
        }
        m_target = bolt;
        if (m_slide) {
            m_slide->stop();
        }
        if (!Motion::enabled() || !isVisible()) {
            m_bolt = bolt;
            update();
            return;
        }
        auto* slide = new QVariantAnimation(this);
        m_slide = slide;
        slide->setDuration(Motion::Duration::Bolt);
        slide->setEasingCurve(Motion::settle());
        slide->setStartValue(m_bolt);
        slide->setEndValue(bolt);
        connect(slide, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
            m_bolt = value.toReal();
            update();
        });
        slide->start(QAbstractAnimation::DeleteWhenStopped);
    }

    void MarkButton::paintEvent(QPaintEvent*)
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const auto* island = qobject_cast<const Island*>(parentWidget());
        if (island && island->isOnDoor()) {
            return;
        }
        const bool onDoor = island && island->reveal() > 0.0;
        if (isEnabled() && !onDoor && (underMouse() || isDown())) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor(current().bgControlHover));
            painter.drawRoundedRect(QRectF(rect()), Metrics::sf(LeadingCorner), Metrics::sf(LeadingCorner));
        }
        const int side = Metrics::s(MarkSide);
        // Whole pixels, so the letter stays as sharp as in the icon files.
        QRectF mark((width() - side) / 2, (height() - side) / 2, side, side);
        if (isDown() && Motion::enabled()) {
            const qreal inset = side * 0.015;
            mark.adjust(inset, inset, -inset, -inset);
        }
        Mark::paint(painter, mark, m_bolt, isDark() || onDoor);
        if (Painter::shouldDrawFocusRing(this)) {
            Painter::drawFocusRing(painter,
                                   QRectF(rect()),
                                   Metrics::sf(LeadingCorner),
                                   false,
                                   onDoor ? QColor(brandTokens(isDark()).bolt) : QColor());
        }
    }

    Island::Island(QWidget* parent)
        : QWidget(parent)
        , m_mark(new MarkButton(this))
        , m_leave(new QTimer(this))
    {
        setObjectName(QStringLiteral("qaflIsland"));
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        auto* row = new QHBoxLayout(this);
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(0);
        row->addWidget(m_mark);
        m_leave->setSingleShot(true);
        connect(m_leave, &QTimer::timeout, this, [this] { slideTo(0.0); });
        installThemeRefresh(this, [this] { update(); });
    }

    MarkButton* Island::mark() const
    {
        return m_mark;
    }

    void Island::setNameButton(QToolButton* button)
    {
        m_name = button;
        layout()->addWidget(button);
        updateMetrics();
    }

    void Island::updateMetrics()
    {
        m_mark->updateMetrics();
        setFixedSize(Metrics::sidebarWidth(), Metrics::vaultSwitcherHeight());
        if (m_name) {
            m_name->setFixedSize(width() - m_mark->width(), height());
        }
        update();
    }

    Island::Kind Island::kind() const
    {
        return m_message.kind;
    }

    QString Island::text() const
    {
        return m_message.text;
    }

    void Island::setOnDoor(bool onDoor)
    {
        if (m_onDoor == onDoor) {
            return;
        }
        m_onDoor = onDoor;
        m_mark->update();
        if (m_name) {
            m_name->update();
        }
    }

    bool Island::isOnDoor() const
    {
        return m_onDoor;
    }

    QString Island::actionText() const
    {
        return isTalking() ? m_message.actionText : QString();
    }

    bool Island::isTalking() const
    {
        return m_message.kind != Kind::None;
    }

    qreal Island::reveal() const
    {
        return m_reveal;
    }

    void Island::say(const Message& message)
    {
        if (message.kind == Kind::None || (message.kind < m_message.kind && !m_leaving)) {
            return;
        }
        const bool sameWords = m_message.kind == message.kind && m_message.text == message.text;
        // A countdown changes its words every second; a screen reader hears it once.
        const bool counting = m_message.kind == Kind::Locking && message.kind == Kind::Locking;
        const qreal before = m_message.kind == Kind::None ? 0.0 : shownWidth();
        m_message = message;
        if (!sameWords && !counting) {
            changeFrom(before);
        }
        if (message.stayMs > 0) {
            m_leave->start(message.stayMs);
        } else {
            m_leave->stop();
        }
        slideTo(1.0);
        if (sameWords) {
            return;
        }
        setAccessibleName(message.actionText.isEmpty() ? message.text : message.actionText);
        if (!counting) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 8, 0)
            if (QAccessible::isActive()) {
                QAccessibleAnnouncementEvent announcement(this, message.text);
                QAccessible::updateAccessibility(&announcement);
            }
#endif
            emit spoke(message.text);
        }
    }

    void Island::quiet(Kind kind)
    {
        if (m_message.kind == kind && kind != Kind::None) {
            m_leave->stop();
            slideTo(0.0);
        }
    }

    void Island::setCountdown(int secondsLeft, int total)
    {
        const bool counting = total > 0 && secondsLeft > 0;
        m_secondsLeft = counting ? secondsLeft : 0;
        m_countdownTotal = counting ? total : 0;
        if (!counting) {
            quiet(Kind::Copied);
        }
        update();
    }

    void Island::slideTo(qreal target)
    {
        m_leaving = target <= 0.0;
        if (m_slide) {
            m_slide->stop();
        }
        const auto arrive = [this, target] {
            m_reveal = target;
            if (target <= 0.0) {
                m_message = {};
                m_leaving = false;
                setAccessibleName({});
            }
            update();
        };
        if (!Motion::enabled() || !isVisible() || qFuzzyCompare(1.0 + m_reveal, 1.0 + target)) {
            arrive();
            return;
        }
        auto* slide = new QVariantAnimation(this);
        m_slide = slide;
        slide->setDuration(target > 0.0 ? Motion::Duration::Island : Motion::Duration::IslandLeave);
        slide->setEasingCurve(Motion::settle());
        slide->setStartValue(m_reveal);
        slide->setEndValue(target);
        connect(slide, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
            m_reveal = value.toReal();
            update();
        });
        connect(slide, &QVariantAnimation::finished, this, arrive);
        slide->start(QAbstractAnimation::DeleteWhenStopped);
    }

    // One message after another: the strip grows or shrinks to the new words, and they come in as it does.
    void Island::changeFrom(qreal width)
    {
        if (m_change) {
            m_change->stop();
        }
        m_changed = 1.0;
        if (width <= 0.0 || m_reveal <= 0.0 || !Motion::enabled() || !isVisible()) {
            return;
        }
        m_widthBefore = width;
        m_changed = 0.0;
        auto* change = new QVariantAnimation(this);
        m_change = change;
        change->setDuration(Motion::Duration::Island);
        change->setEasingCurve(Motion::settle());
        change->setStartValue(0.0);
        change->setEndValue(1.0);
        connect(change, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
            m_changed = value.toReal();
            update();
        });
        change->start(QAbstractAnimation::DeleteWhenStopped);
    }

    int Island::markBox() const
    {
        return m_mark->width();
    }

    int Island::stripWidth() const
    {
        const QFontMetrics words(messageFont());
        int width = markBox() + Metrics::s(TextGap) + words.horizontalAdvance(m_message.text) + Metrics::s(TrailingPad);
        if (m_message.kind == Kind::Copied && m_countdownTotal > 0) {
            width += Metrics::s(8) + QFontMetrics(countFont()).horizontalAdvance(QStringLiteral("00"));
        }
        if (!m_message.actionText.isEmpty()) {
            width += Metrics::s(12) + words.horizontalAdvance(m_message.actionText);
        }
        return std::min(width, this->width());
    }

    qreal Island::shownWidth() const
    {
        return std::min<qreal>(width(), m_widthBefore + (stripWidth() - m_widthBefore) * m_changed);
    }

    bool Island::handlePress()
    {
        if (m_message.kind == Kind::None || !m_message.action) {
            return false;
        }
        const auto action = std::exchange(m_message.action, {});
        slideTo(0.0);
        action();
        return true;
    }

    void Island::paintEvent(QPaintEvent*)
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(Qt::NoPen);
        const auto brand = brandTokens(isDark());
        const bool rtl = isRightToLeft();
        const auto mirrored = [this, rtl](QRectF r) {
            return rtl ? QRectF(width() - r.right(), r.top(), r.width(), r.height()) : r;
        };
        const qreal drained = m_countdownTotal > 0 ? qreal(m_secondsLeft) / m_countdownTotal : 0.0;
        const qreal drain = Metrics::sf(DrainHeight);

        if (m_reveal <= 0.0) {
            // The words have gone but the copied secret has not: a thin bar keeps draining under the mark.
            if (drained > 0.0) {
                const qreal side = Metrics::sf(MarkSide);
                painter.setBrush(QColor(current().accent));
                painter.drawRoundedRect(
                    mirrored(QRectF((markBox() - side) / 2.0, height() - drain, side * drained, drain)), drain / 2, drain / 2);
            }
            return;
        }

        const qreal stripW = markBox() + (shownWidth() - markBox()) * m_reveal;
        const qreal top = (height() - m_mark->height()) / 2.0;
        const QRectF strip(0, top, stripW, m_mark->height());
        const QPainterPath shape =
            Painter::boltPath(mirrored(strip), Metrics::sf(LeadingCorner), Metrics::sf(TrailingCorner), rtl);
        painter.fillPath(shape, QColor(brand.door));
        if (m_message.kind == Kind::Copied && drained > 0.0) {
            painter.setClipPath(shape);
            painter.fillRect(mirrored(QRectF(0, strip.bottom() - drain, stripW * drained, drain)), QColor(brand.bolt));
        }
    }

    void Island::paintMessage(QPainter& painter, const QRect& nameRect)
    {
        if (m_reveal <= 0.0) {
            return;
        }
        const auto brand = brandTokens(isDark());
        const bool rtl = isRightToLeft();
        const int visible = qRound((shownWidth() - markBox()) * m_reveal);
        const int full = stripWidth() - markBox();
        const auto mirrored = [&nameRect, rtl](QRect r) {
            if (rtl) {
                r.moveLeft(nameRect.right() + 1 - r.left() - r.width() + nameRect.left());
            }
            return r;
        };
        painter.save();
        painter.setClipRect(mirrored(QRect(0, 0, visible, nameRect.height())));
        painter.setOpacity(std::clamp((std::min(m_reveal, m_changed) - 0.35) / 0.4, 0.0, 1.0));
        const int alignment = QStyle::visualAlignment(layoutDirection(), Qt::AlignLeading | Qt::AlignVCenter)
                              | Qt::TextSingleLine;

        int end = full - Metrics::s(TrailingPad);
        painter.setPen(QColor(brand.bolt));
        if (!m_message.actionText.isEmpty()) {
            painter.setFont(messageFont());
            const int width = painter.fontMetrics().horizontalAdvance(m_message.actionText);
            painter.drawText(mirrored(QRect(end - width, 0, width + 1, nameRect.height())), alignment, m_message.actionText);
            end -= width + Metrics::s(12);
        }
        if (m_message.kind == Kind::Copied && m_countdownTotal > 0) {
            painter.setFont(countFont());
            const int width = painter.fontMetrics().horizontalAdvance(QStringLiteral("00"));
            painter.drawText(mirrored(QRect(end - width, 0, width + 1, nameRect.height())),
                             Qt::AlignCenter | Qt::TextSingleLine,
                             QString::number(m_secondsLeft));
            end -= width + Metrics::s(8);
        }
        painter.setFont(messageFont());
        painter.setPen(QColor(brand.doorText));
        const int start = Metrics::s(TextGap);
        const QRect words = mirrored(QRect(start, 0, std::max(0, end - start), nameRect.height()));
        painter.drawText(words, alignment, painter.fontMetrics().elidedText(m_message.text, Qt::ElideRight, words.width() + 1));
        painter.restore();
    }

    bool Island::event(QEvent* event)
    {
        if (event->type() == QEvent::Hide) {
            // Nothing is said to an empty room, and nothing old is said on return.
            if (m_slide) {
                m_slide->stop();
            }
            if (m_change) {
                m_change->stop();
            }
            m_leave->stop();
            m_changed = 1.0;
            m_reveal = 0.0;
            m_leaving = false;
            m_message = {};
        }
        return QWidget::event(event);
    }
} // namespace Qafl::Shell
