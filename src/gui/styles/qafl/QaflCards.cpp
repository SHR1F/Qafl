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

#include "QaflCards.h"

#include "QaflType.h"

#include "QaflIcons.h"
#include "QaflLayout.h"
#include "QaflPalette.h"
#include "QaflSettings.h"
#include "core/Clock.h"
#include "core/Config.h"
#include "gui/EntryPreviewWidget.h"
#include "gui/Icons.h"
#include "gui/SortFilterHideProxyModel.h"
#include "gui/entry/EntryView.h"

#include <QActionGroup>
#include <QBoxLayout>
#include <QEvent>
#include <QHeaderView>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QProgressBar>
#include <QSignalBlocker>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QToolButton>

#include <algorithm>
#include <optional>
#include <utility>

namespace Qafl::Cards
{
    namespace
    {
        constexpr int RowHeight = 48;
        constexpr int SectionHeight = 28;
        constexpr int Padding = 16;
        constexpr int IconSize = IconTheme::CardTileSize;
        constexpr int TextGap = 12;
        constexpr int IndicatorSize = 16;
        constexpr int IndicatorGap = 8;
        constexpr auto ControllerProperty = "qaflCardListController";
        constexpr int SectionRole = Qt::UserRole + 2;
        using Settings::CardSort;

        QLocale dateLocale()
        {
            auto locale = Settings::uiLocale();
            locale.setNumberOptions(locale.numberOptions() | QLocale::OmitGroupSeparator);
            return locale;
        }

        QString dateLabel(const QDate& date, const QDate& today, const QLocale& locale)
        {
            if (date >= today) {
                return EntryView::tr("Today");
            }
            if (date == today.addDays(-1)) {
                return EntryView::tr("Yesterday");
            }
            const int daysSinceWeekStart = (today.dayOfWeek() - int(locale.firstDayOfWeek()) + 7) % 7;
            if (date >= today.addDays(-daysSinceWeekStart)) {
                return EntryView::tr("This week");
            }
            if (date.year() == today.year()) {
                if (date.month() == today.month()) {
                    return EntryView::tr("This month");
                }
                return locale.standaloneMonthName(date.month(), QLocale::LongFormat);
            }
            return locale.toString(date.year());
        }

        struct EntrySelection
        {
            explicit EntrySelection(EntryView* view)
                : current(sourceIndex(view->currentIndex()))
            {
                for (const auto& row : view->selectionModel()->selectedRows()) {
                    rows.append(QPersistentModelIndex(sourceIndex(row)));
                }
            }

            void restore(EntryView* view) const
            {
                QItemSelection selection;
                for (const auto& source : rows) {
                    const auto index = viewIndex(view, source);
                    if (index.isValid()) {
                        selection.select(index, index);
                    }
                }
                const auto selectionModel = view->selectionModel();
                selectionModel->setCurrentIndex(viewIndex(view, current), QItemSelectionModel::NoUpdate);
                selectionModel->select(selection, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
                if (selection.isEmpty() && !rows.isEmpty()) {
                    emit view->entrySelectionChanged(nullptr);
                }
            }

            QPersistentModelIndex current;
            QList<QPersistentModelIndex> rows;
        };

        class DateSections : public QAbstractProxyModel
        {
        public:
            DateSections(EntryView* view, EntryModel* entries)
                : QAbstractProxyModel(view)
                , m_view(view)
            {
                setSourceModel(entries);
                const auto beforeRows = [this] {
                    if (active()) {
                        m_selection.emplace(m_view);
                        beginResetModel();
                    }
                };
                const auto afterRows = [this] {
                    if (active()) {
                        rebuild();
                        endResetModel();
                        m_selection->restore(m_view);
                        m_selection.reset();
                    }
                };
                connect(entries, &QAbstractItemModel::rowsAboutToBeInserted, this, beforeRows);
                connect(entries, &QAbstractItemModel::rowsAboutToBeRemoved, this, beforeRows);
                connect(entries, &QAbstractItemModel::rowsAboutToBeMoved, this, beforeRows);
                connect(entries, &QAbstractItemModel::rowsInserted, this, afterRows);
                connect(entries, &QAbstractItemModel::rowsRemoved, this, afterRows);
                connect(entries, &QAbstractItemModel::rowsMoved, this, afterRows);
                connect(entries, &QAbstractItemModel::modelAboutToBeReset, this, [this] {
                    if (active()) {
                        beginResetModel();
                    }
                });
                connect(entries, &QAbstractItemModel::modelReset, this, [this] {
                    if (active()) {
                        rebuild();
                        endResetModel();
                    }
                });
                connect(entries, &QAbstractItemModel::dataChanged, this, &DateSections::sourceDataChanged);

                m_calendarTimer.setInterval(60000);
                connect(&m_calendarTimer, &QTimer::timeout, this, [this] {
                    if (active() && m_today != Clock::currentDateTime().date()) {
                        resetDates();
                    }
                });
            }

