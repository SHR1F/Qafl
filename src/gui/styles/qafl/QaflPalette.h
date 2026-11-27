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

#ifndef QAFL_PALETTE_H
#define QAFL_PALETTE_H

#include "QaflTokens.h"

#include <QPalette>
#include <QString>

class QWidget;
class StateColorPalette;

namespace Qafl
{
    // Token set for the current theme (dark accent A, or B when QAFL_DARK_ACCENT=B).
    Tokens tokens(bool dark);

    // Fill every QPalette role from the tokens. Called by LightStyle/DarkStyle::standardPalette.
    void fillPalette(QPalette& palette, bool dark);

    // Qafl stylesheet (qafl.qss with tokens substituted), appended after the upstream theme qss.
    QString styleSheet(bool dark);

    // Replaces the upstream per-window palette tweak. Returns true if the widget was handled.
    bool polishWindow(QWidget* widget, bool dark);

    // Status / password-health colors used by StateColorPalette.
    void fillStateColors(StateColorPalette& palette, bool dark);
} // namespace Qafl

#endif // QAFL_PALETTE_H
