/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-3.0-or-later
 */

#ifndef QAFL_TRAY_H
#define QAFL_TRAY_H

class MainWindow;
class QMenu;

// The menu of the icon next to the clock: the four things worth doing without the window, and Quit.
namespace Qafl::Tray
{
    QMenu* makeMenu(MainWindow* window);
} // namespace Qafl::Tray

#endif // QAFL_TRAY_H