            void setDateColumn(int column)
            {
                m_dateColumn = column;
                if (active()) {
                    resetDates();
                } else {
                    // This model is about to become the view's model.
                    beginResetModel();
                    rebuild();
                    endResetModel();
                }
                m_calendarTimer.start();
            }

            void park()
            {
                m_calendarTimer.stop();
                beginResetModel();
                m_rows.clear();
                m_rowForSource.clear();
                m_times.clear();
                endResetModel();
            }

            bool active() const
            {
                return m_view->model() == this;
            }

            QModelIndex index(int row, int column, const QModelIndex& parent = {}) const override
            {
                return hasIndex(row, column, parent) ? createIndex(row, column) : QModelIndex();
            }

            QModelIndex parent(const QModelIndex&) const override
            {
                return {};
            }

            int rowCount(const QModelIndex& parent = {}) const override
            {
                return parent.isValid() ? 0 : m_rows.size();
            }

            int columnCount(const QModelIndex& parent = {}) const override
            {
                return parent.isValid() ? 0 : sourceModel()->columnCount();
            }

            bool hasChildren(const QModelIndex& parent = {}) const override
            {
                return !parent.isValid() && !m_rows.isEmpty();
            }

            QModelIndex mapToSource(const QModelIndex& index) const override
            {
                if (!index.isValid() || index.model() != this || index.row() >= m_rows.size()) {
                    return {};
                }
                return sourceModel()->index(m_rows.at(index.row()).sourceRow, index.column());
            }

            QModelIndex mapFromSource(const QModelIndex& index) const override
            {
                if (!index.isValid() || index.model() != sourceModel() || index.row() >= m_rowForSource.size()) {
                    return {};
                }
                return this->index(m_rowForSource.at(index.row()), index.column());
            }

            QVariant data(const QModelIndex& index, int role) const override
            {
                if (!index.isValid() || index.model() != this || index.row() >= m_rows.size()) {
                    return {};
                }
                const auto& row = m_rows.at(index.row());
                if (role == SectionRole) {
                    return row.sourceRow < 0;
                }
                if (row.sourceRow >= 0) {
                    return sourceModel()->index(row.sourceRow, index.column()).data(role);
                }
                if (index.column() == EntryModel::Title && (role == Qt::DisplayRole || role == Qt::AccessibleTextRole)) {
                    return row.label;
                }
                return {};
            }

            Qt::ItemFlags flags(const QModelIndex& index) const override
            {
                const auto source = mapToSource(index);
                return source.isValid() ? source.flags() : Qt::NoItemFlags;
            }

        private:
            struct Row
            {
                int sourceRow;
                QString label;
            };

            void resetDates()
            {
                const EntrySelection selection(m_view);
                beginResetModel();
                rebuild();
                endResetModel();
                selection.restore(m_view);
            }

            QDateTime timestamp(int row) const
            {
                return sourceModel()->index(row, m_dateColumn).data(Qt::UserRole).toDateTime();
            }

