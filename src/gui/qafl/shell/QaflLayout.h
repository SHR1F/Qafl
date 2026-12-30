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

#include <QPointer>
#include <QWidget>

class ElidedLabel;
class DatabaseWidget;
class Entry;
class EntryAttributes;
class EntryPreviewWidget;
class EntrySearcher;
class Group;
class QAbstractItemView;
class QHBoxLayout;
class QIcon;
class QLabel;
class QListView;
class QModelIndex;
class QPoint;
class QRect;
class QSplitter;
class QTreeView;
class QVBoxLayout;

namespace Ui
{
    class ElidedLabel;
class EntryPreviewWidget;
class Group;
}

namespace Qafl::NewItem
{
    struct TypeInfo;
}

namespace Qafl::Layout
{
    // Building a page around a list already in use hides the list for a moment, and Qt hands the keyboard to whatever
    // comes next. This gives it back.
    class KeepFocus final
    {
    public:
        KeepFocus();
        ~KeepFocus();
        Q_DISABLE_COPY_MOVE(KeepFocus)

    private:
        QPointer<QWidget> m_focused;
    };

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
    void insertSortInFocusOrder(QList<QWidget*>& sequence, QWidget* entryView);
    bool moveFocus(const QList<QWidget*>& sequence, bool next);
    bool isEntrySectionHeader(const QAbstractItemView* view, const QPoint& pos);
    void restoreRecycledEntry(DatabaseWidget* database, Entry* entry);
    bool isFavoriteTag(QStringView tag);
    bool isFavorite(const Entry* entry);
    void preserveFavoriteTag(const Entry* entry, QStringList& tags);
    const QString& favoritesQuery();
    bool isFavoritesQuery(const QString& query);
    bool isSidebarQuery(const QString& query);
    QString typeQuery(const char* typeId);
    const NewItem::TypeInfo* typeFromQuery(const QString& query);
    void prependFavoritesSearch(QList<QPair<QString, QString>>& searches);
    QIcon sidebarSearchIcon(bool firstRow, const QString& query);
    QList<Entry*> searchEntries(EntrySearcher* searcher, const QString& query, Group* searchGroup, Group* root);
    QString emptySearchText(const QString& query, const QString& defaultText);
    QStringList visibleCustomAttributes(const EntryAttributes* attributes);
    void hideTypeAttribute(QListView* view);
    QModelIndex firstVisibleAttribute(const QListView* view);

    void polishEntryPreview(EntryPreviewWidget* preview,
                            Ui::EntryPreviewWidget* ui,
                            const QPointer<Entry>& entry,
                            const QPointer<Group>& group,
                            const bool& locked);
    QRect previewTagRect(const QWidget* tags, const QRect& bounds, const QRect& logical);
    QStringList previewTags(const Entry* entry);
    void refreshEntryDetails(EntryPreviewWidget* preview, Ui::EntryPreviewWidget* ui, const Entry* entry);
    QWidget* entryEditorHost(DatabaseWidget* database, Entry* entry, bool create = false);
    void showEntryEditor(DatabaseWidget* database, QWidget* editor);
    void clearEntryPreviewSecrets(EntryPreviewWidget* preview, Ui::EntryPreviewWidget* ui);
    // True when the item pane should close instead of showing a folder's KeePassXC details
    // (no item chosen and no multi-item selection). Folder details are a classic-theme view.
    bool hideFolderPreview(const EntryPreviewWidget* preview);
    // With nothing chosen the item page shows Today.
    // Returns false when the pane should hide instead (classic layout, rows view).
    bool showEmptyPreview(EntryPreviewWidget* preview, Ui::EntryPreviewWidget* ui);
    void setEntryPreviewIcon(QLabel* label, const Entry* entry);
    void setEntryPreviewTitle(EntryPreviewWidget* preview,
                              ElidedLabel* label,
                              const QString& title,
                              const QString& fullTitle,
                              const Group* group);
} // namespace Qafl::Layout

#endif // QAFL_LAYOUT_H
