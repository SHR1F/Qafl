/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#ifndef QAFL_TEXT_FIELDS_H
#define QAFL_TEXT_FIELDS_H

#include <QLineEdit>
#include <QSignalBlocker>

namespace Qafl::Test
{
    // A password, a website or a file's place: it reads left to right in every language, and stands at the side its
    // label starts from.
    inline bool readsLtrFromItsLabel(QLineEdit* edit)
    {
        if (!edit) {
            return false;
        }
        const QSignalBlocker blocker(edit);
        const auto text = edit->text();
        const auto cursor = edit->cursorPosition();
        const auto x = [edit](int position) {
            edit->setCursorPosition(position);
            return edit->inputMethodQuery(Qt::ImCursorRectangle).toRect().x();
        };
        edit->setText(QStringLiteral("ab/"));
        const bool ltr = x(0) < x(2) && x(2) < x(3);
        edit->setText(text);
        edit->setCursorPosition(cursor);
        const auto side = edit->isRightToLeft() ? Qt::AlignRight : Qt::AlignLeft;
        return ltr && (edit->alignment() & Qt::AlignAbsolute)
               && (edit->alignment() & Qt::AlignHorizontal_Mask & ~Qt::AlignAbsolute) == side;
    }
} // namespace Qafl::Test

#endif // QAFL_TEXT_FIELDS_H