            void rebuild()
            {
                m_today = Clock::currentDateTime().date();
                const auto locale = dateLocale();
                const int count = sourceModel()->rowCount();
                QList<int> ordered;
                ordered.reserve(count);
                m_times.resize(count);
                m_rowForSource.resize(count);
                for (int row = 0; row < count; ++row) {
                    m_times[row] = timestamp(row);
                    ordered.append(row);
                }
                std::stable_sort(ordered.begin(), ordered.end(), [this](int left, int right) {
                    return m_times.at(left) > m_times.at(right);
                });

                m_rows.clear();
                m_rows.reserve(count + 16);
                QDate previousDate;
                QString previousLabel;
                for (const int row : std::as_const(ordered)) {
                    const auto date = m_times.at(row).toLocalTime().date();
                    if (date != previousDate || m_rows.isEmpty()) {
                        const auto label = date.isValid() ? dateLabel(date, m_today, locale) : EntryView::tr("Unknown date");
                        if (label != previousLabel) {
                            m_rows.append({-1, label});
                            previousLabel = label;
                        }
                        previousDate = date;
                    }
                    m_rowForSource[row] = m_rows.size();
                    m_rows.append(Row{row, {}});
                }
            }

            void sourceDataChanged(const QModelIndex& first, const QModelIndex& last, const QList<int>& roles)
            {
                if (!active() || !first.isValid() || !last.isValid()) {
                    return;
                }
                if (first.column() <= m_dateColumn && last.column() >= m_dateColumn) {
                    for (int row = first.row(); row <= last.row(); ++row) {
                        if (m_times.at(row) != timestamp(row)) {
                            resetDates();
                            return;
                        }
                    }
                }
                for (int row = first.row(); row <= last.row(); ++row) {
                    const int visibleRow = m_rowForSource.at(row);
                    emit dataChanged(index(visibleRow, first.column()), index(visibleRow, last.column()), roles);
                }
            }

            EntryView* const m_view;
            QList<Row> m_rows;
            QList<int> m_rowForSource;
            QList<QDateTime> m_times;
            std::optional<EntrySelection> m_selection;
            QDate m_today;
            QTimer m_calendarTimer;
            int m_dateColumn = EntryModel::Modified;
        };

        class CardDelegate : public QStyledItemDelegate
        {
        public:
            explicit CardDelegate(EntryView* view)
                : QStyledItemDelegate(view)
                , m_view(view)
            {
            }

            QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex& index) const override
            {
                return {0, isSectionHeader(index) ? SectionHeight : RowHeight};
            }

