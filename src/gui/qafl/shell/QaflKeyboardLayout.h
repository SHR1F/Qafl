/*
 *  Copyright (C) 2026 Qafl contributors
 *
 *  This program is free software: you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License as published by
 *  the Free Software Foundation, either version 2 or (at your option)
 *  version 3 of the License.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#ifndef QAFL_KEYBOARDLAYOUT_H
#define QAFL_KEYBOARDLAYOUT_H

#include <QStringList>

namespace Qafl
{
    // The same keys, typed with the keyboard on the other language: "g,lk" is "لومن", and "معةثى" is "lumen".
    // Empty when nothing would change. Arabic has one key that writes the two letters of another two keys
    // (B writes لا, and so do G then H), so there can be two readings, the likelier first.
    QStringList otherLayout(const QString& typed);
} // namespace Qafl

#endif // QAFL_KEYBOARDLAYOUT_H
