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

#include <QAbstractScrollArea>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QGraphicsEffect>
#include <QHash>
#include <QLineEdit>
#include <QPainter>
#include <QPointer>
#include <QSet>
#include <QStackedWidget>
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

        class FadeEffect : public QGraphicsEffect
        {
        public:
            explicit FadeEffect(QWidget* widget)
                : QGraphicsEffect(widget)
            {
                setEnabled(false);
                m_animation.setParent(this);
                m_animation.setStartValue(0.0);
                m_animation.setEndValue(1.0);
                m_animation.setEasingCurve(QEasingCurve::OutCubic);
                connect(&m_animation, &QVariantAnimation::valueChanged, this, [this] {
                    if (Motion::enabled()) {
                        update();
                    } else {
                        stop();
                    }
                });
                connect(&m_animation, &QVariantAnimation::finished, this, &FadeEffect::stop);
                widget->installEventFilter(this);
            }

            void play(int duration, int offset = 0, const QColor& surface = {})
            {
                stop();
                if (!Motion::enabled()) {
                    return;
                }
                m_offset = offset;
                m_surface = surface;
                m_animation.setDuration(duration);
                setEnabled(true);
                m_animation.start();
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (event->type() == QEvent::Hide) {
                    stop();
                }
                return QGraphicsEffect::eventFilter(watched, event);
            }

            void draw(QPainter* painter) override
            {
                const auto progress = m_animation.currentValue().toReal();
                painter->save();
                painter->setClipRect(sourceBoundingRect(), Qt::IntersectClip);
                if (m_surface.isValid()) {
                    painter->fillRect(sourceBoundingRect(), m_surface);
                }
                painter->setOpacity(progress);
                painter->translate(m_offset * (1.0 - progress), 0);
                drawSource(painter);
                painter->restore();
            }

        public:
            void stop()
            {
                m_animation.stop();
                setEnabled(false);
            }

        private:
            QVariantAnimation m_animation;
            int m_offset = 0;
            QColor m_surface;
        };

        class UnlockCardEffect : public QGraphicsEffect
        {
        public:
            explicit UnlockCardEffect(QWidget* page, QWidget* card)
                : QGraphicsEffect(card)
                , m_card(card)
            {
                setEnabled(false);
                setObjectName("qaflUnlockMotion");
                m_animation.setParent(this);
                m_animation.setStartValue(0.0);
                m_animation.setEndValue(1.0);
                connect(&m_animation, &QVariantAnimation::valueChanged, this, [this] {
                    if (!Motion::enabled()) {
                        reset();
                        return;
                    }
                    update();
                });
                connect(&m_animation, &QVariantAnimation::finished, this, &UnlockCardEffect::reset);
                page->installEventFilter(this);
            }

            void play(bool shake)
            {
                reset();
                if (!Motion::enabled() || !m_card->isVisible()) {
                    return;
                }
                m_shake = shake;
                m_animation.setDuration(shake ? 300 : 220);
                m_animation.setEasingCurve(shake ? QEasingCurve::Linear : QEasingCurve::OutCubic);
                setEnabled(true);
                m_animation.start();
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (event->type() == QEvent::Show) {
                    play(false);
                } else if (event->type() == QEvent::Hide) {
                    reset();
                }
                return QGraphicsEffect::eventFilter(watched, event);
            }

            QRectF boundingRectFor(const QRectF& sourceRect) const override
            {
                return sourceRect.adjusted(-8, 0, 8, 0);
            }

            void draw(QPainter* painter) override
            {
                const auto progress = m_animation.currentValue().toReal();
                painter->save();
                if (m_shake) {
                    constexpr double ThreeCycles = 6 * 3.141592653589793;
                    painter->translate(8 * std::sin(progress * ThreeCycles) * (1 - progress), 0);
                } else {
                    const auto center = sourceBoundingRect().center();
                    const auto scale = 0.97 + 0.03 * progress;
                    painter->setOpacity(progress);
                    painter->translate(center);
                    painter->scale(scale, scale);
                    painter->translate(-center);
                }
                drawSource(painter);
                painter->restore();
            }

        private:
            void reset()
            {
                m_animation.stop();
                setEnabled(false);
            }

            QWidget* const m_card;
            QVariantAnimation m_animation;
            bool m_shake = false;
        };

        struct Key
        {
            const QWidget* widget;
            Channel channel;
            quintptr subKey;

            bool operator==(const Key& o) const
            {
                return widget == o.widget && channel == o.channel && subKey == o.subKey;
            }
        };

        size_t qHash(const Key& k, size_t seed = 0)
        {
            return qHashMulti(seed, k.widget, static_cast<quint8>(k.channel), k.subKey);
        }

        struct Entry
        {
            QVariantAnimation* anim = nullptr;
            bool target = false;
            qreal value = 0.0;
        };

        struct RectEntry
        {
            QVariantAnimation* anim = nullptr;
            QRectF target;
            QRectF value;
        };

        // Owns every running animation. Parented to the application, so it goes away with it.
        class Engine : public QObject
        {
        public:
            static Engine* instance()
            {
                static QPointer<Engine> engine;
                if (!engine) {
                    if (!QCoreApplication::instance()) {
                        return nullptr;
                    }
                    engine = new Engine(QCoreApplication::instance());
                }
                return engine;
            }

            QHash<Key, Entry> entries;
            QHash<const QWidget*, RectEntry> rects;

            void watch(const QWidget* widget)
            {
                if (m_watched.contains(widget)) {
                    return;
                }
                m_watched.insert(widget);
                // Only the pointer value is used after destruction, as a key to drop.
                connect(widget, &QObject::destroyed, this, [this, widget] { forget(widget); });
            }

            void forget(const QWidget* widget)
            {
                for (auto it = entries.begin(); it != entries.end();) {
                    if (it.key().widget == widget) {
                        delete it->anim;
                        it = entries.erase(it);
                    } else {
                        ++it;
                    }
                }
                auto r = rects.find(widget);
                if (r != rects.end()) {
                    delete r->anim;
                    rects.erase(r);
                }
                m_watched.remove(widget);
            }

            // Repaint what shows the animation. Item views paint rows on their viewport.
            static void repaint(const QWidget* widget)
            {
                auto w = const_cast<QWidget*>(widget);
                if (auto area = qobject_cast<QAbstractScrollArea*>(w)) {
                    area->viewport()->update();
                } else {
                    w->update();
                }
            }

        private:
            using QObject::QObject;
            QSet<const QWidget*> m_watched;
        };

        // Hover, press and focus start from "off" the first time a widget is seen, so a widget
        // that appears under the mouse still fades in. Check states start at their real value,
        // so already-checked boxes don't animate when a dialog opens.
        bool startsAtTarget(Channel channel)
        {
            return channel == Channel::Check;
        }

        bool systemAnimationsOn()
        {
#ifdef Q_OS_WIN
            // Cheap, but painted controls ask many times per frame: re-read at most once a second.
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
    } // namespace

    bool enabled()
    {
        if (g_override.has_value()) {
            return *g_override;
        }
        static const bool envOff = qEnvironmentVariableIsSet("QAFL_NO_MOTION");
        return !envOff && systemAnimationsOn();
    }

    void setEnabledOverride(std::optional<bool> enabled)
    {
        g_override = enabled;
    }

    qreal value(const QWidget* widget, Channel channel, bool on, int durationIn, int durationOut, quintptr subKey)
    {
        const qreal goal = on ? 1.0 : 0.0;
        auto engine = Engine::instance();
        if (!widget || !engine) {
            return goal;
        }
        const Key key{widget, channel, subKey};
        if (!enabled()) {
            auto it = engine->entries.find(key);
            if (it != engine->entries.end()) {
                delete it->anim;
                engine->entries.erase(it);
            }
            return goal;
        }

        auto it = engine->entries.find(key);
        if (it == engine->entries.end()) {
            engine->watch(widget);
            Entry fresh;
            fresh.target = startsAtTarget(channel) ? on : false;
            fresh.value = fresh.target ? 1.0 : 0.0;
            it = engine->entries.insert(key, fresh);
        }
        if (it->target == on) {
            return it->value;
        }

        // The target changed: glide from wherever we are now. A reversal half-way through
        // takes half the time, so quick in-and-out hovers never lag behind the mouse.
        it->target = on;
        const int full = on ? durationIn : (durationOut < 0 ? durationIn : durationOut);
        const int duration = qRound(full * qAbs(goal - it->value));
        if (duration <= 0) {
            if (it->anim) {
                it->anim->stop();
            }
            it->value = goal;
            return goal;
        }
        if (!it->anim) {
            it->anim = new QVariantAnimation(engine);
            QObject::connect(it->anim, &QVariantAnimation::valueChanged, engine, [engine, key](const QVariant& v) {
                auto e = engine->entries.find(key);
                if (e != engine->entries.end()) {
                    e->value = v.toReal();
                    Engine::repaint(key.widget);
                }
            });
            QObject::connect(it->anim, &QVariantAnimation::finished, engine, [engine, key] {
                // Rows and other hover keys come and go; drop them once they are back to "off".
                auto e = engine->entries.find(key);
                if (e != engine->entries.end() && !e->target && !startsAtTarget(key.channel)) {
                    e->anim->deleteLater();
                    engine->entries.erase(e);
                }
            });
        }
        it->anim->stop();
        it->anim->setEasingCurve(QEasingCurve::OutCubic);
        it->anim->setStartValue(it->value);
        it->anim->setEndValue(goal);
        it->anim->setDuration(duration);
        it->anim->start();
        return it->value;
    }

    QRectF rect(const QWidget* widget, const QRectF& target, int duration)
    {
        auto engine = Engine::instance();
        if (!widget || !engine) {
            return target;
        }
        if (!enabled()) {
            auto it = engine->rects.find(widget);
            if (it != engine->rects.end()) {
                delete it->anim;
                engine->rects.erase(it);
            }
            return target;
        }
        auto it = engine->rects.find(widget);
        if (it == engine->rects.end()) {
            engine->watch(widget);
            RectEntry fresh;
            fresh.target = target;
            fresh.value = target;
            engine->rects.insert(widget, fresh);
            return target;
        }
        if (it->target == target) {
            return it->value;
        }
        it->target = target;
        if (!it->anim) {
            it->anim = new QVariantAnimation(engine);
            QObject::connect(it->anim, &QVariantAnimation::valueChanged, engine, [engine, widget](const QVariant& v) {
                auto e = engine->rects.find(widget);
                if (e != engine->rects.end()) {
                    e->value = v.toRectF();
                    Engine::repaint(widget);
                }
            });
        }
        it->anim->stop();
        it->anim->setEasingCurve(QEasingCurve::InOutCubic);
        it->anim->setStartValue(it->value);
        it->anim->setEndValue(target);
        it->anim->setDuration(duration);
        it->anim->start();
        return it->value;
    }

    void watchUnlockCard(QWidget* page, QWidget* card)
    {
        card->setGraphicsEffect(new UnlockCardEffect(page, card));
    }

    void shakeUnlockCard(QWidget* card)
    {
        if (auto effect = dynamic_cast<UnlockCardEffect*>(card->graphicsEffect())) {
            effect->play(true);
        }
    }

    void watchPasswordField(QLineEdit* field)
    {
        auto effect = new FadeEffect(field);
        field->setGraphicsEffect(effect);
        // Paint the current field over its stable background. The previous password is never
        // read or captured, and the signal's text argument never enters the animation.
        QObject::connect(field, &QLineEdit::textChanged, effect, [field, effect] {
            if (field->isVisible()) {
                effect->play(Duration::Password);
            }
        });
    }

    void watchSettingsPages(QStackedWidget* stack)
    {
        auto effect = new FadeEffect(stack);
        stack->setGraphicsEffect(effect);
        QObject::connect(stack, &QStackedWidget::currentChanged, effect, [stack, effect](int index) {
            if (index >= 0 && stack->isVisible()) {
                effect->play(Duration::Page, stack->isRightToLeft() ? -12 : 12);
            }
        });
    }

    void fadeInMenu(QWidget* menu, const QColor& surface)
    {
        if (!enabled()) {
            stopMenuFade(menu);
            return;
        }
        auto* effect = dynamic_cast<FadeEffect*>(menu->graphicsEffect());
        if (!effect && !menu->graphicsEffect()) {
            effect = new FadeEffect(menu);
            menu->setGraphicsEffect(effect);
        }
        if (effect) {
            effect->play(Duration::Menu, 0, surface);
        }
    }

    void stopMenuFade(QWidget* menu)
    {
        if (auto* effect = dynamic_cast<FadeEffect*>(menu->graphicsEffect())) {
            effect->stop();
        }
    }

    QColor blend(const QColor& from, const QColor& to, qreal t)
    {
        if (t <= 0.0) {
            return from;
        }
        if (t >= 1.0) {
            return to;
        }
        const QColor a = from.toRgb();
        const QColor b = to.toRgb();
        return QColor::fromRgbF(static_cast<float>(a.redF() + (b.redF() - a.redF()) * t),
                                static_cast<float>(a.greenF() + (b.greenF() - a.greenF()) * t),
                                static_cast<float>(a.blueF() + (b.blueF() - a.blueF()) * t),
                                static_cast<float>(a.alphaF() + (b.alphaF() - a.alphaF()) * t));
    }
} // namespace Qafl::Motion