            void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
            {
                auto item = option;
                // Use just the roles needed by the card; its icon is rendered at the card's own size.
                item.index = index;
                item.backgroundBrush = index.data(Qt::BackgroundRole).value<QBrush>();
                item.text = index.data(Qt::DisplayRole).toString();
                const auto& rect = item.rect;
                const auto tokens = current();
                const auto visual = [&item, &rect](const QRect& logical) {
                    return QStyle::visualRect(item.direction, rect, logical);
                };

                painter->save();
                painter->setClipRect(rect, Qt::IntersectClip);
                if (isSectionHeader(index)) {
                    painter->setFont(Type::subtitle());
                    painter->setPen(QColor(tokens.textSecondary));
                    painter->drawText(rect.adjusted(Padding, 0, -Padding, 0),
                                      QStyle::visualAlignment(item.direction, Qt::AlignLeading | Qt::AlignVCenter),
                                      item.text);
                    painter->restore();
                    return;
                }
                m_view->style()->drawPrimitive(QStyle::PE_PanelItemViewItem, &item, painter, m_view);

                const auto entry = m_view->entryFromIndex(index);
                const auto titleIcon = IconTheme::entryIconPixmap(entry, ::IconSize::Default, m_view, IconSize);
                if (!titleIcon.isNull()) {
                    painter->setRenderHint(QPainter::SmoothPixmapTransform);
                    painter->drawPixmap(visual(QRect(rect.left() + Padding,
                                                     rect.top() + (rect.height() - IconSize) / 2,
                                                     IconSize,
                                                     IconSize)),
                                        titleIcon);
                }

                int trailing = rect.right() + 1 - Padding;
                for (const auto column : {EntryModel::Totp, EntryModel::Paperclip}) {
                    const auto icon = index.siblingAtColumn(column).data(Qt::DecorationRole).value<QIcon>();
                    if (!icon.isNull()) {
                        trailing -= IndicatorSize;
                        icon.paint(painter,
                                   visual(QRect(trailing,
                                                rect.top() + (rect.height() - IndicatorSize) / 2,
                                                IndicatorSize,
                                                IndicatorSize)));
                        trailing -= IndicatorGap;
                    }
                }

                // Both strings come from the proxy, including the existing username masking.
                auto subtitle = index.siblingAtColumn(EntryModel::Username).data(Qt::DisplayRole).toString();
                if (m_view->inSearchMode()) {
                    const auto group = index.siblingAtColumn(EntryModel::ParentGroup).data(Qt::DisplayRole).toString();
                    if (subtitle.isEmpty()) {
                        subtitle = group;
                    } else if (!group.isEmpty()) {
                        subtitle += QStringLiteral(" · ") + group;
                    }
                }

                auto titleFont = Type::bodyStrong();
                titleFont.setStrikeOut(index.data(Qt::FontRole).value<QFont>().strikeOut());
                const auto subtitleFont = Type::caption();
                const QFontMetrics titleMetrics(titleFont);
                const QFontMetrics subtitleMetrics(subtitleFont);
                const int leading = rect.left() + Padding + IconSize + TextGap;
                const int width = qMax(0, trailing - leading);
                const int subtitleHeight = subtitle.isEmpty() ? 0 : subtitleMetrics.height();
                const int top = rect.y() + (rect.height() - titleMetrics.height() - subtitleHeight) / 2;
                const auto alignment = QStyle::visualAlignment(item.direction, Qt::AlignLeading | Qt::AlignVCenter);
                const auto foreground = index.data(Qt::ForegroundRole).value<QColor>();
                painter->setFont(titleFont);
                painter->setPen(foreground.isValid() ? foreground : QColor(tokens.textPrimary));
                constexpr int StarSize = 12;
                constexpr int StarGap = 6;
                const bool favorite = Layout::isFavorite(entry) && width >= StarSize + StarGap;
                const int titleWidth = favorite ? width - StarSize - StarGap : width;
                const auto title = titleMetrics.elidedText(item.text, Qt::ElideRight, titleWidth);
                painter->drawText(visual(QRect(leading, top, titleWidth, titleMetrics.height())),
                                  alignment | Qt::TextSingleLine,
                                  title);
                if (favorite) {
                    const int starLeading = leading + titleMetrics.horizontalAdvance(title) + StarGap;
                    IconTheme::favoriteStar(true).paint(painter,
                                                       visual(QRect(starLeading,
                                                                    top + (titleMetrics.height() - StarSize) / 2,
                                                                    StarSize,
                                                                    StarSize)));
                }
                if (!subtitle.isEmpty()) {
                    painter->setFont(subtitleFont);
                    painter->setPen(QColor(item.state.testFlag(QStyle::State_Selected) ? tokens.textSelectedSecondary
                                                                                      : tokens.textSecondary));
                    painter->drawText(visual(QRect(leading, top + titleMetrics.height(), width, subtitleHeight)),
                                      alignment | Qt::TextSingleLine,
                                      subtitleMetrics.elidedText(subtitle, Qt::ElideRight, width));
                }

                if (item.state & QStyle::State_HasFocus) {
                    QStyleOptionFocusRect focus;
                    focus.initFrom(m_view);
                    focus.rect = rect;
                    focus.state = item.state | QStyle::State_Item;
                    m_view->style()->drawPrimitive(QStyle::PE_FrameFocusRect, &focus, painter, m_view);
                }
                painter->restore();
            }

        private:
            EntryView* const m_view;
        };

        class CardList : public QObject
        {
        public:
            CardList(EntryView* view, EntryModel* entries, std::function<void(bool)> finishRestore)
                : QObject(view)
                , m_view(view)
                , m_delegate(new CardDelegate(view))
                , m_columns(qobject_cast<SortFilterHideProxyModel*>(view->model()))
                , m_dates(new DateSections(view, entries))
                , m_finishRestore(std::move(finishRestore))
            {
                connect(&Settings::changes(), &Settings::Changes::listStyleChanged, this, &CardList::apply);
                connect(&Settings::changes(), &Settings::Changes::cardSortChanged, this, &CardList::applySort);
            }

            bool active() const
            {
                return m_active;
            }

            bool datesActive() const
            {
                return m_dates->active();
            }

