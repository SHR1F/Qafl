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

#include "gui/styles/qafl/QaflMotion.h"
#include "gui/styles/qafl/QaflMetrics.h"

#include "gui/styles/qafl/QaflPalette.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/styles/qafl/QaflType.h"
#include "core/Config.h"

#include <QAction>
#include <QCoreApplication>
#include <QCloseEvent>
#include <QElapsedTimer>
#include <QHBoxLayout>
#include <QEvent>
#include <QGraphicsEffect>
#include <QLabel>
#include <QPainter>
#include <QPropertyAnimation>
#include <QPushButton>
#include <QTimer>
#include <QVariantAnimation>
#include <QWidget>

#include <cmath>
#include <utility>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace Qafl::Motion
{
    namespace
    {
        std::optional<bool> g_override;
        QPointer<QWidget> g_copiedWindow;
        std::function<void(const QString&)> g_copiedPresenter;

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
                : QLabel(parent, Qt::ToolTip | Qt::WindowDoesNotAcceptFocus | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint)
            {
                setObjectName("qaflToast");
                setAttribute(Qt::WA_ShowWithoutActivating);
                setAttribute(Qt::WA_TransparentForMouseEvents);
                setAttribute(Qt::WA_TranslucentBackground);
                setTextFormat(Qt::PlainText);
                setContentsMargins(Metrics::margins(14, 8));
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
                    painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5),
                                            Metrics::sf(Metrics::RadiusContainer),
                                            Metrics::sf(Metrics::RadiusContainer));
                }
                QLabel::paintEvent(event);
            }

        private:
            void position()
            {
                const auto parent = parentWidget();
                const auto x = parent->isRightToLeft() ? 16 : parent->width() - width() - 16;
                move(parent->mapToGlobal(QPoint(x, parent->height() - height() - Metrics::s(24))));
            }

            QTimer m_timeout;
        };

        class ActionToast final : public QWidget
        {
        public:
            ActionToast(QWidget* owner, const QString& message, const QString& actionText, std::function<void()> action)
                : QWidget(owner->window())
                , m_owner(owner)
            {
                setObjectName(QStringLiteral("qaflActionToast"));
                auto* row = new QHBoxLayout(this);
                row->setContentsMargins(Metrics::s(14),
                                        Metrics::s(Metrics::Space2),
                                        Metrics::s(Metrics::Space2),
                                        Metrics::s(Metrics::Space2));
                auto* label = new QLabel(message, this);
                label->setTextFormat(Qt::PlainText);
                label->setWordWrap(true);
                label->setMaximumWidth(Metrics::s(320));
                Type::apply(label, Type::body);
                row->addWidget(label);

                auto* button = new QPushButton(actionText, this);
                button->setObjectName(QStringLiteral("qaflToastUndo"));
                button->setAutoDefault(false);
                Type::apply(button, Type::controlLabel);
                row->addWidget(button);
                auto* shortcut = new QAction(actionText, this);
                shortcut->setObjectName(QStringLiteral("qaflToastUndoShortcut"));
                shortcut->setShortcut(QKeySequence::Undo);
                shortcut->setShortcutContext(Qt::WindowShortcut);
                parentWidget()->addAction(shortcut);
                const auto invoke = [this, action = std::move(action)] {
                    if (isVisible() && m_owner->isVisible()) {
                        dismiss();
                        action();
                    }
                };
                connect(button, &QPushButton::clicked, this, invoke);
                connect(shortcut, &QAction::triggered, this, invoke);
                connect(m_owner, &QObject::destroyed, this, &ActionToast::dismiss);
                m_owner->installEventFilter(this);
                parentWidget()->installEventFilter(this);
                adjustSize();
                position();
                show();
                raise();
                if (enabled()) {
                    auto* opacity = new QGraphicsOpacityEffect(this);
                    setGraphicsEffect(opacity);
                    auto* fade = new QPropertyAnimation(opacity, "opacity", this);
                    fade->setStartValue(0.0);
                    fade->setEndValue(1.0);
                    fade->setDuration(Duration::Toast);
                    // An opacity effect renders the toast offscreen on every paint. Drop it once
                    // the fade is done instead of keeping it for the toast's whole 8 s life.
                    connect(fade, &QAbstractAnimation::finished, this, [this] { setGraphicsEffect(nullptr); });
                    fade->start(QAbstractAnimation::DeleteWhenStopped);
                }
                QTimer::singleShot(8000, this, &ActionToast::dismiss);
            }

            void dismiss()
            {
                hide();
                findChild<QAction*>(QStringLiteral("qaflToastUndoShortcut"))->setEnabled(false);
                deleteLater();
            }

        protected:
            void closeEvent(QCloseEvent* event) override
            {
                dismiss();
                event->accept();
            }

            bool eventFilter(QObject*, QEvent* event) override
            {
                if (event->type() == QEvent::Hide || event->type() == QEvent::Close) {
                    dismiss();
                } else if (event->type() == QEvent::Resize) {
                    position();
                }
                return false;
            }

            void paintEvent(QPaintEvent*) override
            {
                const auto colors = current();
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                painter.setPen(QColor(colors.borderSubtle));
                painter.setBrush(QColor(colors.bgElevated));
                painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5),
                                        Metrics::sf(Metrics::RadiusContainer),
                                        Metrics::sf(Metrics::RadiusContainer));
            }

        private:
            void position()
            {
                const auto* window = parentWidget();
                move(window->isRightToLeft() ? Metrics::s(16) : qMax(0, window->width() - width() - Metrics::s(16)),
                     qMax(0, window->height() - height() - 32));
            }

            QWidget* const m_owner;
        };

        class UnlockShake final : public QObject
        {
        public:
            explicit UnlockShake(QWidget* card)
                : QObject(card)
                , m_card(card)
                , m_animation(new QVariantAnimation(this))
                , m_basePos(card->pos())
            {
                setObjectName(QStringLiteral("qaflUnlockMotion"));
                m_animation->setObjectName(QStringLiteral("qaflUnlockShake"));
                m_animation->setStartValue(0.0);
                m_animation->setEndValue(1.0);
                m_animation->setDuration(Duration::UnlockError);
                connect(m_animation, &QVariantAnimation::valueChanged, this, [this] {
                    if (!m_card || !enabled()) {
                        finish();
                        return;
                    }
                    const auto progress = m_animation->currentValue().toReal();
                    constexpr double ThreeCycles = 6 * 3.141592653589793;
                    const int dx = qRound(8.0 * std::sin(progress * ThreeCycles) * (1.0 - progress));
                    m_card->move(m_basePos.x() + dx, m_basePos.y());
                });
                connect(m_animation, &QVariantAnimation::finished, this, &UnlockShake::finish);
                card->installEventFilter(this);
            }

            ~UnlockShake() override
            {
                restorePosition();
            }

            void start()
            {
                m_animation->start();
            }

            void stopAndRestore()
            {
                m_animation->stop();
                restorePosition();
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (watched == m_card) {
                    if (event->type() == QEvent::Hide) {
                        finish();
                    } else if (event->type() == QEvent::Resize) {
                        // Keep base Y synced if layout adjusts height during shake.
                        m_basePos.setY(m_card->y());
                    }
                }
                return QObject::eventFilter(watched, event);
            }

        private:
            void restorePosition()
            {
                if (m_card && !m_restored) {
                    m_restored = true;
                    m_card->move(m_basePos);
                }
            }

            void finish()
            {
                if (m_finished) {
                    return;
                }
                m_finished = true;
                m_animation->stop();
                restorePosition();
                deleteLater();
            }

            QPointer<QWidget> m_card;
            QVariantAnimation* const m_animation;
            QPoint m_basePos;
            bool m_restored = false;
            bool m_finished = false;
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
        if (Settings::hasReduceMotionOverride()) {
            return !Settings::reduceMotion();
        }
        return !qEnvironmentVariableIsSet("QAFL_NO_MOTION") && systemAnimationsOn();
    }

    QEasingCurve settle()
    {
        QEasingCurve curve(QEasingCurve::BezierSpline);
        curve.addCubicBezierSegment(QPointF(0.2, 0.9), QPointF(0.25, 1.0), QPointF(1.0, 1.0));
        return curve;
    }

    void setEnabledOverride(std::optional<bool> enabled)
    {
        g_override = enabled;
    }

    void showPalette(QWidget* window)
    {
        fadeWindow(window, 0.0, 1.0, Duration::Palette);
    }

    static QString copiedWhat(CopiedField field)
    {
        const char* const context = "Qafl::Motion";
        QString what;
        switch (field) {
        case CopiedField::Password: what = QCoreApplication::translate(context, "Password copied"); break;
        case CopiedField::Username: what = QCoreApplication::translate(context, "Username copied"); break;
        case CopiedField::OneTimeCode: what = QCoreApplication::translate(context, "One-time code copied"); break;
        case CopiedField::Website: what = QCoreApplication::translate(context, "Website copied"); break;
        case CopiedField::Value: what = QCoreApplication::translate(context, "Copied"); break;
        }
        return what;
    }

    QString copiedText(CopiedField field)
    {
        const char* const context = "Qafl::Motion";
        const QString what = copiedWhat(field);
        if (!config()->get(Config::Security_ClearClipboard).toBool()) {
            return what;
        }
        const int seconds = config()->get(Config::Security_ClearClipboardTimeout).toInt();
        if (seconds <= 0) {
            return what;
        }
        return QCoreApplication::translate(context, "%1 · clears in %2 s").arg(what).arg(seconds);
    }

    void showCopiedToast(QWidget* parent, CopiedField field)
    {
        if (!parent) {
            return;
        }
        if (g_copiedWindow && g_copiedWindow == parent->window() && parent->window()->isVisible() && isActive()) {
            g_copiedPresenter(copiedWhat(field));
            return;
        }
        showToast(parent, copiedText(field));
    }

    void setCopiedPresenter(QWidget* window, std::function<void(const QString& what)> presenter)
    {
        g_copiedWindow = window;
        g_copiedPresenter = std::move(presenter);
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

    QWidget* showActionToast(QWidget* owner,
                             const QString& message,
                             const QString& actionText,
                             std::function<void()> action)
    {
        if (!owner || !owner->isVisible()) {
            return nullptr;
        }
        for (auto* child : owner->window()->findChildren<QWidget*>(QStringLiteral("qaflActionToast"),
                                                                   Qt::FindDirectChildrenOnly)) {
            static_cast<ActionToast*>(child)->dismiss();
        }
        return new ActionToast(owner, message, actionText, std::move(action));
    }

    void shakeUnlockCard(QWidget* card)
    {
        if (!card || !enabled() || !card->isVisible()) {
            return;
        }
        if (auto* existing = card->findChild<QObject*>(QStringLiteral("qaflUnlockMotion"), Qt::FindDirectChildrenOnly)) {
            static_cast<UnlockShake*>(existing)->stopAndRestore();
            delete existing;
        }
        auto* shake = new UnlockShake(card);
        shake->start();
    }

    SlidingPill::SlidingPill(QWidget* host)
        : m_host(host)
    {
    }

    SlidingPill::~SlidingPill()
    {
        stopAnimation();
    }

    void SlidingPill::stopAnimation()
    {
        if (m_anim) {
            m_anim->stop();
            m_anim->deleteLater();
            m_anim = nullptr;
        }
    }

    void SlidingPill::moveTo(const QRectF& target, bool animate)
    {
        if (!target.isValid() || target.isEmpty()) {
            return;
        }
        if (!m_initialized || !animate || !enabled() || !m_host || !m_host->isVisible()) {
            stopAnimation();
            m_rect = target;
            m_initialized = true;
            if (m_host) {
                m_host->update();
            }
            return;
        }
        if (m_rect == target && !m_anim) {
            return;
        }
        const QRectF start = m_rect;
        stopAnimation();
        auto* anim = new QVariantAnimation(m_host);
        m_anim = anim;
        anim->setDuration(Duration::SegmentSlide);
        anim->setEasingCurve(QEasingCurve::OutCubic);
        anim->setStartValue(start);
        anim->setEndValue(target);
        QObject::connect(anim, &QVariantAnimation::valueChanged, m_host, [this](const QVariant& value) {
            m_rect = value.toRectF();
            if (m_host) {
                m_host->update();
            }
        });
        QObject::connect(anim, &QVariantAnimation::finished, m_host, [this] {
            if (m_host) {
                m_host->update();
                for (auto* child : m_host->findChildren<QWidget*>(QString{}, Qt::FindDirectChildrenOnly)) {
                    child->update();
                }
            }
        });
        anim->start(QAbstractAnimation::DeleteWhenStopped);
    }

    void SlidingPill::snapTo(const QRectF& target)
    {
        moveTo(target, false);
    }

    void SlidingPill::reset()
    {
        stopAnimation();
        m_rect = {};
        m_initialized = false;
    }

    bool SlidingPill::hasRect() const
    {
        return m_initialized;
    }

    bool SlidingPill::isAnimating() const
    {
        return m_anim && m_anim->state() == QAbstractAnimation::Running;
    }

    QRectF SlidingPill::currentRect() const
    {
        return m_rect;
    }

    HoverFader::HoverFader(QWidget* host)
        : m_host(host)
    {
    }

    HoverFader::~HoverFader()
    {
        stopAnimation();
    }

    void HoverFader::stopAnimation()
    {
        if (m_anim) {
            m_anim->stop();
            m_anim->deleteLater();
            m_anim = nullptr;
        }
    }

    void HoverFader::setHovered(bool hovered)
    {
        if (m_hovered == hovered && !m_anim) {
            return;
        }
        m_hovered = hovered;
        const qreal target = hovered ? 1.0 : 0.0;
        if (!enabled() || !m_host || !m_host->isVisible()) {
            stopAnimation();
            m_value = target;
            if (m_host) {
                m_host->update();
            }
            return;
        }
        const qreal start = m_value;
        stopAnimation();
        auto* anim = new QVariantAnimation(m_host);
        m_anim = anim;
        anim->setDuration(Duration::HoverFade);
        anim->setEasingCurve(QEasingCurve::OutCubic);
        anim->setStartValue(start);
        anim->setEndValue(target);
        QObject::connect(anim, &QVariantAnimation::valueChanged, m_host, [this](const QVariant& value) {
            m_value = value.toReal();
            if (m_host) {
                m_host->update();
            }
        });
        anim->start(QAbstractAnimation::DeleteWhenStopped);
    }

    qreal HoverFader::value() const
    {
        return m_value;
    }
} // namespace Qafl::Motion
