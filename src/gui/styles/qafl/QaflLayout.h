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

#ifndef QAFL_LAYOUT_H
#define QAFL_LAYOUT_H

#include "core/Config.h"

class ElidedLabel;
class Entry;
class EntryPreviewWidget;
class Group;
class QAbstractItemView;
class QHBoxLayout;
class QLabel;
class QRect;
class QSplitter;
class QTreeView;
class QVBoxLayout;
class QWidget;
template<typename T> class QPointer;

namespace Ui
{
    class ElidedLabel;
class EntryPreviewWidget;
class Group;
}

namespace Qafl::Layout
{
    void polishDatabaseWidget(QSplitter* mainSplitter,
                              QSplitter* groupSplitter,
                              QSplitter* previewSplitter,
                              QTreeView* groupView,
                              QAbstractItemView* tagView,
                              QLabel* tagsTitle,
                              QAbstractItemView* entryView,
                              QVBoxLayout* mainLayout,
                              QHBoxLayout* splitterLayout,
                              QWidget* message);

    QList<int> previewSplitterSizes(const QSplitter* splitter);
    void updateSplitterSizes(QHash<Config::ConfigKey, QList<int>>& saved, QHash<Config::ConfigKey, QList<int>> sizes);
    void prepareSplitterSizes(Config::ConfigKey key,
                              QList<int>& sizes,
                              const QSplitter* mainSplitter,
                              QSplitter* previewSplitter);
    void restoreGroupSplitterSizes(QSplitter* splitter, const QList<int>& sizes);
    void insertTagsHeaderInFocusOrder(QList<QWidget*>& sequence, QWidget* tagView);

    void polishEntryPreview(EntryPreviewWidget* preview,
                            Ui::EntryPreviewWidget* ui,
                            const QPointer<Entry>& entry,
                            const QPointer<Group>& group,
                            const bool& locked);
    QRect previewTagRect(const QWidget* tags, const QRect& bounds, const QRect& logical);
    void setEntryPreviewIcon(QLabel* label, const Entry* entry);
    void setEntryPreviewTitle(EntryPreviewWidget* preview,
                              ElidedLabel* label,
                              const QString& title,
                              const QString& fullTitle,
                              const Group* group);
} // namespace Qafl::Layout

#endif // QAFL_LAYOUT_H