            void addSortControl(QVBoxLayout* layout, QWidget* before)
            {
                m_sortBar = new QWidget(layout->parentWidget());
                auto row = new QHBoxLayout(m_sortBar);
                row->setContentsMargins(8, 2, 8, 0);
                auto button = new QToolButton(m_sortBar);
                button->setObjectName(QStringLiteral("qaflCardSort"));
                button->setAutoRaise(true);
                button->setMinimumHeight(24);
                button->setFocusPolicy(Qt::StrongFocus);
                // The button shows the current sort with a small inline chevron ("Title (A–Z) ▾").
                // The menu is opened by hand so Qt's own menu indicator (drawn under the text) never appears.
                auto menu = new QMenu(button);
                auto actions = new QActionGroup(menu);
                const auto addChoice = [menu, actions](const QString& text, CardSort sort) {
                    auto action = menu->addAction(text);
                    action->setCheckable(true);
                    action->setData(int(sort));
                    actions->addAction(action);
                };
                addChoice(EntryView::tr("Title (A–Z)"),
                          CardSort::Title);
                addChoice(EntryView::tr("Last modified"),
                          CardSort::Modified);
                addChoice(EntryView::tr("Date created"),
                          CardSort::Created);
                const auto updateButton = [button, actions] {
                    const int sort = int(Settings::cardSort());
                    for (auto action : actions->actions()) {
                        action->setChecked(action->data().toInt() == sort);
                        if (action->isChecked()) {
                            button->setText(action->text() + QStringLiteral(" ▾"));
                            button->setAccessibleName(EntryView::tr("Sort") + QStringLiteral(": ") + action->text());
                        }
                    }
                };
                updateButton();
                connect(actions, &QActionGroup::triggered, this, [](QAction* action) {
                    Settings::setCardSort(CardSort(action->data().toInt()));
                });
                connect(&Settings::changes(), &Settings::Changes::cardSortChanged, button, updateButton);
                connect(button, &QToolButton::clicked, button, [button, menu, updateButton] {
                    updateButton();
                    auto anchor = button->rect().bottomLeft();
                    if (button->isRightToLeft()) {
                        anchor = button->rect().bottomRight() - QPoint(menu->sizeHint().width(), 0);
                    }
                    menu->popup(button->mapToGlobal(anchor));
                });
                row->addWidget(button);
                row->addStretch();
                layout->insertWidget(layout->indexOf(before), m_sortBar);
                m_sortBar->setVisible(m_active);
            }

            QByteArray columnState() const
            {
                const auto& saved = m_view->inSearchMode() ? m_searchState : m_listState;
                return saved.isEmpty() && m_view->inSearchMode() == m_initialSearch ? m_defaultState : saved;
            }

            void setColumnState(const QByteArray& state)
            {
                (m_view->inSearchMode() ? m_searchState : m_listState) = state;
            }

            void apply()
            {
                const bool cards = isActive() && Settings::listStyle() == Settings::ListStyle::Cards;
                if (cards == m_active) {
                    return;
                }

                const QSignalBlocker blockView(m_view);
                auto header = m_view->header();
                if (m_sortBar) {
                    m_sortBar->setVisible(cards);
                }
                if (cards) {
                    m_defaultState = header->saveState();
                    m_initialSearch = m_view->inSearchMode();
                    m_listState.clear();
                    m_searchState.clear();
                    m_active = true;
                    m_originalDelegate = m_view->itemDelegateForColumn(EntryModel::Title);
                    m_view->setItemDelegateForColumn(EntryModel::Title, m_delegate);
                    m_view->setAlternatingRowColors(false);
                    m_view->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
                    m_view->setTreePosition(EntryModel::Title);
                    applySort();
                } else {
                    const auto state = columnState();
                    const EntrySelection selection(m_view);
                    // Keep the card-mode guard during restore so sort changes won't resize the saved columns.
                    if (datesActive()) {
                        switchModel(m_columns);
                        m_dates->park();
                    }
                    header->setSortIndicator(-1, Qt::AscendingOrder);
                    header->restoreState(state.isEmpty() ? m_defaultState : state);
                    m_columns->sort(header->sortIndicatorSection(), header->sortIndicatorOrder());
                    if (state.isEmpty()) {
                        header->setSectionHidden(EntryModel::ParentGroup, !m_view->inSearchMode());
                    }
                    m_active = false;
                    m_view->setItemDelegateForColumn(EntryModel::Title, m_originalDelegate);
                    m_view->setAlternatingRowColors(true);
                    m_view->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
                    m_view->setTreePosition(-1);
                    m_view->setUniformRowHeights(true);
                    header->show();
                    selection.restore(m_view);
                    // Column fitting can dispatch a pending search refresh. Restore its current entry first.
                    m_finishRestore(!(m_view->inSearchMode() ? m_searchState : m_listState).isEmpty());
                }
                m_view->doItemsLayout();
            }

