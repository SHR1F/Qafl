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

#ifndef QAFL_DETAILSHEET_H
#define QAFL_DETAILSHEET_H

class EntryView;
class QSplitter;

namespace Qafl::Layout
{
    // While the list and the open item share the page, the item stands on a sheet of its own and the list
    // on the window. The chosen row and the sheet are one shape: the row runs into the sheet's edge.
    // `splitter` holds the list with its head and the item page.
    void installDetailSheet(QSplitter* splitter, EntryView* view);
} // namespace Qafl::Layout

#endif // QAFL_DETAILSHEET_H
