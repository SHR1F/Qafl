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
#include "QaflNewItem.h"
#include "QaflPalette.h"
#include "QaflSettings.h"
#include "QaflShell.h"
#include "core/Clock.h"
#include "core/Config.h"
#include "core/Group.h"
#include "gui/DatabaseWidget.h"
#include "gui/EntryPreviewWidget.h"
#include "gui/Icons.h"
#include "gui/SortFilterHideProxyModel.h"
#include "gui/entry/EntryView.h"

#include <QActionGroup>
#include <QBoxLayout>
#include <QEvent>
#include <QHeaderView>
#include <QIconEngine>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QProgressBar>
#include <QSignalBlocker>
#include <QStyle>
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
        constexpr int RowHeight = 56;
        constexpr int SectionHeight = 28;
        constexpr int RowInset = 8;
        constexpr int RowPadding = 12;
        constexpr qreal RowRadius = 8.0;
        constexpr int IconSize = IconTheme::ListRowTileSize;
        constexpr qreal IconRadius = 8.0;
        constexpr int TextGap = 12;
        constexpr int IndicatorSize = 16;
        constexpr int IndicatorGap = 8;
        constexpr int SortBarHeight = 46;
        constexpr auto ControllerProperty = "qaflCardListController";
        constexpr int SectionRole = Qt::UserRole + 2;
        using Settings::CardSort;

        QString isolated(const QString& text)
        {
            return text.isEmpty() ? text : QStringLiteral("\u2068%1\u2069").arg(text);
        }

        class SortIconEngine final : public QIconEngine
        {
        public:
            void paint(QPainter* painter, const QRect& rect, QIcon::Mode mode, QIcon::State) override
            {
                const auto colors = current();
                const QColor color(mode == QIcon::Disabled ? colors.iconDisabled : colors.textSecondary);
                painter->save();
                painter->setRenderHint(QPainter::Antialiasing);
                const qreal s = qMin(rect.width(), rect.height()) / 16.0;
                painter->translate(rect.left() + (rect.width() - 16.0 * s) / 2.0,
                                   rect.top() + (rect.height() - 16.0 * s) / 2.0);
                painter->scale(s, s);
                painter->setPen(QPen(color, 1.6, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
                painter->setBrush(Qt::NoBrush);
                // Up/down arrows matching the Qafl 2 board sort icon.
                painter->drawLine(QPointF(5.0, 3.0), QPointF(5.0, 13.0));
                QPainterPath down;
                down.moveTo(2.5, 10.5);
                down.lineTo(5.0, 13.0);
                down.lineTo(7.5, 10.5);
                painter->drawPath(down);
                painter->drawLine(QPointF(11.0, 13.0), QPointF(11.0, 3.0));
                QPainterPath up;
                up.moveTo(8.5, 5.5);
                up.lineTo(11.0, 3.0);
                up.lineTo(13.5, 5.5);
                painter->drawPath(up);
                painter->restore();
            }

            QPixmap pixmap(const QSize& size, QIcon::Mode mode, QIcon::State state) override
            {
                QPixmap pm(size);
                pm.fill(Qt::transparent);
                QPainter painter(&pm);
                paint(&painter, QRect(QPoint(0, 0), size), mode, state);
                return pm;
            }

            QIconEngine* clone() const override
            {
                return new SortIconEngine();
            }
        };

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

        class HeaderMenuButton final : public QToolButton
        {
        public:
            using QToolButton::QToolButton;

        protected:
            void keyPressEvent(QKeyEvent* event) override
            {
                if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && !event->isAutoRepeat()) {
                    click();
                    event->accept();
                    return;
                }
                QToolButton::keyPressEvent(event);
            }
        };

        DatabaseWidget* findDatabaseWidget(QWidget* widget)
        {
            for (auto* parent = widget ? widget->parentWidget() : nullptr; parent; parent = parent->parentWidget()) {
                if (auto* database = qobject_cast<DatabaseWidget*>(parent)) {
                    return database;
                }
            }
            return nullptr;
        }

        class TypeFilterProxy final : public SortFilterHideProxyModel
        {
        public:
            TypeFilterProxy(EntryModel* entries, QObject* parent)
                : SortFilterHideProxyModel(parent)
                , m_entries(entries)
            {
                setSourceModel(entries);
                setDynamicSortFilter(true);
                setSortLocaleAware(true);
                setSortCaseSensitivity(Qt::CaseInsensitive);
                setSortRole(Qt::UserRole);
                sort(EntryModel::Title, Qt::AscendingOrder);
            }

            void setTypeFilter(const NewItem::TypeInfo* type)
            {
                if (m_type != type) {
                    m_type = type;
                    invalidateFilter();
                }
            }

        protected:
            bool filterAcceptsRow(int sourceRow, const QModelIndex& sourceParent) const override
            {
                if (!m_type || sourceParent.isValid()) {
                    return true;
                }
                const auto* entry = m_entries->entryFromIndex(m_entries->index(sourceRow, 0));
                return entry && &NewItem::detectType(entry) == m_type;
            }

        private:
            EntryModel* const m_entries;
            const NewItem::TypeInfo* m_type = nullptr;
        };

        class DateSections : public QAbstractProxyModel
        {
        public:
            DateSections(EntryView* view, EntryModel* entries)
                : QAbstractProxyModel(view)
                , m_view(view)
                , m_entries(entries)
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

            void setTypeFilter(const NewItem::TypeInfo* type)
            {
                if (m_typeFilter != type) {
                    m_typeFilter = type;
                    if (active()) {
                        resetDates();
                    }
                }
            }

            int entryCount() const
            {
                return m_entryCount;
            }

            void park()
            {
                m_calendarTimer.stop();
                beginResetModel();
                m_rows.clear();
                m_rowForSource.clear();
                m_times.clear();
                m_entryCount = 0;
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
                const int mapped = m_rowForSource.at(index.row());
                return mapped >= 0 ? this->index(mapped, index.column()) : QModelIndex();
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

            bool matchesType(int row) const
            {
                if (!m_typeFilter) {
                    return true;
                }
                const auto* entry = m_entries->entryFromIndex(m_entries->index(row, 0));
                return entry && &NewItem::detectType(entry) == m_typeFilter;
            }

            void rebuild()
            {
                m_today = Clock::currentDateTime().date();
                const auto locale = dateLocale();
                const int count = sourceModel()->rowCount();
                QList<int> ordered;
                ordered.reserve(count);
                m_times.resize(count);
                m_rowForSource.fill(-1, count);
                for (int row = 0; row < count; ++row) {
                    if (!matchesType(row)) {
                        m_times[row] = {};
                        continue;
                    }
                    m_times[row] = timestamp(row);
                    ordered.append(row);
                }
                std::stable_sort(ordered.begin(), ordered.end(), [this](int left, int right) {
                    return m_times.at(left) > m_times.at(right);
                });

                m_entryCount = ordered.size();
                m_rows.clear();
                m_rows.reserve(ordered.size() + 16);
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
                const bool checkDate = first.column() <= m_dateColumn && last.column() >= m_dateColumn;
                for (int row = first.row(); row <= last.row(); ++row) {
                    if (row >= m_rowForSource.size()) {
                        resetDates();
                        return;
                    }
                    const bool wasShown = m_rowForSource.at(row) >= 0;
                    if (m_typeFilter && matchesType(row) != wasShown) {
                        resetDates();
                        return;
                    }
                    if (wasShown && checkDate && m_times.at(row) != timestamp(row)) {
                        resetDates();
                        return;
                    }
                }
                for (int row = first.row(); row <= last.row(); ++row) {
                    const int visibleRow = m_rowForSource.at(row);
                    if (visibleRow >= 0) {
                        emit dataChanged(index(visibleRow, first.column()), index(visibleRow, last.column()), roles);
                    }
                }
            }

            EntryView* const m_view;
            EntryModel* const m_entries;
            QList<Row> m_rows;
            QList<int> m_rowForSource;
            QList<QDateTime> m_times;
            std::optional<EntrySelection> m_selection;
            QDate m_today;
            QTimer m_calendarTimer;
            const NewItem::TypeInfo* m_typeFilter = nullptr;
            int m_entryCount = 0;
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
                    painter->setFont(Type::listSection());
                    painter->setPen(QColor(tokens.textPlaceholder));
                    const int side = RowInset + RowPadding;
                    const auto heading = item.direction == Qt::RightToLeft ? item.text : item.text.toUpper();
                    painter->drawText(rect.adjusted(side, 0, -side, 0),
                                      QStyle::visualAlignment(item.direction, Qt::AlignLeading | Qt::AlignVCenter),
                                      heading);
                    painter->restore();
                    return;
                }

                const bool selected = item.state.testFlag(QStyle::State_Selected);
                const bool hovered = !selected && item.state.testFlag(QStyle::State_Enabled)
                                     && item.state.testFlag(QStyle::State_MouseOver);
                const QRectF pill = QRectF(rect).adjusted(RowInset, 1, -RowInset, -1);
                if (item.backgroundBrush.style() != Qt::NoBrush) {
                    painter->fillRect(rect, item.backgroundBrush);
                }
                if (selected || hovered) {
                    painter->save();
                    painter->setRenderHint(QPainter::Antialiasing);
                    painter->setPen(Qt::NoPen);
                    painter->setBrush(QColor(selected ? tokens.accentSubtle : tokens.bgControlHover));
                    painter->drawRoundedRect(pill, RowRadius, RowRadius);
                    painter->restore();
                }

                const auto entry = m_view->entryFromIndex(index);
                const auto titleIcon = IconTheme::entryIconPixmap(entry, ::IconSize::Default, m_view, IconSize);
                if (!titleIcon.isNull()) {
                    const QRect iconRect = visual(QRect(rect.left() + RowInset + RowPadding,
                                                        rect.top() + (rect.height() - IconSize) / 2,
                                                        IconSize,
                                                        IconSize));
                    painter->save();
                    painter->setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
                    if (entry && !entry->iconUuid().isNull()) {
                        QPainterPath clip;
                        clip.addRoundedRect(QRectF(iconRect), IconRadius, IconRadius);
                        painter->setClipPath(clip, Qt::IntersectClip);
                    }
                    painter->drawPixmap(iconRect, titleIcon);
                    painter->restore();
                }

                int trailing = rect.right() + 1 - RowInset - RowPadding;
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
                        subtitle = isolated(subtitle) + QStringLiteral(" · ") + isolated(group);
                    }
                } else {
                    subtitle = isolated(subtitle);
                }

                auto titleFont = selected ? Type::listTitleSelected() : Type::listTitle();
                titleFont.setStrikeOut(index.data(Qt::FontRole).value<QFont>().strikeOut());
                const auto subtitleFont = Type::listSecondary();
                const QFontMetrics titleMetrics(titleFont);
                const QFontMetrics subtitleMetrics(subtitleFont);
                const int leading = rect.left() + RowInset + RowPadding + IconSize + TextGap;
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
                                  isolated(title));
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
                    painter->setPen(QColor(selected ? tokens.textSelectedSecondary : tokens.textSecondary));
                    painter->drawText(visual(QRect(leading, top + titleMetrics.height(), width, subtitleHeight)),
                                      alignment | Qt::TextSingleLine,
                                      subtitleMetrics.elidedText(subtitle, Qt::ElideRight, width));
                }

                if ((item.state & QStyle::State_HasFocus) && (item.state & QStyle::State_KeyboardFocusChange)
                    && (!selected || isHighContrast())) {
                    painter->save();
                    painter->setRenderHint(QPainter::Antialiasing);
                    const qreal width = focusRingWidth(1.5);
                    const qreal inset = width / 2.0;
                    painter->setPen(QPen(QColor(tokens.accent), width));
                    painter->setBrush(Qt::NoBrush);
                    painter->drawRoundedRect(pill.adjusted(inset, inset, -inset, -inset), RowRadius, RowRadius);
                    painter->restore();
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
                , m_entries(entries)
                , m_delegate(new CardDelegate(view))
                , m_columns(qobject_cast<SortFilterHideProxyModel*>(view->model()))
                , m_typeProxy(new TypeFilterProxy(entries, view))
                , m_dates(new DateSections(view, entries))
                , m_finishRestore(std::move(finishRestore))
            {
                m_view->installEventFilter(this);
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

            int datesEntryCount() const
            {
                return m_dates->entryCount();
            }

            const NewItem::TypeInfo* typeFilter() const
            {
                return m_typeFilter;
            }

            void setTypeFilter(const NewItem::TypeInfo* type)
            {
                if (m_typeFilter == type) {
                    return;
                }
                m_typeFilter = type;
                m_typeProxy->setTypeFilter(type);
                m_dates->setTypeFilter(type);
                updateTypeFilterButton();
                if (m_active && isActive()) {
                    applySort();
                    if (entryCount(m_view) == 0) {
                        m_view->clearSelection();
                        emit m_view->entrySelectionChanged(nullptr);
                    } else if (!m_view->currentEntry()) {
                        m_view->setFirstEntryActive();
                    } else {
                        emit m_view->entrySelectionChanged(m_view->currentEntry());
                    }
                }
            }

            void addSortControl(QVBoxLayout* layout, QWidget* before)
            {
                m_database = findDatabaseWidget(m_view);
                m_sortBar = new QWidget(layout->parentWidget());
                m_sortBar->setObjectName(QStringLiteral("qaflCardSortBar"));
                m_sortBar->setFixedHeight(SortBarHeight);
                auto row = new QHBoxLayout(m_sortBar);
                row->setContentsMargins(12, 0, 12, 0);
                row->setSpacing(6);

                m_headerTitle = new QLabel(m_sortBar);
                m_headerTitle->setObjectName(QStringLiteral("qaflListHeaderTitle"));
                m_headerTitle->setTextFormat(Qt::PlainText);
                m_headerTitle->setFocusPolicy(Qt::NoFocus);
                Type::apply(m_headerTitle, Type::subtitle);
                m_headerTitle->hide();

                auto button = new QToolButton(m_sortBar);
                button->setObjectName(QStringLiteral("qaflCardSort"));
                button->setAutoRaise(true);
                button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
                button->setIconSize({15, 15});
                button->setFixedHeight(28);
                button->setFocusPolicy(Qt::StrongFocus);
                Type::apply(button, Type::controlLabel);

                m_typeFilterButton = new HeaderMenuButton(m_sortBar);
                m_typeFilterButton->setObjectName(QStringLiteral("qaflTypeFilter"));
                m_typeFilterButton->setAutoRaise(true);
                m_typeFilterButton->setToolButtonStyle(Qt::ToolButtonTextOnly);
                m_typeFilterButton->setIconSize({15, 15});
                m_typeFilterButton->setFixedHeight(28);
                m_typeFilterButton->setFocusPolicy(Qt::StrongFocus);
                Type::apply(m_typeFilterButton, Type::controlLabel);

                m_typeFilterMenu = new QMenu(m_typeFilterButton);
                m_typeFilterMenu->setObjectName(QStringLiteral("qaflTypeFilterMenu"));
                m_typeFilterGroup = new QActionGroup(m_typeFilterMenu);
                m_typeFilterGroup->setExclusive(true);
                connect(m_typeFilterMenu, &QMenu::aboutToShow, this, &CardList::rebuildTypeFilterMenu);
                connect(m_typeFilterGroup, &QActionGroup::triggered, this, [this](QAction* action) {
                    const QString id = action->data().toString();
                    setTypeFilter(id.isEmpty() ? nullptr : NewItem::findType(id));
                });
                connect(m_typeFilterButton, &QToolButton::clicked, this, [this] {
                    rebuildTypeFilterMenu();
                    auto anchor = m_typeFilterButton->rect().bottomLeft();
                    if (m_typeFilterButton->isRightToLeft()) {
                        anchor = m_typeFilterButton->rect().bottomRight() - QPoint(m_typeFilterMenu->sizeHint().width(), 0);
                    }
                    m_typeFilterMenu->popup(m_typeFilterButton->mapToGlobal(anchor));
                });

                auto sortIconButton = new QToolButton(m_sortBar);
                sortIconButton->setObjectName(QStringLiteral("qaflCardSortIcon"));
                sortIconButton->setAutoRaise(true);
                sortIconButton->setToolButtonStyle(Qt::ToolButtonIconOnly);
                sortIconButton->setFixedSize(32, 32);
                sortIconButton->setIconSize({16, 16});
                sortIconButton->setIcon(QIcon(new SortIconEngine()));
                sortIconButton->setFocusPolicy(Qt::StrongFocus);
                const auto sortLabel = EntryView::tr("Sort");
                sortIconButton->setToolTip(sortLabel);
                sortIconButton->setAccessibleName(sortLabel);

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
                const auto refreshIcons = [button, this] {
                    button->setIcon(icons()->icon(QStringLiteral("list"), true, QColor(current().accent)));
                    updateTypeFilterButton();
                };
                refreshIcons();
                const auto updateButton = [button, sortIconButton, actions] {
                    const int sort = int(Settings::cardSort());
                    for (auto action : actions->actions()) {
                        action->setChecked(action->data().toInt() == sort);
                        if (action->isChecked()) {
                            button->setText(action->text() + QStringLiteral(" ▾"));
                            const auto accessible = EntryView::tr("Sort") + QStringLiteral(": ") + action->text();
                            button->setAccessibleName(accessible);
                            sortIconButton->setToolTip(accessible);
                            sortIconButton->setAccessibleName(accessible);
                        }
                    }
                };
                updateButton();
                m_sortBar->installEventFilter(this);
                m_refreshSortIcons = refreshIcons;
                connect(actions, &QActionGroup::triggered, this, [](QAction* action) {
                    Settings::setCardSort(CardSort(action->data().toInt()));
                });
                connect(&Settings::changes(), &Settings::Changes::cardSortChanged, button, updateButton);
                const auto openMenu = [menu, updateButton](QToolButton* anchorButton) {
                    updateButton();
                    auto anchor = anchorButton->rect().bottomLeft();
                    if (anchorButton->isRightToLeft()) {
                        anchor = anchorButton->rect().bottomRight() - QPoint(menu->sizeHint().width(), 0);
                    }
                    menu->popup(anchorButton->mapToGlobal(anchor));
                };
                connect(button, &QToolButton::clicked, button, [button, openMenu] { openMenu(button); });
                connect(sortIconButton, &QToolButton::clicked, sortIconButton, [sortIconButton, openMenu] {
                    openMenu(sortIconButton);
                });
                row->addWidget(m_headerTitle);
                row->addWidget(button);
                row->addWidget(m_typeFilterButton);
                row->addStretch();
                row->addWidget(sortIconButton);
                layout->insertWidget(layout->indexOf(before), m_sortBar);
                m_sortBar->setVisible(m_active);

                if (m_database) {
                    connect(m_database, &DatabaseWidget::groupChanged, this, [this] {
                        if (m_lastWasSearch || m_database->currentGroup() != m_lastGroup.data()) {
                            setTypeFilter(nullptr);
                        }
                        syncHeader();
                    });
                    connect(m_database, &DatabaseWidget::listModeActivated, this, [this] {
                        if (m_lastWasSearch) {
                            setTypeFilter(nullptr);
                        }
                        syncHeader();
                    });
                    connect(m_database, &DatabaseWidget::searchModeActivated, this, [this] {
                        const QString query = m_database->getCurrentSearch();
                        if (!m_lastWasSearch || query != m_lastSearch) {
                            setTypeFilter(nullptr);
                        }
                        syncHeader();
                    });
                    connect(m_database, &DatabaseWidget::databaseLocked, this, [this] {
                        setTypeFilter(nullptr);
                        syncHeader();
                    });
                    connect(m_database, &DatabaseWidget::databaseReplaced, this, [this] {
                        setTypeFilter(nullptr);
                        syncHeader();
                    });
                    connect(m_database, &DatabaseWidget::currentModeChanged, this, &CardList::syncHeader);
                }
                syncHeader();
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
                    m_view->setMouseTracking(true);
                    m_view->viewport()->setAttribute(Qt::WA_Hover, true);
                    m_view->setTreePosition(EntryModel::Title);
                    applyBackground();
                    applySort();
                } else {
                    const auto state = columnState();
                    const EntrySelection selection(m_view);
                    // Keep the card-mode guard during restore so sort changes won't resize the saved columns.
                    m_typeFilter = nullptr;
                    m_typeProxy->setTypeFilter(nullptr);
                    m_dates->setTypeFilter(nullptr);
                    if (datesActive()) {
                        switchModel(m_columns);
                        m_dates->park();
                    } else if (m_view->model() != m_columns) {
                        switchModel(m_columns);
                    }
                    updateTypeFilterButton();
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
                    applyBackground();
                    header->show();
                    selection.restore(m_view);
                    // Column fitting can dispatch a pending search refresh. Restore its current entry first.
                    m_finishRestore(!(m_view->inSearchMode() ? m_searchState : m_listState).isEmpty());
                }
                m_view->doItemsLayout();
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (watched == m_view && event->type() == QEvent::KeyPress && m_active && m_typeFilter && !datesActive()) {
                    const auto* keyEvent = static_cast<QKeyEvent*>(event);
                    const int count = m_view->model()->rowCount();
                    if (count > 0 && keyEvent->modifiers() == Qt::NoModifier) {
                        if (keyEvent->key() == Qt::Key_Up && m_view->currentIndex().row() == 0) {
                            const auto lastIdx = m_view->model()->index(count - 1, EntryModel::Title);
                            m_view->setCurrentEntry(m_view->entryFromIndex(lastIdx));
                            return true;
                        }
                        if (keyEvent->key() == Qt::Key_Down && m_view->currentIndex().row() == count - 1) {
                            const auto firstIdx = m_view->model()->index(0, EntryModel::Title);
                            m_view->setCurrentEntry(m_view->entryFromIndex(firstIdx));
                            return true;
                        }
                    }
                }
                if (isActive() && (event->type() == QEvent::StyleChange || event->type() == QEvent::ThemeChange)) {
                    if (watched == m_view) {
                        applyBackground();
                    } else if (watched == m_sortBar && m_refreshSortIcons) {
                        m_refreshSortIcons();
                    }
                } else if (isActive() && watched == m_sortBar && event->type() == QEvent::LanguageChange) {
                    syncHeader();
                }
                return QObject::eventFilter(watched, event);
            }

        private:
            void syncHeader()
            {
                if (!m_sortBar || !m_database) {
                    return;
                }
                const bool inSearch = m_database->isSearchActive();
                const QString query = inSearch ? m_database->getCurrentSearch() : QString();
                auto* group = m_database->currentGroup();
                m_lastWasSearch = inSearch;
                m_lastSearch = query;
                m_lastGroup = group;

                if (m_headerTitle) {
                    const QString titleText = Shell::sidebarSearchTitle(query);
                    m_headerTitle->setText(titleText);
                    m_headerTitle->setAccessibleName(titleText);
                    m_headerTitle->setVisible(!titleText.isEmpty());
                }

                const bool isAllItems = inSearch && query == u"*";
                const bool isNormalFolder = !inSearch && group && !group->isRecycled();
                const bool showTypeFilter = isAllItems || isNormalFolder;
                if (!showTypeFilter && m_typeFilter) {
                    setTypeFilter(nullptr);
                }
                if (m_typeFilterButton) {
                    m_typeFilterButton->setVisible(showTypeFilter);
                    updateTypeFilterButton();
                }
            }

            void updateTypeFilterButton()
            {
                if (!m_typeFilterButton) {
                    return;
                }
                const QString label = m_typeFilter ? NewItem::typeName(*m_typeFilter) : EntryView::tr("All types");
                m_typeFilterButton->setText(label + QStringLiteral(" ▾"));
                if (m_typeFilter) {
                    m_typeFilterButton->setIcon(
                        icons()->icon(QLatin1String(m_typeFilter->icon), true, QColor(current().accent)));
                    m_typeFilterButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
                } else {
                    m_typeFilterButton->setIcon(QIcon());
                    m_typeFilterButton->setToolButtonStyle(Qt::ToolButtonTextOnly);
                }
                const QString accessible = EntryView::tr("Filter by type: %1").arg(label);
                m_typeFilterButton->setAccessibleName(accessible);
                m_typeFilterButton->setToolTip(accessible);
            }

            void rebuildTypeFilterMenu()
            {
                if (!m_typeFilterMenu || !m_typeFilterGroup) {
                    return;
                }
                m_typeFilterMenu->clear();
                if (m_typeFilterButton) {
                    m_typeFilterMenu->setLayoutDirection(m_typeFilterButton->layoutDirection());
                }

                auto* allAction = m_typeFilterMenu->addAction(EntryView::tr("All types"));
                allAction->setObjectName(QStringLiteral("qaflTypeFilterAction_all"));
                allAction->setCheckable(true);
                allAction->setChecked(m_typeFilter == nullptr);
                allAction->setData(QString());
                m_typeFilterGroup->addAction(allAction);

                NewItem::TypeCounts counts{};
                const int rowCount = m_entries ? m_entries->rowCount() : 0;
                for (int row = 0; row < rowCount; ++row) {
                    if (const auto* entry = m_entries->entryFromIndex(m_entries->index(row, 0))) {
                        ++counts[NewItem::detectTypeIndex(entry)];
                    }
                }

                const auto& types = NewItem::itemTypes();
                bool addedSeparator = false;
                for (int i = 0; i < NewItem::TypeCount; ++i) {
                    const int count = counts[i];
                    if (count <= 0 && m_typeFilter != &types[i]) {
                        continue;
                    }
                    if (!addedSeparator) {
                        m_typeFilterMenu->addSeparator();
                        addedSeparator = true;
                    }
                    const QString label = NewItem::typeName(types[i]) + QLatin1Char('\t') + QString::number(count);
                    auto* action = m_typeFilterMenu->addAction(icons()->icon(QLatin1String(types[i].icon)), label);
                    action->setObjectName(QStringLiteral("qaflTypeFilterAction_") + QLatin1String(types[i].id));
                    action->setCheckable(true);
                    action->setChecked(m_typeFilter == &types[i]);
                    action->setData(QString::fromLatin1(types[i].id));
                    m_typeFilterGroup->addAction(action);
                }
            }

            void applyBackground()
            {
                if (!isActive()) {
                    return;
                }
                auto palette = m_view->palette();
                const auto colors = current();
                palette.setColor(QPalette::All, QPalette::Base, QColor(m_active ? colors.bgWindow : colors.bgSurface));
                palette.setColor(QPalette::All, QPalette::Window, QColor(colors.bgWindow));
                m_view->setPalette(palette);
            }
            void applySort()
            {
                if (!m_active || !isActive()) {
                    return;
                }
                const auto sort = Settings::cardSort();
                const EntrySelection selection(m_view);
                if (sort == CardSort::Title) {
                    const bool wasDates = datesActive();
                    QAbstractProxyModel* target = m_typeFilter ? static_cast<QAbstractProxyModel*>(m_typeProxy)
                                                               : static_cast<QAbstractProxyModel*>(m_columns);
                    if (m_view->model() != target) {
                        switchModel(target);
                    }
                    if (wasDates) {
                        m_dates->park();
                    }
                    target->sort(EntryModel::Title, Qt::AscendingOrder);
                } else {
                    m_dates->setTypeFilter(m_typeFilter);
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
            EntryModel* const m_entries;
            CardDelegate* const m_delegate;
            SortFilterHideProxyModel* const m_columns;
            TypeFilterProxy* const m_typeProxy;
            DateSections* const m_dates;
            const std::function<void(bool)> m_finishRestore;
            std::function<void()> m_refreshSortIcons;
            QPointer<DatabaseWidget> m_database;
            QWidget* m_sortBar = nullptr;
            QLabel* m_headerTitle = nullptr;
            QToolButton* m_typeFilterButton = nullptr;
            QMenu* m_typeFilterMenu = nullptr;
            QActionGroup* m_typeFilterGroup = nullptr;
            const NewItem::TypeInfo* m_typeFilter = nullptr;
            QPointer<Group> m_lastGroup;
            QString m_lastSearch;
            bool m_lastWasSearch = false;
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
        , m_controls(std::move(controls))
        , m_locked(locked)
        , m_parking(std::make_unique<QWidget>())
        , m_displayContainer(m_controls.display->parentWidget())
        , m_value(new QLabel(m_controls.cardsRow ? m_controls.cardsRow : m_controls.header->parentWidget()))
        , m_copy(new QToolButton(m_controls.cardsRow ? m_controls.cardsRow : m_controls.header->parentWidget()))
        , m_progressMin(m_controls.progress->minimumSize())
        , m_progressMax(m_controls.progress->maximumSize())
        , m_eyeMin(m_controls.eye->minimumSize())
        , m_eyeMax(m_controls.eye->maximumSize())
        , m_eyeIconSize(m_controls.eye->iconSize())
        , m_eyeAutoRaise(m_controls.eye->autoRaise())
    {
        m_parking->setAttribute(Qt::WA_DontShowOnScreen);
        m_value->setObjectName(QStringLiteral("qaflTotpValue"));
        m_value->setTextFormat(Qt::PlainText);
        m_value->setLayoutDirection(Qt::LeftToRight);
        Type::applyMono(m_value);
        m_copy->setObjectName(QStringLiteral("qaflCopyTotp"));
        m_copy->setAutoRaise(true);
        m_copy->setFocusPolicy(Qt::TabFocus);
        m_copy->setFixedSize(28, 28);
        m_copy->setIconSize({16, 16});

        if (m_controls.cardsRow && m_controls.cardsValueSlot) {
            m_controls.cardsValueSlot->addWidget(m_value);
            m_controls.cardsRow->hide();
        } else {
            auto header = m_controls.header;
            header->insertWidget(header->indexOf(m_displayContainer), m_value);
            header->insertWidget(header->indexOf(m_controls.eye) + 1, m_copy);
        }
        m_value->hide();
        m_copy->hide();
        m_value->installEventFilter(this);
        m_controls.progress->installEventFilter(this);
        preview->installEventFilter(this);
        connect(m_controls.eye, &QToolButton::toggled, this, [this] { sync(); });
        connect(m_controls.progress, &QProgressBar::valueChanged, this, [this] {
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
        if (m_active == active) {
            return;
        }
        m_active = active;
        const auto progress = m_controls.progress;
        const auto code = m_controls.code;
        const auto eye = m_controls.eye;
        eye->setAutoRaise(active || m_eyeAutoRaise);
        eye->setProperty("qaflGhostToggle", active);
        if (active) {
            if (m_controls.cardsRow && m_controls.cardsActionsSlot) {
                m_controls.header->removeWidget(m_displayContainer);
                m_controls.header->removeWidget(eye);
                m_controls.cardsActionsSlot->addWidget(m_displayContainer, 0, Qt::AlignVCenter);
                m_controls.cardsActionsSlot->addWidget(eye, 0, Qt::AlignVCenter);
                m_controls.cardsActionsSlot->addWidget(m_copy, 0, Qt::AlignVCenter);
                eye->setFixedSize(28, 28);
                eye->setIconSize({16, 16});
                Type::apply(m_value, Type::fieldValueMono);
                progress->setFixedSize(22, 22);
            } else {
                progress->setFixedSize(16, 16);
            }
            // Upstream updates its original label even while its widget is hidden. Keep that label outside
            // the card, including during an entry change from a revealed code to a new masked one.
            code->hide();
            code->setParent(m_parking.get());
            code->clear();
        } else {
            if (m_controls.cardsRow && m_controls.cardsActionsSlot) {
                m_controls.cardsActionsSlot->removeWidget(m_displayContainer);
                m_controls.cardsActionsSlot->removeWidget(eye);
                m_controls.cardsActionsSlot->removeWidget(m_copy);
                m_copy->hide();
                m_controls.cardsRow->hide();
                m_controls.header->insertWidget(1, m_displayContainer);
                m_controls.header->insertWidget(2, eye);
                eye->setMinimumSize(m_eyeMin);
                eye->setMaximumSize(m_eyeMax);
                eye->setIconSize(m_eyeIconSize);
                Type::apply(m_value, Type::mono);
            }
            m_controls.display->insertWidget(0, code);
            code->show();
            progress->setMinimumSize(m_progressMin);
            progress->setMaximumSize(m_progressMax);
            eye->setIcon(icons()->icon(QStringLiteral("totp")));
            eye->setToolTip(EntryPreviewWidget::tr("Display current TOTP value"));
            eye->setAccessibleName({});
            if (m_entry && m_entry->hasTotp() && !m_locked) {
                QMetaObject::invokeMethod(m_preview, "updateTotpLabel", Qt::DirectConnection);
                m_displayContainer->setVisible(eye->isChecked());
            }
        }
        sync();
    }

    void TotpPreview::setEntry(const Entry* entry)
    {
        const bool hasTotp = entry && entry->hasTotp();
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
        if (m_controls.cardsRow) {
            m_controls.cardsRow->setVisible(hasTotp);
            if (m_controls.onVisibilityChanged) {
                m_controls.onVisibilityChanged(hasTotp);
            }
        }
        m_value->setVisible(hasTotp);
        updateCode();
        m_copy->setVisible(hasTotp);
        if (m_active) {
            m_displayContainer->setVisible(revealed);
        }
        if (!hasTotp) {
            return;
        }

        const auto colors = current();
        m_value->setAlignment(QStyle::visualAlignment(m_preview->layoutDirection(), Qt::AlignLeading | Qt::AlignVCenter));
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
        // During synchronous preview->show(), WA_WState_Visible / child Show events may not have propagated yet.
        const auto* topWindow = m_preview->window();
        const bool shownInWindow = topWindow && !topWindow->isHidden() && !m_preview->isHidden()
                                   && m_preview->isVisibleTo(topWindow)
                                   && m_value->isVisibleTo(m_preview);
        const bool visible = m_value->isVisible() || shownInWindow;
        if (!m_active || !visible || m_locked || !m_entry || !m_entry->hasTotp()) {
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
            if (event->type() == QEvent::Hide || event->type() == QEvent::HideToParent) {
                m_value->clear();
                if (m_locked) {
                    sync();
                }
            } else if (event->type() == QEvent::LanguageChange || event->type() == QEvent::StyleChange
                       || event->type() == QEvent::LayoutDirectionChange || event->type() == QEvent::Show
                       || event->type() == QEvent::ShowToParent) {
                sync();
            }
        } else if (watched == m_value) {
            if (event->type() == QEvent::Hide || event->type() == QEvent::HideToParent) {
                m_value->clear();
            } else if (event->type() == QEvent::Show || event->type() == QEvent::ShowToParent) {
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
            const qreal inset = bar->width() >= 20 ? 3.0 : 2.0;
            const qreal stroke = bar->width() >= 20 ? 2.4 : 2.0;
            const auto circle = QRectF(bar->rect()).adjusted(inset, inset, -inset, -inset);
            painter.setPen(QPen(QColor(colors.borderSubtle), stroke));
            painter.drawEllipse(circle);
            const auto span = 360.0 * bar->value() / qMax(1, bar->maximum());
            painter.setPen(QPen(QColor(colors.accent), stroke, Qt::SolidLine, Qt::RoundCap));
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
        const int row = hasDateSections(view) ? 1 : 0;
        return view->model()->rowCount() > row ? view->model()->index(row, EntryModel::Title) : QModelIndex();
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
        const auto cards = controller(view);
        if (cards && cards->datesActive()) {
            return cards->datesEntryCount();
        }
        return view->model()->rowCount();
    }

    void resetTypeFilter(EntryView* view)
    {
        if (auto* cards = view ? controller(view) : nullptr) {
            cards->setTypeFilter(nullptr);
        }
    }

    const NewItem::TypeInfo* activeTypeFilter(const EntryView* view)
    {
        const auto* cards = view ? controller(view) : nullptr;
        return cards ? cards->typeFilter() : nullptr;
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
