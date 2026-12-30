/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef QAFL_SHEET_H
#define QAFL_SHEET_H

#include <functional>

class QDialog;
class QPainterPath;
class QWidget;

// The look that every small window of Qafl shares: a round sheet with a soft shadow over the dimmed window it
// belongs to, and no title bar of the system. SmallWindow is built on it. Windows that come from KeePassXC get
// it from outside, so their own files stay as they are: a title inside the sheet, the same margins, the button
// that does it first and the way out last.
namespace Qafl::Sheet
{
    constexpr int Shadow = 26; // room around the sheet
    constexpr int Padding = 24; // from its edge to the words
    constexpr int Gap = 14; // between the title, the content and the buttons

    void paint(QWidget* window);
    // Dims the window that `window` belongs to. The dimming goes away with the returned widget.
    QWidget* dimHost(const QWidget* window);
    // In the middle of the window it belongs to, no higher than that one, and never past the screen.
    void place(QWidget* window, int height);

    // For a window that is not a SmallWindow. It has to happen before the window is shown for the first time.
    void dress(QWidget* window);
    bool isDressed(const QWidget* window);
    // The outline to fill for something that covers the sheet to its edges ("qaflFillsSheet"), in its own
    // coordinates. Everywhere else it is simply the rectangle of `part`.
    QPainterPath shapeInside(const QWidget* part);
    // Instead of Qt::WA_DeleteOnClose, for a window that can ask something or pick a file: a vault that locks
    // closes it, and what it had open, but it is only deleted when none of that is still on its way back to it.
    void deleteAfterUse(QDialog* window);
    // Dresses every dialog of the app from now on. `arrange` puts the content of a window in order, once,
    // before it is seen.
    void dressDialogs(std::function<void(QWidget*)> arrange);
} // namespace Qafl::Sheet

#endif // QAFL_SHEET_H