        private:
            void applySort()
            {
                if (!m_active || !isActive()) {
                    return;
                }
                const auto sort = Settings::cardSort();
                const EntrySelection selection(m_view);
                if (sort == CardSort::Title) {
                    if (datesActive()) {
                        switchModel(m_columns);
                        m_dates->park();
                    }
                    m_columns->sort(EntryModel::Title, Qt::AscendingOrder);
                } else {
                    m_dates->setDateColumn(sort == CardSort::Created ? EntryModel::Created : EntryModel::Modified);
                    if (!datesActive()) {
                        switchModel(m_dates);
                        m_columns->sort(-1);
                    }
                }
                auto header = m_view->header();
                header->hide();
                for (int column = 0; column < header->count(); ++column) {
                    header->setSectionHidden(column, column != EntryModel::Title);
                }
                header->setSectionResizeMode(EntryModel::Title, QHeaderView::Stretch);
                m_view->setUniformRowHeights(!datesActive());
                selection.restore(m_view);
                if (const auto index = m_view->currentIndex(); index.isValid()) {
                    m_view->selectionModel()->setCurrentIndex(index.siblingAtColumn(EntryModel::Title),
                                                              QItemSelectionModel::NoUpdate);
                }
                m_view->doItemsLayout();
            }

            void switchModel(QAbstractProxyModel* model)
            {
                auto previous = m_view->selectionModel();
                m_view->QTreeView::setModel(model);
                previous->deleteLater();
                connect(m_view->selectionModel(), &QItemSelectionModel::selectionChanged, m_view, [view = m_view] {
                    emit view->entrySelectionChanged(view->currentEntry());
                });
            }

            EntryView* const m_view;
            CardDelegate* const m_delegate;
            SortFilterHideProxyModel* const m_columns;
            DateSections* const m_dates;
            const std::function<void(bool)> m_finishRestore;
            QWidget* m_sortBar = nullptr;
            QAbstractItemDelegate* m_originalDelegate = nullptr;
            QByteArray m_defaultState;
            QByteArray m_listState;
            QByteArray m_searchState;
            bool m_active = false;
            bool m_initialSearch = false;
        };

        CardList* controller(const EntryView* view)
        {
            return static_cast<CardList*>(view->property(ControllerProperty).value<QObject*>());
        }
    } // namespace

    TotpPreview::TotpPreview(EntryPreviewWidget* preview, TotpControls controls, const bool& locked)
        : QObject(preview)
        , m_preview(preview)
        , m_controls(controls)
        , m_locked(locked)
        , m_parking(std::make_unique<QWidget>())
        , m_value(new QLabel(controls.header->parentWidget()))
        , m_copy(new QToolButton(controls.header->parentWidget()))
        , m_progressMin(controls.progress->minimumSize())
        , m_progressMax(controls.progress->maximumSize())
        , m_eyeAutoRaise(controls.eye->autoRaise())
    {
        m_parking->setAttribute(Qt::WA_DontShowOnScreen);
        m_value->setObjectName(QStringLiteral("qaflTotpValue"));
        m_value->setTextFormat(Qt::PlainText);
        m_value->setLayoutDirection(Qt::LeftToRight);
        Type::applyMono(m_value);
        m_copy->setObjectName(QStringLiteral("qaflCopyTotp"));
        m_copy->setAutoRaise(true);
        m_copy->setFixedSize(24, 24);
        m_copy->setIconSize({16, 16});

        auto header = controls.header;
        header->insertWidget(header->indexOf(controls.display->parentWidget()), m_value);
        header->insertWidget(header->indexOf(controls.eye) + 1, m_copy);
        m_value->hide();
        m_copy->hide();
        m_value->installEventFilter(this);
        controls.progress->installEventFilter(this);
        preview->installEventFilter(this);
        connect(controls.eye, &QToolButton::toggled, this, [this] { sync(); });
        connect(controls.progress, &QProgressBar::valueChanged, this, [this] {
            if (m_active && m_controls.eye->isChecked()) {
                updateCode();
            }
        });
        connect(m_copy, &QToolButton::clicked, this, [this] {
            // Use the same preview signal as double-clicking the revealed code.
            if (m_active && !m_locked && m_entry && m_entry->hasTotp()) {
                emit m_preview->copyTextRequested(m_entry->totp());
            }
        });
    }

