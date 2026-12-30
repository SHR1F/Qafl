/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef QAFL_WINDOWS_H
#define QAFL_WINDOWS_H

class QDialogButtonBox;

// The small windows and questions of KeePassXC, in Qafl's one shape (styles/qafl/QaflSheet). Their files stay
// as they are: what is inside a window is put in order from here, just before it is seen.
namespace Qafl::Windows
{
    void install();
    // The button that does it first, the others after it, and the way out last and only in words.
    void arrangeButtons(QDialogButtonBox* box);
} // namespace Qafl::Windows

#endif // QAFL_WINDOWS_H
