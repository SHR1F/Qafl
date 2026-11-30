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

#ifndef QAFL_CARDS_H
#define QAFL_CARDS_H

#include <QByteArray>

#include <functional>

class EntryView;
class EntryModel;
class QIcon;
class QModelIndex;
class QVariant;
class QVBoxLayout;
class QWidget;

namespace Qafl::Cards
{
    void polishEntryList(EntryView* view, EntryModel* entries, std::function<void(bool)> finishRestore);
    bool isEntryListActive(const EntryView* view);
    QByteArray entryListState(const EntryView* view);
    bool setEntryListState(EntryView* view, const QByteArray& state);
    QIcon entryDragIcon(const QVariant& decoration);
    void addSortControl(EntryView* view, QVBoxLayout* layout, QWidget* before);
    bool hasDateSections(const EntryView* view);
    bool isSectionHeader(const QModelIndex& index);
    QModelIndex firstEntryIndex(const EntryView* view);
    QModelIndex sourceIndex(const QModelIndex& index);
    QModelIndex viewIndex(const EntryView* view, const QModelIndex& source);
    int entryCount(const EntryView* view);
} // namespace Qafl::Cards

#endif // QAFL_CARDS_H
