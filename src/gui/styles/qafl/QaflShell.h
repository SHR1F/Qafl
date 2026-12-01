/*
 * Copyright (C) 2026 Qafl contributors
 * SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef QAFL_SHELL_H
#define QAFL_SHELL_H

#include <QList>

class DatabaseTabWidget;
class MainWindow;
class QWidget;

namespace Qafl::Shell
{
    void install(MainWindow* window, DatabaseTabWidget* tabs);
    void insertSidebarInFocusOrder(QList<QWidget*>& sequence, QWidget* groupView);
}

#endif // QAFL_SHELL_H
