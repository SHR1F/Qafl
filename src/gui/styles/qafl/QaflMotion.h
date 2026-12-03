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

#include <functional>
#include <optional>

class QString;
class QWidget;

namespace Qafl::Motion
{
    namespace Duration
    {
        constexpr int Palette = 90;
        constexpr int Toast = 120;
        constexpr int UnlockError = 200;
    }

    bool enabled();
    void setEnabledOverride(std::optional<bool> enabled);

    void showPalette(QWidget* window);
    void showToast(QWidget* parent, const QString& message);
    QWidget* showActionToast(QWidget* owner,
                             const QString& message,
                             const QString& actionText,
                             std::function<void()> action);
    void shakeUnlockCard(QWidget* card);
} // namespace Qafl::Motion

#endif // QAFL_MOTION_H