    TotpPreview::~TotpPreview() = default;

    void TotpPreview::setActive(bool active)
    {
        m_active = active;
        const auto progress = m_controls.progress;
        const auto code = m_controls.code;
        m_controls.eye->setAutoRaise(active || m_eyeAutoRaise);
        if (active) {
            progress->setFixedSize(16, 16);
            // Upstream updates its original label even while its widget is hidden. Keep that label outside
            // the card, including during an entry change from a revealed code to a new masked one.
            code->hide();
            code->setParent(m_parking.get());
            code->clear();
        } else {
            m_controls.display->insertWidget(0, code);
            code->show();
            progress->setMinimumSize(m_progressMin);
            progress->setMaximumSize(m_progressMax);
            m_controls.eye->setIcon(icons()->icon(QStringLiteral("totp")));
            m_controls.eye->setToolTip(EntryPreviewWidget::tr("Display current TOTP value"));
            m_controls.eye->setAccessibleName({});
            if (m_entry && m_entry->hasTotp() && !m_locked) {
                QMetaObject::invokeMethod(m_preview, "updateTotpLabel", Qt::DirectConnection);
                m_controls.display->parentWidget()->setVisible(m_controls.eye->isChecked());
            }
        }
        sync();
    }

    void TotpPreview::setEntry(const Entry* entry)
    {
        const bool hasTotp = entry->hasTotp();
        const bool reset = hasTotp && (m_entry != entry || !m_hadTotp);
        m_entry = entry;
        m_hadTotp = hasTotp;
        if (m_active && reset) {
            m_controls.eye->setChecked(!config()->get(Config::Security_HideTotpPreviewPanel).toBool());
        }
        sync();
    }

    void TotpPreview::sync()
    {
        const auto eye = m_controls.eye;
        const bool hasTotp = m_active && !m_locked && m_entry && m_entry->hasTotp();
        const bool revealed = hasTotp && eye->isChecked();
        m_value->setVisible(hasTotp);
        updateCode();
        m_copy->setVisible(hasTotp);
        if (!m_active) {
            return;
        }

        const auto colors = current();
        auto palette = m_value->palette();
        palette.setColor(QPalette::All, QPalette::WindowText, QColor(revealed ? colors.textPrimary : colors.textSecondary));
        m_value->setPalette(palette);
        m_value->setTextInteractionFlags(revealed ? m_controls.code->textInteractionFlags() : Qt::NoTextInteraction);
        m_value->setToolTip(revealed ? m_controls.code->toolTip() : QString());
        eye->setIcon(icons()->onOffIcon(QStringLiteral("password-show"), revealed));
        const auto eyeText = revealed ? EntryPreviewWidget::tr("Hide one-time code")
                                      : EntryPreviewWidget::tr("Show one-time code");
        eye->setToolTip(eyeText);
        eye->setAccessibleName(eyeText);
        m_copy->setIcon(icons()->icon(QStringLiteral("attributes-copy"), true, QColor(colors.textSecondary)));
        const auto copyText = EntryPreviewWidget::tr("Copy one-time code");
        m_copy->setToolTip(copyText);
        m_copy->setAccessibleName(copyText);
    }

