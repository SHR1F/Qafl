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

#ifndef QAFL_MOTION_H
#define QAFL_MOTION_H

#include <QEasingCurve>
#include <QPointer>
#include <QRectF>

#include <functional>
#include <optional>

class QString;
class QVariantAnimation;
class QWidget;

namespace Qafl::Motion
{
    namespace Duration
    {
        constexpr int Palette = 90;
        constexpr int HoverFade = 100;
        constexpr int Toast = 120;
        constexpr int SegmentSlide = 140;
        // The lock's own moves (DESIGN.md section 14). The vault is ready before any of them starts.
        constexpr int Bolt = 420;
        constexpr int Island = 420;
        constexpr int IslandLeave = 180;
    }

    // The lock's parts and how they move (DESIGN.md section 14). Everything here is a plain function of
    // time, so the phone, the browser and the tests can hold the same numbers against it.
    namespace Lock
    {
        constexpr int Opening = 520;
        constexpr int Refused = 360;
        constexpr int Closing = 400;
        constexpr int Waiting = 1000; // one round of both pins; repeats
        constexpr int Hop = 360;
        constexpr int PinFall = 200;
        constexpr int PinStagger = 40;
        constexpr qreal Raised = 48.0; // in the logo's 256-unit box

        struct Pose
        {
            qreal right = 0.0; // how high each pin stands above its place
            qreal left = 0.0;
            qreal bolt = 0.0; // 0 closed over the pins, 1 out of the door
            qreal fold = 0.0; // 0 a door as large as the window, 1 the logo
        };

        qreal rise(qreal ms, qreal at, qreal height, qreal from = 0.0);
        qreal fall(qreal ms, qreal at, qreal height);
        Pose waiting(qreal ms);
        Pose opening(qreal ms, const Pose& from = {});
        Pose refused(qreal ms, const Pose& from = {});
        Pose closing(qreal ms);
        Pose hop(qreal ms);
    } // namespace Lock

    bool enabled();
    // Quick at first, then settling: how a bolt slides home.
    QEasingCurve settle();
    void setEnabledOverride(std::optional<bool> enabled);

    void showPalette(QWidget* window);
    void showToast(QWidget* parent, const QString& message);

    enum class CopiedField { Password, Username, OneTimeCode, Website, Value };
    // Spec 9: "Password copied · clears in 30 s". The clearing part follows the
    // clipboard settings and is left out when clearing is off.
    QString copiedText(CopiedField field);
    void showCopiedToast(QWidget* parent, CopiedField field);
    // A window whose logo speaks for itself takes the copied message instead of a toast. The
    // presenter gets the words without the countdown, which the logo shows on its own.
    void setCopiedPresenter(QWidget* window, std::function<void(const QString& what)> presenter);
    QWidget* showActionToast(QWidget* owner,
                             const QString& message,
                             const QString& actionText,
                             std::function<void()> action);

    class SlidingPill final
    {
    public:
        explicit SlidingPill(QWidget* host);
        ~SlidingPill();

        void moveTo(const QRectF& target, bool animate = true);
        void snapTo(const QRectF& target);
        void reset();
        bool hasRect() const;
        bool isAnimating() const;
        QRectF currentRect() const;

    private:
        void stopAnimation();

        QPointer<QWidget> m_host;
        QPointer<QVariantAnimation> m_anim;
        QRectF m_rect;
        bool m_initialized = false;
    };

    class HoverFader final
    {
    public:
        explicit HoverFader(QWidget* host);
        ~HoverFader();

        void setHovered(bool hovered);
        qreal value() const;

    private:
        void stopAnimation();

        QPointer<QWidget> m_host;
        QPointer<QVariantAnimation> m_anim;
        qreal m_value = 0.0;
        bool m_hovered = false;
    };
} // namespace Qafl::Motion

#endif // QAFL_MOTION_H
