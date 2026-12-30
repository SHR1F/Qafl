/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef QAFL_WINDOWS_P_H
#define QAFL_WINDOWS_P_H

#include "QaflWindowForm.h"

#include <QHash>

class QDialogButtonBox;
class QMessageBox;

namespace Qafl::Windows
{
    using Arrange = void (*)(QWidget* window);

    // Gives the buttons of a known question words of their own, and marks the one it is about.
    void sayAnswers(QMessageBox* question, const QDialogButtonBox* box);
    // The one a question is about, where that is not the first of its answers, and a way out by another name.
    constexpr auto MainAnswer = "qaflMainAnswer";
    constexpr auto WayOut = "qaflWayOut";

    // By the class of the window.
    void addItemWindows(QHash<QString, Arrange>& windows);
    void addBrowserWindows(QHash<QString, Arrange>& windows);
} // namespace Qafl::Windows

#endif // QAFL_WINDOWS_P_H