    void TotpPreview::updateCode()
    {
        if (!m_active || !m_value->isVisible() || m_locked || !m_entry || !m_entry->hasTotp()) {
            m_value->clear();
            return;
        }
        if (!m_controls.eye->isChecked()) {
            m_value->setText(QStringLiteral("••• •••"));
            return;
        }
        bool valid = false;
        auto code = m_entry->totp(&valid);
        if (valid) {
            code.insert(code.size() / 2, QLatin1Char(' '));
        }
        m_value->setText(code);
    }

    bool TotpPreview::eventFilter(QObject* watched, QEvent* event)
    {
        if (!m_active) {
            return false;
        }
        if (watched == m_preview) {
            if (event->type() == QEvent::LanguageChange || event->type() == QEvent::StyleChange
                || event->type() == QEvent::Show || (m_locked && event->type() == QEvent::Hide)) {
                sync();
            }
        } else if (watched == m_value) {
            if (event->type() == QEvent::Hide) {
                m_value->clear();
            } else if (event->type() == QEvent::Show) {
                updateCode();
            } else if (event->type() == QEvent::MouseButtonDblClick && m_controls.eye->isChecked()) {
                m_copy->click();
                m_value->clearFocus();
                return true;
            }
        } else if (event->type() == QEvent::Paint) {
            const auto bar = m_controls.progress;
            const auto colors = current();
            QPainter painter(bar);
            painter.setRenderHint(QPainter::Antialiasing);
            const auto circle = QRectF(bar->rect()).adjusted(2, 2, -2, -2);
            painter.setPen(QPen(QColor(colors.borderInput), 1.5));
            painter.drawEllipse(circle);
            const auto span = 360.0 * bar->value() / qMax(1, bar->maximum());
            painter.setPen(QPen(QColor(colors.accent), 2, Qt::SolidLine, Qt::RoundCap));
            painter.drawArc(circle, 90 * 16, -qRound(span * 16));
            return true;
        }
        return false;
    }

    void polishEntryList(EntryView* view, EntryModel* entries, std::function<void(bool)> finishRestore)
    {
        if (!isActive()) {
            return;
        }
        auto cards = new CardList(view, entries, std::move(finishRestore));
        view->setProperty(ControllerProperty, QVariant::fromValue(static_cast<QObject*>(cards)));
        cards->apply();
    }

    bool isEntryListActive(const EntryView* view)
    {
        const auto cards = controller(view);
        return cards && cards->active();
    }

    void addSortControl(EntryView* view, QVBoxLayout* layout, QWidget* before)
    {
        if (auto cards = controller(view)) {
            cards->addSortControl(layout, before);
        }
    }

    bool hasDateSections(const EntryView* view)
    {
        const auto cards = controller(view);
        return cards && cards->datesActive();
    }

    bool isSectionHeader(const QModelIndex& index)
    {
        return index.data(SectionRole).toBool();
    }

    QModelIndex firstEntryIndex(const EntryView* view)
    {
        return view->model()->index(hasDateSections(view) ? 1 : 0, EntryModel::Title);
    }

    QModelIndex sourceIndex(const QModelIndex& index)
    {
        const auto proxy = qobject_cast<const QAbstractProxyModel*>(index.model());
        return proxy ? proxy->mapToSource(index) : QModelIndex();
    }

    QModelIndex viewIndex(const EntryView* view, const QModelIndex& source)
    {
        return static_cast<const QAbstractProxyModel*>(view->model())->mapFromSource(source);
    }

    int entryCount(const EntryView* view)
    {
        const auto model = view->model();
        return hasDateSections(view) ? static_cast<const QAbstractProxyModel*>(model)->sourceModel()->rowCount()
                                     : model->rowCount();
    }

    QByteArray entryListState(const EntryView* view)
    {
        return controller(view)->columnState();
    }

    bool setEntryListState(EntryView* view, const QByteArray& state)
    {
        controller(view)->setColumnState(state);
        return !state.isEmpty();
    }

    QIcon entryDragIcon(const QVariant& decoration)
    {
        if (isActive() && decoration.metaType() == QMetaType::fromType<QIcon>()) {
            return decoration.value<QIcon>();
        }
        QIcon icon;
        icon.addPixmap(decoration.value<QPixmap>());
        return icon;
    }
} // namespace Qafl::Cards
