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
#include <QObject>
#include <QPointer>
#include <QSize>

#include <memory>

#include <functional>

class EntryView;
class EntryModel;
class Entry;
class EntryPreviewWidget;
class QBoxLayout;
class QIcon;
class QLabel;
class QModelIndex;
class QProgressBar;
class QSplitter;
class QToolButton;
class QVariant;
class QWidget;

namespace Qafl
{
    class CodeLabel;
    class CopyWord;
    class FieldRow;
    class TimeBar;
} // namespace Qafl

namespace Qafl::NewItem
{
    struct TypeInfo;
}

namespace Qafl::Cards
{
    struct TotpControls
    {
        QBoxLayout* header;
        QBoxLayout* display;
        QLabel* code;
        QProgressBar* progress;
        QToolButton* eye;
        // The item page's own row. The code goes under the row's name, the next one beside it.
        FieldRow* row = nullptr;
        QBoxLayout* rowName = nullptr;
        QBoxLayout* rowValue = nullptr;
        QBoxLayout* rowEnd = nullptr;
        TimeBar* rowBar = nullptr;
    };

    class TotpPreview final : public QObject
    {
    public:
        TotpPreview(EntryPreviewWidget* preview, TotpControls controls, const bool& locked);
        ~TotpPreview() override;
        void setActive(bool active);
        void setEntry(const Entry* entry);

    protected:
        bool eventFilter(QObject* watched, QEvent* event) override;

    private:
        void sync();
        void updateCode();
        bool hidesCodes() const;

        EntryPreviewWidget* const m_preview;
        const TotpControls m_controls;
        const bool& m_locked;
        const std::unique_ptr<QWidget> m_parking;
        QWidget* const m_displayContainer;
        CodeLabel* const m_value;
        QLabel* const m_nextValue;
        CopyWord* const m_copy;
        QPointer<const Entry> m_entry;
        QSize m_progressMin;
        QSize m_progressMax;
        QSize m_eyeMin;
        QSize m_eyeMax;
        QSize m_eyeIconSize;
        const bool m_eyeAutoRaise;
        bool m_hadTotp = false;
        bool m_active = false;
    };

    void polishEntryList(EntryView* view, EntryModel* entries, std::function<void(bool)> finishRestore);
    bool isEntryListActive(const EntryView* view);
    QByteArray entryListState(const EntryView* view);
    bool setEntryListState(EntryView* view, const QByteArray& state);
    QIcon entryDragIcon(const QVariant& decoration);
    QString letterGroupKey(const QString& title);
    // Puts the list's name, sorting and selecting above the list, inside `splitter`.
    void addHead(EntryView* view, QSplitter* splitter);
    // While the open item shares the page, the list stands on the window and its chosen row runs into
    // the item's sheet (Layout's detail sheet).
    void setSplit(EntryView* view, bool split);
    // That row's visible part in the viewport, empty while none or more than one is chosen.
    QRect joinedRow(const EntryView* view);
    // Choosing several items: a check box on each row, and a click adds or removes it.
    bool isSelecting(const EntryView* view);
    void setSelecting(EntryView* view, bool selecting);
    bool hasDateSections(const EntryView* view);
    bool isSectionHeader(const QModelIndex& index);
    QModelIndex firstEntryIndex(const EntryView* view);
    QModelIndex sourceIndex(const QModelIndex& index);
    QModelIndex viewIndex(const EntryView* view, const QModelIndex& source);
    int entryCount(const EntryView* view);
    void resetTypeFilter(EntryView* view);
    const NewItem::TypeInfo* activeTypeFilter(const EntryView* view);
    // What to say when the filters leave nothing to show; empty while there are none.
    QString emptyFilterText(const EntryView* view);
} // namespace Qafl::Cards

#endif // QAFL_CARDS_H
