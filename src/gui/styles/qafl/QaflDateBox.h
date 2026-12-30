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

#ifndef QAFL_DATEBOX_H
#define QAFL_DATEBOX_H

class QDateTimeEdit;

namespace Qafl
{
    // A date and time written the way every date in Qafl is, one left-to-right run also inside Arabic, with
    // a calendar that wears Qafl's colours and speaks its language.
    void dressDateBox(QDateTimeEdit* box);
} // namespace Qafl

#endif // QAFL_DATEBOX_H
