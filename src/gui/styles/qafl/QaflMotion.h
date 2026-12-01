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

#include <QColor>
#include <QRectF>

#include <optional>

class QLineEdit;
class QStackedWidget;
class QWidget;

// Paint-only animation engine for the Qafl styles (DESIGN.md section 14).
//
// The painter asks "how far along is this widget's hover / press / focus / check state?" and
// blends colors and sizes with the answer. The engine only schedules repaints; it never changes
// what a widget does, and nothing ever waits for an animation.
//
// Motion is off (every value jumps straight to its target) when:
//  - Windows "Animation effects" is turned off (SPI_GETCLIENTAREAANIMATION), or
//  - the environment variable QAFL_NO_MOTION is set (CTest sets it for every test, and the
//    CI screenshot script sets it, so timing can never make a test or screenshot flaky).
namespace Qafl::Motion
{
    enum class Channel : quint8
    {
        Hover,
        Press,
        Focus,
        Check,
    };

    // DESIGN.md section 14 timings, in milliseconds. Nothing is longer than 300 ms.
    namespace Duration
    {
        constexpr int Hover = 120;
        constexpr int PressIn = 80;
        constexpr int PressOut = 120;
        constexpr int Focus = 120;
        constexpr int State = 180; // check, toggle, tab underline
        constexpr int Strength = 180;
        constexpr int Password = 120;
        constexpr int Page = 220;
        constexpr int Menu = 100;
    } // namespace Duration

    // True when animations should play right now.
    bool enabled();

    // Tests only: force motion on (true) or off (false), or std::nullopt to use the real rules.
    void setEnabledOverride(std::optional<bool> enabled);

    // Progress (0.0 to 1.0) of `channel` on `widget` toward `on`. The first time a key is seen it
    // starts at its target (no animation on first paint). `subKey` tells apart several animated
    // things painted by one widget (for example the rows of a list). While animating, the engine
    // repaints `widget` (or its viewport, for scroll areas) each frame.
    qreal value(const QWidget* widget,
                Channel channel,
                bool on,
                int durationIn,
                int durationOut = -1,
                quintptr subKey = 0);

    // A rectangle that glides to `target` (for example the selected tab's underline).
    QRectF rect(const QWidget* widget, const QRectF& target, int duration);

    void watchUnlockCard(QWidget* page, QWidget* card);
    void shakeUnlockCard(QWidget* card);
    void watchPasswordField(QLineEdit* field);
    void watchSettingsPages(QStackedWidget* stack);
    void fadeInMenu(QWidget* menu, const QColor& surface);
    void stopMenuFade(QWidget* menu);

    // Linear mix of two colors: t = 0 gives `from`, t = 1 gives `to`.
    QColor blend(const QColor& from, const QColor& to, qreal t);
} // namespace Qafl::Motion

#endif // QAFL_MOTION_H
