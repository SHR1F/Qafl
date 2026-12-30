/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gui/qafl/settings/QaflSentence.h"

#include "gui/qafl/settings/QaflSettingsPicks.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflType.h"

#include <QAbstractItemView>
#include <QEvent>
#include <QPainter>
#include <QRegularExpression>
#include <QWheelEvent>

#include <algorithm>

namespace Qafl
{
    namespace
    {
        constexpr int PickHeight = 34;
        constexpr int PickPad = 11;
        constexpr int ChevronSide = 12;
        constexpr int ChevronGap = 6;
        constexpr int LineGap = 8;
        constexpr qreal ChevronHalf = 4.0;
        constexpr qreal ChevronLine = 1.75;
    } // namespace

    SentencePick::SentencePick(QWidget* parent)
        : QComboBox(parent)
    {
        setCursor(Qt::PointingHandCursor);
        setFocusPolicy(Qt::StrongFocus);
        setAttribute(Qt::WA_Hover);
        setProperty("qaflSentencePick", true);
        Type::apply(this, Type::sentencePick);
        installThemeRefresh(this, [this] { update(); });
        connect(this, &QComboBox::currentIndexChanged, this, [this] { updateGeometry(); });
    }

    QString SentencePick::shownText() const
    {
        const auto words = currentData(Picks::WordsRole).toString();
        return words.isEmpty() ? currentText() : words;
    }

    QSize SentencePick::sizeHint() const
    {
        // Letters can end a little past their advance, so the words get a pixel or two more than they measure.
        return {fontMetrics().horizontalAdvance(shownText()) + Metrics::s(2 * PickPad + ChevronGap + ChevronSide) + 2,
                Metrics::s(PickHeight)};
    }

    QSize SentencePick::minimumSizeHint() const
    {
        return {Metrics::s(2 * PickPad + ChevronGap + ChevronSide + 40), Metrics::s(PickHeight)};
    }

    void SentencePick::showPopup()
    {
        // The list is as wide as its longest choice, not as the word that shows now.
        view()->setMinimumWidth(view()->sizeHintForColumn(0) + Metrics::s(24));
        QComboBox::showPopup();
    }

