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

#include "QaflMotion.h"

#include "QaflPalette.h"

#include <QElapsedTimer>
#include <QEvent>
#include <QGraphicsEffect>
#include <QLabel>
#include <QPainter>
#include <QPropertyAnimation>
#include <QTimer>
#include <QVariantAnimation>
#include <QWidget>

#include <cmath>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace Qafl::Motion
{
    namespace
    {
        std::optional<bool> g_override;

        bool systemAnimationsOn()
        {
#ifdef Q_OS_WIN
            static QElapsedTimer lastRead;
            static bool cached = true;
            if (!lastRead.isValid() || lastRead.elapsed() > 1000) {
                BOOL on = TRUE;
                if (SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &on, 0)) {
                    cached = on != FALSE;
                }
                lastRead.restart();
            }
            return cached;
#else
            return true;
#endif
        }

        void fadeWindow(QWidget* window, qreal start, qreal end, int duration)
        {
            delete window->findChild<QPropertyAnimation*>("qaflWindowFade", Qt::FindDirectChildrenOnly);
            if (!enabled()) {
                window->setWindowOpacity(1.0);
                window->setVisible(end > 0);
                return;
            }

            window->setWindowOpacity(start);
            if (end > 0) {
                window->show();
            }
            auto animation = new QPropertyAnimation(window, "windowOpacity", window);
            animation->setObjectName("qaflWindowFade");
            animation->setStartValue(start);
            animation->setEndValue(end);
            animation->setDuration(duration);
            animation->setEasingCurve(end > 0 ? QEasingCurve::OutCubic : QEasingCurve::InCubic);
            if (end == 0) {
                QObject::connect(animation, &QPropertyAnimation::finished, window, &QWidget::hide);
            }
            animation->start(QAbstractAnimation::DeleteWhenStopped);
        }

        class Toast final : public QLabel
        {
        public:
            explicit Toast(QWidget* parent)
                : QLabel(parent, Qt::ToolTip | Qt::WindowDoesNotAcceptFocus)
            {
                setObjectName("qaflToast");
                setAttribute(Qt::WA_ShowWithoutActivating);
                setAttribute(Qt::WA_TransparentForMouseEvents);
                setAttribute(Qt::WA_TranslucentBackground);
                setTextFormat(Qt::PlainText);
                setContentsMargins(14, 8, 14, 8);
                m_timeout.setSingleShot(true);
                connect(&m_timeout, &QTimer::timeout, this, [this] {
                    if (isVisible()) {
                        fadeWindow(this, windowOpacity(), 0.0, Duration::Toast);
                    }
                });
                parent->installEventFilter(this);
            }

            void present(const QString& message)
            {
                const auto tokens = current();
                auto colors = palette();
                colors.setColor(QPalette::WindowText, QColor(tokens.textPrimary));
                setPalette(colors);
                setText(message);
                setAccessibleName(message);
                adjustSize();
                position();
                fadeWindow(this, 0.0, 1.0, Duration::Toast);
                m_timeout.start(2500);
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                switch (event->type()) {
                case QEvent::Hide: hide(); break;
                case QEvent::Move:
                case QEvent::Resize:
                    if (isVisible()) {
                        position();
                    }
                    break;
                default: break;
                }
                return QLabel::eventFilter(watched, event);
            }

            void paintEvent(QPaintEvent* event) override
            {
                const auto tokens = current();
                {
                    QPainter painter(this);
                    painter.setRenderHint(QPainter::Antialiasing);
                    painter.setPen(QColor(tokens.borderSubtle));
                    painter.setBrush(QColor(tokens.bgElevated));
                    painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 8, 8);
                }
                QLabel::paintEvent(event);
            }

        private:
            void position()
            {
                const auto parent = parentWidget();
                const auto x = parent->isRightToLeft() ? 16 : parent->width() - width() - 16;
                move(parent->mapToGlobal(QPoint(x, parent->height() - height() - 24)));
            }

            QTimer m_timeout;
        };

        class UnlockShake final : public QGraphicsEffect
        {
        public:
            explicit UnlockShake(QWidget* card)
                : QGraphicsEffect(card)
                , m_card(card)
                , m_animation(new QVariantAnimation(this))
            {
                setObjectName("qaflUnlockMotion");
                m_animation->setStartValue(0.0);
                m_animation->setEndValue(1.0);
                m_animation->setDuration(Duration::UnlockError);
                connect(m_animation, &QVariantAnimation::valueChanged, this, [this] {
                    if (enabled()) {
                        update();
                    } else {
                        finish();
                    }
                });
                connect(m_animation, &QVariantAnimation::finished, this, &UnlockShake::finish);
                card->installEventFilter(this);
            }

            void start()
            {
                m_animation->start();
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (event->type() == QEvent::Hide) {
                    finish();
                }
                return QGraphicsEffect::eventFilter(watched, event);
            }

            QRectF boundingRectFor(const QRectF& source) const override
            {
                return source.adjusted(-8, 0, 8, 0);
            }

            void draw(QPainter* painter) override
            {
                const auto progress = m_animation->currentValue().toReal();
                constexpr double ThreeCycles = 6 * 3.141592653589793;
                painter->save();
                painter->translate(8 * std::sin(progress * ThreeCycles) * (1 - progress), 0);
                drawSource(painter);
                painter->restore();
            }

        private:
            void finish()
            {
                m_animation->stop();
                setEnabled(false);
                QTimer::singleShot(0, this, [this] { m_card->setGraphicsEffect(nullptr); });
            }

            QWidget* const m_card;
            QVariantAnimation* const m_animation;
        };
    } // namespace

    bool enabled()
    {
        if (isHighContrast()) {
            return false;
        }
        if (g_override.has_value()) {
            return *g_override;
        }
        return !qEnvironmentVariableIsSet("QAFL_NO_MOTION") && systemAnimationsOn();
    }

    void setEnabledOverride(std::optional<bool> enabled)
    {
        g_override = enabled;
    }

    void showPalette(QWidget* window)
    {
        fadeWindow(window, 0.0, 1.0, Duration::Palette);
    }

    void showToast(QWidget* parent, const QString& message)
    {
        if (!parent->isVisible()) {
            return;
        }
        auto toast = static_cast<Toast*>(parent->findChild<QLabel*>("qaflToast", Qt::FindDirectChildrenOnly));
        if (!toast) {
            toast = new Toast(parent);
        }
        toast->present(message);
    }

    void shakeUnlockCard(QWidget* card)
    {
        if (!enabled() || !card->isVisible()) {
            return;
        }
        auto shake = new UnlockShake(card);
        card->setGraphicsEffect(shake);
        shake->start();
    }
} // namespace Qafl::Motion