    void SentencePick::paintEvent(QPaintEvent*)
    {
        const auto colors = current();
        const bool on = isEnabled();
        const bool hot = on && (underMouse() || view()->isVisible());
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const QRectF body = QRectF(rect()).adjusted(1, 1, -1, -1);
        const qreal round = Metrics::sf(Metrics::RadiusControl);
        painter.setPen(isHighContrast() || hot ? QPen(QColor(on ? colors.accent : colors.borderStrong), 1.0) : Qt::NoPen);
        painter.setBrush(QColor(on ? colors.accentSubtle : colors.bgControl));
        painter.drawRoundedRect(body, round, round);
        const QColor ink(on ? colors.accentSubtleText : colors.textDisabled);
        const auto at = [this](const QRect& rect) { return QStyle::visualRect(layoutDirection(), this->rect(), rect); };
        const int side = Metrics::s(ChevronSide);
        const QRect chevron(width() - Metrics::s(PickPad) - side, (height() - side) / 2, side, side);
        const auto middle = QRectF(at(chevron)).center();
        const qreal half = Metrics::sf(ChevronHalf);
        painter.setPen(QPen(ink, Metrics::sf(ChevronLine), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.setBrush(Qt::NoBrush);
        painter.drawPolyline(QPolygonF{middle + QPointF(-half, -half / 2), middle + QPointF(0, half / 2), middle + QPointF(half, -half / 2)});
        const QRect words(Metrics::s(PickPad), 0, chevron.left() - Metrics::s(ChevronGap + PickPad), height());
        painter.setPen(ink);
        painter.setFont(font());
        painter.drawText(at(words),
                         Qt::AlignCenter | Qt::TextSingleLine,
                         fontMetrics().elidedText(shownText(), Qt::ElideRight, words.width()));
        if (hasFocus() && Painter::shouldDrawFocusRing(this)) {
            Painter::drawFocusRing(painter, QRectF(rect()).adjusted(1, 1, -1, -1), round);
        }
    }

    void SentencePick::wheelEvent(QWheelEvent* event)
    {
        event->ignore(); // the page scrolls, the choice stays
    }

    void SentencePick::changeEvent(QEvent* event)
    {
        QComboBox::changeEvent(event);
        if (event->type() == QEvent::FontChange || event->type() == QEvent::EnabledChange) {
            updateGeometry();
            update();
        }
    }

    Sentence::Sentence(QWidget* parent)
        : QWidget(parent)
    {
        QSizePolicy policy(QSizePolicy::Expanding, QSizePolicy::Minimum);
        policy.setHeightForWidth(true);
        setSizePolicy(policy);
        Type::apply(this, Type::sentence);
        installThemeRefresh(this, [this] { update(); });
    }

    SentencePick* Sentence::addPick(const QString& name, const QString& accessibleName, const QString& description)
    {
        auto* pick = new SentencePick(this);
        pick->setObjectName(name);
        pick->setAccessibleName(accessibleName);
        pick->setAccessibleDescription(description);
        m_picks.append(pick);
        connect(pick, &QComboBox::currentIndexChanged, this, [this] { arrange(); });
        return pick;
    }

    void Sentence::setText(const QString& text)
    {
        if (m_text == text) {
            return;
        }
        m_text = text;
        m_pieces.clear();
        static const QRegularExpression slot(QStringLiteral("%(\\d)"));
        const auto parts = text.split(QLatin1Char(' '), Qt::SkipEmptyParts);
        for (const auto& part : parts) {
            Piece piece;
            const auto match = slot.match(part);
            if (match.hasMatch()) {
                piece.pick = match.captured(1).toInt() - 1;
                piece.before = part.left(match.capturedStart());
                piece.after = part.mid(match.capturedEnd());
            } else {
                piece.before = part;
            }
            m_pieces.append(piece);
        }
        for (int i = 0; i < m_picks.size(); ++i) {
            m_picks.at(i)->setVisible(
                std::any_of(m_pieces.cbegin(), m_pieces.cend(), [i](const Piece& piece) { return piece.pick == i; }));
        }
        arrange();
    }

    QString Sentence::words() const
    {
        auto text = m_text;
        for (int i = 0; i < m_picks.size(); ++i) {
            text.replace(QLatin1Char('%') + QString::number(i + 1), m_picks.at(i)->shownText());
        }
        return text;
    }

    // Lines are filled from the reading side. A word and what stands against it stay together.
    QList<Sentence::Placed> Sentence::place(int width, int* height) const
    {
        const QFontMetrics metrics(font());
        const int space = metrics.horizontalAdvance(QLatin1Char(' ')) + Metrics::s(1);
        const int line = Metrics::s(PickHeight);
        QList<Placed> placed;
        int x = 0;
        int y = 0;
        for (const auto& piece : m_pieces) {
            const auto* pick = piece.pick >= 0 && piece.pick < m_picks.size() ? m_picks.at(piece.pick) : nullptr;
            const int before = metrics.horizontalAdvance(piece.before);
            const int after = metrics.horizontalAdvance(piece.after);
            const int middle = pick ? qMin(pick->sizeHint().width(), qMax(0, width - before - after)) : 0;
            const int all = before + middle + after;
            if (x > 0 && x + all > width) {
                x = 0;
                y += line + Metrics::s(LineGap);
            }
            if (!piece.before.isEmpty()) {
                placed.append({piece.before, QRect(x, y, before, line), -1});
            }
            if (pick) {
                placed.append({{}, QRect(x + before, y, middle, line), piece.pick});
            }
            if (!piece.after.isEmpty()) {
                placed.append({piece.after, QRect(x + before + middle, y, after, line), -1});
            }
            x += all + space;
        }
        if (height) {
            *height = m_pieces.isEmpty() ? 0 : y + line;
        }
        if (isRightToLeft()) {
            for (auto& one : placed) {
                one.rect.moveLeft(width - one.rect.right() - 1);
            }
        }
        return placed;
    }

    void Sentence::arrange()
    {
        m_placed = place(width(), nullptr);
        for (const auto& one : std::as_const(m_placed)) {
            if (one.pick >= 0) {
                m_picks.at(one.pick)->setGeometry(one.rect);
            }
        }
        setAccessibleName(words());
        updateGeometry();
        update();
    }

    bool Sentence::hasHeightForWidth() const
    {
        return true;
    }

    int Sentence::heightForWidth(int width) const
    {
        int height = 0;
        place(width, &height);
        return height;
    }

    QSize Sentence::sizeHint() const
    {
        const int width = this->width() > 0 ? this->width() : Metrics::s(480);
        return {width, heightForWidth(width)};
    }

    QSize Sentence::minimumSizeHint() const
    {
        return {Metrics::s(160), Metrics::s(PickHeight)};
    }

    void Sentence::paintEvent(QPaintEvent*)
    {
        QPainter painter(this);
        painter.setFont(font());
        painter.setPen(QColor(current().textPrimary));
        for (const auto& one : std::as_const(m_placed)) {
            if (one.pick < 0) {
                painter.drawText(one.rect, Qt::AlignCenter | Qt::TextSingleLine | Qt::TextDontClip, one.word);
            }
        }
    }

    void Sentence::resizeEvent(QResizeEvent* event)
    {
        QWidget::resizeEvent(event);
        arrange();
    }

    void Sentence::changeEvent(QEvent* event)
    {
        QWidget::changeEvent(event);
        if (event->type() == QEvent::FontChange || event->type() == QEvent::LayoutDirectionChange) {
            arrange();
        }
    }

    bool Sentence::event(QEvent* event)
    {
        if (event->type() == QEvent::LayoutRequest) {
            arrange();
        }
        return QWidget::event(event);
    }
} // namespace Qafl
