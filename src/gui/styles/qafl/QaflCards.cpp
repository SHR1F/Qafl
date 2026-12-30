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

#include "gui/styles/qafl/QaflCards.h"

#include "gui/styles/qafl/QaflTrace.h"
#include "gui/styles/qafl/QaflType.h"
#include "gui/qafl/safety/QaflWatchtower.h"

#include "gui/styles/qafl/QaflIcons.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/qafl/shell/QaflLayout.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflMotion.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/qafl/home/QaflNewItem.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflSecretDots.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/qafl/shell/QaflShell.h"
#include "core/Clock.h"
#include "core/Config.h"
#include "core/Group.h"
#include "core/PasswordHealth.h"
#include "core/Totp.h"
#include "gui/DatabaseWidget.h"
#include "gui/EntryPreviewWidget.h"
#include "gui/Icons.h"
#include "gui/SortFilterHideProxyModel.h"
#include "gui/entry/EntryView.h"

#include <QApplication>
#include <QAction>
#include <QActionGroup>
#include <QBoxLayout>
#include <QCoreApplication>
#include <QEasingCurve>
#include <QElapsedTimer>
#include <QEvent>
#include <QHash>
#include <QHeaderView>
#include <QGridLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QCursor>
#include <QListView>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPersistentModelIndex>
#include <QPointer>
#include <QProgressBar>
#include <QScopedValueRollback>
#include <QSignalBlocker>
#include <QSplitter>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QTimeZone>
#include <QTimer>
#include <QToolButton>
#include <QToolTip>
#include <QUuid>

#include <algorithm>
#include <chrono>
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

        // D1 letter groups: first letter (case-folded), "#" for digits/symbols/empty.
        // Every alef is one letter: Windows sorts them together, whatever sits on or under them.
        QString letterKeyForTitle(QStringView title)
        {
            const auto trimmed = title.trimmed();
            if (trimmed.isEmpty()) {
                return QStringLiteral("#");
            }
            const QChar first = trimmed.at(0);
            if (QStringLiteral("\u0622\u0623\u0625\u0671").contains(first)) {
                return QStringLiteral("\u0627");
            }
            return first.isLetter() ? QString(first.toUpper()) : QStringLiteral("#");
        }

        bool looksLtrIdentifier(const QString& text)
        {
            if (text.isEmpty()) {
                return false;
            }
            for (const QChar ch : text) {
                const auto dir = ch.direction();
                if (dir == QChar::DirR || dir == QChar::DirAL) {
                    return false;
                }
            }
            return true;
        }

        QString elideAndIsolate(const QString& text, const QFontMetrics& metrics, int maxWidth)
        {
            if (text.isEmpty() || maxWidth <= 0) {
                return {};
            }
            const QString elided = metrics.elidedText(text, Qt::ElideRight, maxWidth + 1);
            return looksLtrIdentifier(elided) ? isolateLtr(elided) : isolated(elided);
        }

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

        // The list's own name, and the way to show only part of it: a click opens the menu of types, favorites
        // and tags. The number of items stands quietly after the name.
        class TitleButton final : public QToolButton
        {
        public:
            explicit TitleButton(QWidget* parent)
                : QToolButton(parent)
            {
                setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
                setFocusPolicy(Qt::StrongFocus);
                setCursor(Qt::PointingHandCursor);
                setAttribute(Qt::WA_Hover);
            }

            void setTitle(const QString& name, const QString& count)
            {
                m_name = name;
                m_count = count;
                setText(EntryView::tr("%1 · %2").arg(name, count));
                setAccessibleName(text());
                setToolTip(EntryView::tr("Show only some items"));
                update();
            }

            QSize sizeHint() const override
            {
                return {Metrics::s(160), Metrics::s(34)};
            }

            QSize minimumSizeHint() const override
            {
                return {Metrics::s(72), Metrics::s(34)};
            }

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

            void paintEvent(QPaintEvent*) override
            {
                const auto colors = current();
                const auto nameFont = Type::sectionHeading();
                const auto countFont = Type::listSecondary();
                const QFontMetrics nameMetrics(nameFont);
                const int padding = Metrics::s(Metrics::Space2);
                const int gap = Metrics::s(6);
                const int arrow = Metrics::s(14);
                const int count = QFontMetrics(countFont).horizontalAdvance(m_count);
                const int room = qMax(0, width() - 2 * padding - 2 * gap - count - arrow);
                const auto name = nameMetrics.elidedText(m_name, Qt::ElideRight, room);
                const int nameWidth = nameMetrics.horizontalAdvance(name);
                const auto visual = [this](const QRect& logical) {
                    return QStyle::visualRect(layoutDirection(), rect(), logical);
                };
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                const QRect body = visual({0, 0, 2 * padding + nameWidth + 2 * gap + count + arrow, height()});
                const qreal radius = Metrics::sf(Metrics::RadiusControl);
                if (isEnabled() && (underMouse() || isDown())) {
                    painter.setPen(Qt::NoPen);
                    painter.setBrush(QColor(isDown() ? colors.bgControlHover : colors.bgControl));
                    painter.drawRoundedRect(body, radius, radius);
                }
                if (Painter::shouldDrawFocusRing(this)) {
                    Painter::drawFocusRing(painter, QRectF(body), radius);
                }
                const auto alignment = QStyle::visualAlignment(layoutDirection(), Qt::AlignLeading | Qt::AlignVCenter)
                                       | Qt::TextSingleLine;
                painter.setFont(nameFont);
                painter.setPen(QColor(colors.textPrimary));
                painter.drawText(visual({padding, 0, nameWidth + 1, height()}), alignment, isolated(name));
                painter.setFont(countFont);
                painter.setPen(QColor(colors.textSecondary));
                painter.drawText(visual({padding + nameWidth + gap, 0, count + 1, height()}), alignment, m_count);
                icons()
                    ->icon(QStringLiteral("chevron-down"), true, QColor(colors.textSecondary))
                    .paint(&painter,
                           visual({padding + nameWidth + 2 * gap + count, (height() - arrow) / 2, arrow, arrow}));
            }

        private:
            QString m_name;
            QString m_count;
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

        enum AttributeFilter { Has2fa = 1, Expired = 2, Weak = 4, Favorite = 8, Passkey = 16 };
        struct FilterOption
        {
            AttributeFilter flag;
            const char* id;
            const char* label;
            const char* icon;
        };
        constexpr FilterOption attributeFilters[] = {
            {Favorite, "favorite", QT_TRANSLATE_NOOP("EntryView", "Favorites"), "star"},
            {Has2fa, "totp", QT_TRANSLATE_NOOP("EntryView", "Has one-time code"), "totp"},
            {Passkey, "passkey", QT_TRANSLATE_NOOP("EntryView", "Has a passkey"), "passkey"},
            {Expired, "expired", QT_TRANSLATE_NOOP("EntryView", "Expired"), "entry-expire"},
            {Weak, "weak", QT_TRANSLATE_NOOP("EntryView", "Weak password"), "password-copy"},
        };

        struct Filters
        {
            const NewItem::TypeInfo* type = nullptr;
            unsigned attributes = 0;

            bool operator==(const Filters& other) const
            {
                return type == other.type && attributes == other.attributes;
            }

            bool active() const
            {
                return type || attributes;
            }

            bool matches(const Entry* entry) const
            {
                if (!entry || (type && &NewItem::detectType(entry) != type)
                    || ((attributes & Has2fa) && !entry->hasValidTotp())
                    || ((attributes & Favorite) && !Layout::isFavorite(entry))
                    || ((attributes & Passkey) && !entry->hasPasskey())
                    || ((attributes & Expired) && !entry->isExpired())) {
                    return false;
                }
                if (!(attributes & Weak)) {
                    return true;
                }
                if (entry->password().isEmpty()) {
                    return false;
                }
                const auto quality = entry->passwordHealth()->quality();
                return quality == PasswordHealth::Quality::Bad || quality == PasswordHealth::Quality::Poor
                       || quality == PasswordHealth::Quality::Weak;
            }
        };

        // An open item that stops fitting the filter, like a favorite that loses its star, hands over to its neighbor.
        void openNeighborLater(EntryView* view, int row)
        {
            QMetaObject::invokeMethod(
                view,
                [view, row] {
                    const auto* model = view->model();
                    if (!model || view->selectionModel()->hasSelection() || isSelecting(view)) {
                        return;
                    }
                    const int count = model->rowCount();
                    for (int step = 0; step < 2 * count; ++step) {
                        // Down from where it was, then up.
                        const int candidate = row + step < count ? row + step : row - 1 - (row + step - count);
                        auto* entry = view->entryFromIndex(model->index(candidate, 0));
                        if (entry) {
                            view->setCurrentEntry(entry);
                            return;
                        }
                    }
                },
                Qt::QueuedConnection);
        }

        class TypeFilterProxy final : public SortFilterHideProxyModel
        {
        public:
            TypeFilterProxy(EntryModel* entries, EntryView* view)
                : SortFilterHideProxyModel(view)
                , m_entries(entries)
            {
                connect(this, &QAbstractItemModel::rowsAboutToBeRemoved, view, [this, view](const auto&, int first, int last) {
                    if (view->model() != this || !m_filters.active() || m_settingFilters) {
                        return;
                    }
                    for (int row = first; row <= last; ++row) {
                        if (view->selectionModel()->isRowSelected(row, {})) {
                            openNeighborLater(view, first);
                            return;
                        }
                    }
                });
                setSourceModel(entries);
                setDynamicSortFilter(true);
                setSortLocaleAware(true);
                setSortCaseSensitivity(Qt::CaseInsensitive);
                setSortRole(Qt::UserRole);
                sort(EntryModel::Title, Qt::AscendingOrder);
            }

            void setFilters(Filters filters)
            {
                if (!(m_filters == filters)) {
                    m_filters = filters;
                    const QScopedValueRollback setting(m_settingFilters, true);
                    invalidateFilter();
                }
            }

        protected:
            bool filterAcceptsRow(int sourceRow, const QModelIndex& sourceParent) const override
            {
                return !m_filters.active() || sourceParent.isValid()
                       || m_filters.matches(m_entries->entryFromIndex(m_entries->index(sourceRow, 0)));
            }

        private:
            EntryModel* const m_entries;
            Filters m_filters;
            bool m_settingFilters = false;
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
                // A parked model must rebuild before it is attached, even when the column is unchanged.
                if (m_dateColumn == column && active()) {
                    return;
                }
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

            void setFilters(Filters filters)
            {
                if (!(m_filters == filters)) {
                    m_filters = filters;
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
                const auto& times = m_entries->entryFromIndex(m_entries->index(row, 0))->timeInfo();
                if (m_dateColumn == EntryModel::Accessed) {
                    return times.lastAccessTime();
                }
                return m_dateColumn == EntryModel::Created ? times.creationTime() : times.lastModificationTime();
            }

            bool matchesFilters(int row) const
            {
                return !m_filters.active() || m_filters.matches(m_entries->entryFromIndex(m_entries->index(row, 0)));
            }

            void rebuild()
            {
                m_today = Clock::currentDateTime().date();
                const auto locale = dateLocale();
                const auto timeZone = QTimeZone::systemTimeZone();
                const auto unknownDate = EntryView::tr("Unknown date");
                const int count = sourceModel()->rowCount();
                QList<int> ordered;
                ordered.reserve(count);
                m_times.resize(count);
                m_rowForSource.fill(-1, count);
                for (int row = 0; row < count; ++row) {
                    if (!matchesFilters(row)) {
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
                    const auto date = m_times.at(row).toTimeZone(timeZone).date();
                    if (date != previousDate || m_rows.isEmpty()) {
                        const auto label = date.isValid() ? dateLabel(date, m_today, locale) : unknownDate;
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
                const auto includesColumn = [&first, &last](int column) {
                    return first.column() <= column && column <= last.column();
                };
                const bool valuesChanged = roles.isEmpty() || roles.contains(Qt::UserRole);
                const bool checkDate = valuesChanged && includesColumn(m_dateColumn);
                // Type detection can depend on custom attributes, which have no model column.
                const bool checkFilters = valuesChanged
                                          && (m_filters.type || (m_filters.attributes & (Favorite | Passkey))
                                              || ((m_filters.attributes & Has2fa) && includesColumn(EntryModel::Totp))
                                              || ((m_filters.attributes & Expired) && includesColumn(EntryModel::Expires))
                                              || ((m_filters.attributes & Weak)
                                                  && (includesColumn(EntryModel::Password)
                                                      || includesColumn(EntryModel::PasswordStrength))));
                if (last.row() >= m_rowForSource.size()) {
                    resetDates();
                    return;
                }
                if (checkDate || checkFilters) {
                    for (int row = first.row(); row <= last.row(); ++row) {
                        const bool wasShown = m_rowForSource.at(row) >= 0;
                        if ((checkFilters && matchesFilters(row) != wasShown)
                            || (wasShown && checkDate && m_times.at(row) != timestamp(row))) {
                            if (wasShown && !matchesFilters(row)
                                && m_view->selectionModel()->isRowSelected(m_rowForSource.at(row), {})) {
                                openNeighborLater(m_view, m_rowForSource.at(row));
                            }
                            resetDates();
                            return;
                        }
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
            Filters m_filters;
            int m_entryCount = 0;
            int m_dateColumn = EntryModel::Modified;
        };

        constexpr auto SplitProperty = "qaflSplit";
        constexpr auto SelectingProperty = "qaflSelecting";
        constexpr auto FoldersProperty = "qaflShowsFolders";

        bool onlyOneChosen(const EntryView* view)
        {
            const auto* model = view->selectionModel();
            if (!model) {
                return false;
            }
            const auto ranges = model->selection();
            return ranges.size() == 1 && ranges.first().height() == 1;
        }

        class CardDelegate : public QStyledItemDelegate
        {
        public:
            explicit CardDelegate(EntryView* view)
                : QStyledItemDelegate(view)
                , m_view(view)
            {
            }

            // The end of a row while the pointer is on it: copies the password without opening the item.
            QRect copyRect(const QModelIndex& index) const
            {
                const auto row = contentRect(m_view->visualRect(index), index);
                const int side = Metrics::s(30);
                const int end = Metrics::s(14);
                return QStyle::visualRect(m_view->layoutDirection(),
                                          row,
                                          {row.right() + 1 - end - side, row.top() + (row.height() - side) / 2, side, side});
            }

            QRect contentRect(const QRect& row, const QModelIndex& index) const
            {
                const int strip = isLetterHeader(index) ? Metrics::s(SectionHeight) : 0;
                return row.adjusted(0, strip, 0, 0);
            }

            void invalidateCache()
            {
                m_metaCache.clear();
                m_fontCacheValid = false;
                m_headerRowsValid = false;
            }

            QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex& index) const override
            {
                if (isSectionHeader(index)) {
                    return {0, Metrics::s(SectionHeight)};
                }
                const int strip = isLetterHeader(index) ? Metrics::s(SectionHeight) : 0;
                return {0, Metrics::listRowHeight() + strip};
            }

            bool letterHeadersEnabled() const
            {
                return m_view && m_view->property("qaflLetterHeaders").toBool();
            }

            bool isLetterHeader(const QModelIndex& index) const
            {
                if (!letterHeadersEnabled() || !index.isValid() || isSectionHeader(index)) {
                    return false;
                }
                const auto* model = index.model();
                if (!model) {
                    return false;
                }
                // sizeHint() runs for many rows on every layout. Work out which rows start a letter
                // group in one pass and answer from that, instead of reading two titles per call.
                watchModel(model);
                if (!m_headerRowsValid || m_headerRows.size() != model->rowCount()) {
                    rebuildHeaderRows(model);
                }
                const int row = index.row();
                return row >= 0 && row < m_headerRows.size() && m_headerRows.at(row);
            }

            void invalidateHeaderRows()
            {
                m_headerRowsValid = false;
            }

            // Drop the cached row facts for one entry only. A whole-cache flush on every
            // dataChanged made each edit or TOTP tick recompute every visible row.
            void forgetEntry(const QUuid& uuid)
            {
                m_metaCache.remove(uuid);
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

                ensureFontMetrics();

                const int rowInset = Metrics::s(RowInset);
                const int rowPadding = Metrics::s(RowPadding);
                const int iconSize = Metrics::listIconTileSize();
                const int textGap = Metrics::s(TextGap);
                const int indicatorSize = Metrics::s(IndicatorSize);
                const int indicatorGap = Metrics::s(IndicatorGap);
                const bool compact = Metrics::isCompact();

                painter->save();
                painter->setClipRect(rect, Qt::IntersectClip);
                if (isSectionHeader(index)) {
                    painter->setFont(m_sectionFont);
                    painter->setPen(QColor(tokens.textPlaceholder));
                    const int side = rowInset + rowPadding;
                    const auto heading = item.direction == Qt::RightToLeft ? item.text : item.text.toUpper();
                    painter->drawText(rect.adjusted(side, 0, -side, 0),
                                      QStyle::visualAlignment(item.direction, Qt::AlignLeading | Qt::AlignVCenter),
                                      heading);
                    painter->restore();
                    return;
                }

                const bool letterHeader = isLetterHeader(index);
                const int letterStrip = letterHeader ? Metrics::s(SectionHeight) : 0;
                const QRect contentRect(rect.x(), rect.y() + letterStrip, rect.width(), rect.height() - letterStrip);
                if (letterHeader) {
                    painter->setFont(m_letterFont);
                    painter->setPen(QColor(tokens.textSecondary));
                    const int inset = Metrics::s(Metrics::Space3);
                    const QRect stripRect = visual(
                        QRect(rect.left() + inset, rect.top(), rect.width() - inset * 2, letterStrip));
                    painter->drawText(stripRect,
                                      QStyle::visualAlignment(item.direction, Qt::AlignLeading | Qt::AlignVCenter),
                                      letterKeyForTitle(item.text));
                }

                const bool selected = item.state.testFlag(QStyle::State_Selected);
                const bool hovered = !selected && item.state.testFlag(QStyle::State_Enabled)
                                     && item.state.testFlag(QStyle::State_MouseOver);
                const bool selecting = m_view->property(SelectingProperty).toBool();
                const bool split = m_view->property(SplitProperty).toBool();
                const bool joined = selected && split && !selecting && onlyOneChosen(m_view);
                const bool rtl = item.direction == Qt::RightToLeft;
                const QRectF pill = QRectF(contentRect).adjusted(rowInset, 1, -rowInset, -1);
                if (item.backgroundBrush.style() != Qt::NoBrush) {
                    painter->fillRect(contentRect, item.backgroundBrush);
                }
                if (joined) {
                    drawJoinedRow(*painter, QRectF(contentRect), rtl);
                } else if (selected || hovered) {
                    painter->save();
                    painter->setRenderHint(QPainter::Antialiasing);
                    painter->setBrush(QColor(selected ? tokens.accentSelected : tokens.bgControl));
                    painter->setPen(isHighContrast() ? QPen(QColor(selected ? tokens.accent : tokens.borderStrong), 1.0)
                                                     : QPen(Qt::NoPen));
                    painter->drawRoundedRect(pill, Metrics::sf(RowRadius), Metrics::sf(RowRadius));
                    painter->restore();
                }

                const int boxSide = selecting ? Metrics::s(20) : 0;
                const int boxRoom = selecting ? boxSide + Metrics::s(Metrics::Space2) : 0;
                if (selecting) {
                    const QRect box = visual(QRect(rect.left() + rowInset + rowPadding,
                                                   contentRect.top() + (contentRect.height() - boxSide) / 2,
                                                   boxSide,
                                                   boxSide));
                    painter->save();
                    painter->setRenderHint(QPainter::Antialiasing);
                    painter->setPen(selected ? QPen(Qt::NoPen) : QPen(QColor(tokens.borderStrong), 1.5));
                    painter->setBrush(QColor(selected ? tokens.accent : tokens.bgSurface));
                    painter->drawRoundedRect(QRectF(box).adjusted(1, 1, -1, -1), Metrics::sf(6), Metrics::sf(6));
                    if (selected) {
                        icons()
                            ->icon(QStringLiteral("dialog-ok"), true, QColor(tokens.accentOn))
                            .paint(painter, box.adjusted(3, 3, -3, -3));
                    }
                    painter->restore();
                }

                const auto entry = m_view->entryFromIndex(index);
                const auto titleIcon = IconTheme::entryIconPixmap(entry, ::IconSize::Default, m_view, iconSize);
                if (!titleIcon.isNull()) {
                    const QRect iconRect = visual(QRect(rect.left() + rowInset + rowPadding + boxRoom,
                                                        contentRect.top() + (contentRect.height() - iconSize) / 2,
                                                        iconSize,
                                                        iconSize));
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

                const RowMeta meta = rowMetaFor(entry);
                int trailing = rect.right() + 1 - rowInset - rowPadding;
                const bool copies = item.state.testFlag(QStyle::State_MouseOver) && !selecting && entry
                                    && !entry->password().isEmpty();
                if (copies) {
                    const QRect button = copyRect(index);
                    const bool lit = button.contains(m_view->viewport()->mapFromGlobal(QCursor::pos()));
                    painter->save();
                    painter->setRenderHint(QPainter::Antialiasing);
                    if (lit) {
                        painter->setPen(Qt::NoPen);
                        painter->setBrush(QColor(tokens.bgControlHover));
                        painter->drawRoundedRect(button, Metrics::sf(9), Metrics::sf(9));
                    }
                    const int inset = (button.width() - Metrics::s(17)) / 2;
                    icons()
                        ->icon(QStringLiteral("password-copy"), true, QColor(lit ? tokens.textPrimary : tokens.textSecondary))
                        .paint(painter, button.adjusted(inset, inset, -inset, -inset));
                    painter->restore();
                    trailing = rect.right() + 1 - Metrics::s(14) - button.width() - indicatorGap;
                }
                if (meta.hasSafetyWarning && !copies) {
                    trailing -= indicatorSize;
                    const QRect warning(trailing,
                                        contentRect.top() + (contentRect.height() - indicatorSize) / 2,
                                        indicatorSize,
                                        indicatorSize);
                    icons()->icon(QStringLiteral("shield-alert"), true, QColor(tokens.warningIcon))
                        .paint(painter, visual(warning));
                    trailing -= indicatorGap;
                }
                for (const auto column : {EntryModel::Totp, EntryModel::Paperclip}) {
                    const auto icon = index.siblingAtColumn(column).data(Qt::DecorationRole).value<QIcon>();
                    if (!icon.isNull() && !copies) {
                        trailing -= indicatorSize;
                        icon.paint(painter,
                                   visual(QRect(trailing,
                                                contentRect.top() + (contentRect.height() - indicatorSize) / 2,
                                                indicatorSize,
                                                indicatorSize)));
                        trailing -= indicatorGap;
                    }
                }

                // Both strings come from the proxy, including the existing username masking.
                const QString shownUsername = index.siblingAtColumn(EntryModel::Username).data(Qt::DisplayRole).toString();
                const QString& rawUsername = shownUsername.isEmpty() ? meta.kind : shownUsername;
                // The folder is news only in the results of a search that the user typed.
                const QString rawGroup =
                    m_view->property(FoldersProperty).toBool()
                        ? index.siblingAtColumn(EntryModel::ParentGroup).data(Qt::DisplayRole).toString()
                        : QString();

                // An item with no title shows the word "Untitled" in the secondary colour, like Home,
                // Quick Access and the details card, instead of an empty line above the username.
                const bool untitled = item.text.trimmed().isEmpty();
                const QString titleText =
                    untitled ? QCoreApplication::translate("Qafl::Home", "Untitled") : item.text;

                auto titleFont = selected ? m_titleSelectedFont : m_titleFont;
                const bool strikeOut = index.data(Qt::FontRole).value<QFont>().strikeOut();
                if (strikeOut) {
                    titleFont.setStrikeOut(true);
                }
                const QFontMetrics& titleMetrics = selected ? m_titleSelectedMetrics : m_titleMetrics;
                const QFontMetrics& subtitleMetrics = m_subtitleMetrics;

                const int leading = rect.left() + rowInset + rowPadding + boxRoom + iconSize + textGap;
                const int width = (std::max)(0, trailing - leading);
                const bool hasSubtitle = !rawUsername.isEmpty() || !rawGroup.isEmpty();
                const bool singleLineCompact =
                    compact && (contentRect.height() < titleMetrics.height() + subtitleMetrics.height() + 4);
                const auto alignment = QStyle::visualAlignment(item.direction, Qt::AlignLeading | Qt::AlignVCenter);
                const auto foreground = index.data(Qt::ForegroundRole).value<QColor>();
                const int starSize = Metrics::s(12);
                const int starGap = Metrics::s(6);

                if (singleLineCompact) {
                    const int top = contentRect.y() + (contentRect.height() - titleMetrics.height()) / 2;
                    const bool favorite = meta.isFavorite && width >= starSize + starGap;
                    const int titleMaxWidth = favorite ? width - starSize - starGap : width;
                    const QString elidedTitle = titleMetrics.elidedText(titleText, Qt::ElideRight, titleMaxWidth);
                    const int titleAdvance = titleMetrics.horizontalAdvance(elidedTitle);
                    painter->setFont(titleFont);
                    painter->setPen(untitled ? QColor(selected ? tokens.textSelectedSecondary : tokens.textSecondary)
                                             : (foreground.isValid() ? foreground : QColor(tokens.textPrimary)));
                    painter->drawText(visual(QRect(leading, top, titleMaxWidth, titleMetrics.height())),
                                      alignment | Qt::TextSingleLine,
                                      isolated(elidedTitle));
                    int cursor = leading + titleAdvance;
                    if (favorite) {
                        cursor += starGap;
                        IconTheme::favoriteStar(true).paint(painter,
                                                           visual(QRect(cursor,
                                                                        top + (titleMetrics.height() - starSize) / 2,
                                                                        starSize,
                                                                        starSize)));
                        cursor += starSize;
                    }
                    if (hasSubtitle) {
                        const int subGap = Metrics::s(8);
                        const int subWidth = trailing - (cursor + subGap);
                        if (subWidth >= Metrics::s(48)) {
                            const QString subRaw = !rawUsername.isEmpty() ? rawUsername : rawGroup;
                            painter->setFont(m_subtitleFont);
                            painter->setPen(QColor(selected ? tokens.textSelectedSecondary : tokens.textSecondary));
                            painter->drawText(visual(QRect(cursor + subGap,
                                                           contentRect.y() + (contentRect.height() - subtitleMetrics.height()) / 2,
                                                           subWidth,
                                                           subtitleMetrics.height())),
                                              alignment | Qt::TextSingleLine,
                                              elideAndIsolate(subRaw, subtitleMetrics, subWidth));
                        }
                    }
                } else {
                    const int subtitleHeight = hasSubtitle ? subtitleMetrics.height() : 0;
                    const int top = contentRect.y() + (contentRect.height() - titleMetrics.height() - subtitleHeight) / 2;
                    painter->setFont(titleFont);
                    painter->setPen(untitled ? QColor(selected ? tokens.textSelectedSecondary : tokens.textSecondary)
                                             : (foreground.isValid() ? foreground : QColor(tokens.textPrimary)));
                    const bool favorite = meta.isFavorite && width >= starSize + starGap;
                    const int titleWidth = favorite ? width - starSize - starGap : width;
                    const auto title = titleMetrics.elidedText(titleText, Qt::ElideRight, titleWidth);
                    painter->drawText(visual(QRect(leading, top, titleWidth, titleMetrics.height())),
                                      alignment | Qt::TextSingleLine,
                                      isolated(title));
                    if (favorite) {
                        const int starLeading = leading + titleMetrics.horizontalAdvance(title) + starGap;
                        IconTheme::favoriteStar(true).paint(painter,
                                                           visual(QRect(starLeading,
                                                                        top + (titleMetrics.height() - starSize) / 2,
                                                                        starSize,
                                                                        starSize)));
                    }
                    if (hasSubtitle) {
                        painter->setFont(m_subtitleFont);
                        painter->setPen(QColor(selected ? tokens.textSelectedSecondary : tokens.textSecondary));
                        QString displaySub;
                        if (!rawUsername.isEmpty() && !rawGroup.isEmpty()) {
                            const QString sep = QStringLiteral(" · ");
                            const int sepW = subtitleMetrics.horizontalAdvance(sep);
                            const int groupW = (std::min)(subtitleMetrics.horizontalAdvance(rawGroup), width / 3);
                            const int userW = (std::max)(0, width - sepW - groupW);
                            if (userW > 0) {
                                displaySub = elideAndIsolate(rawUsername, subtitleMetrics, userW) + sep
                                             + elideAndIsolate(rawGroup, subtitleMetrics, groupW);
                            } else {
                                displaySub = elideAndIsolate(rawUsername, subtitleMetrics, width);
                            }
                        } else {
                            displaySub =
                                elideAndIsolate(!rawUsername.isEmpty() ? rawUsername : rawGroup, subtitleMetrics, width);
                        }
                        painter->drawText(visual(QRect(leading, top + titleMetrics.height(), width, subtitleHeight)),
                                          alignment | Qt::TextSingleLine,
                                          displaySub);
                    }
                }

                if (Painter::shouldDrawFocusRing(&item)) {
                    Painter::drawFocusRing(*painter, pill, RowRadius);
                }
                painter->restore();
            }

        private:
            // The chosen row while its item is open beside it: the same surface and edge as the item's sheet,
            // round where it starts and open where it runs into the sheet.
            static void drawJoinedRow(QPainter& painter, const QRectF& row, bool rtl)
            {
                const auto tokens = current();
                const qreal line = isHighContrast() ? 1.5 : 1.0;
                const qreal radius = Metrics::sf(Metrics::RadiusJoinedRow);
                const qreal start = Metrics::sf(RowInset);
                const QRectF body = row.adjusted(rtl ? -radius : start, 0, rtl ? -start : radius, 0)
                                        .adjusted(line / 2.0, line / 2.0, -line / 2.0, -line / 2.0);
                QPainterPath shape;
                shape.addRoundedRect(body, radius, radius);
                painter.save();
                painter.setRenderHint(QPainter::Antialiasing);
                // What reaches past the row is cut off by the row's own clip, so the end is straight and open.
                painter.fillPath(shape, QColor(tokens.bgSurface));
                painter.strokePath(shape,
                                   QPen(QColor(isHighContrast() ? tokens.borderStrong : tokens.borderSubtle), line));
                painter.restore();
            }

            struct RowMeta
            {
                bool isFavorite = false;
                bool hasSafetyWarning = false;
                QString kind; // of an item that is not a login
            };

            RowMeta rowMetaFor(const Entry* entry) const
            {
                if (!entry) {
                    return {};
                }
                const auto* safety = Watchtower::Analysis::cachedReport(entry->database());
                if (m_lastSafetyReport != safety) {
                    m_lastSafetyReport = safety;
                    m_metaCache.clear();
                }
                const auto it = m_metaCache.constFind(entry->uuid());
                if (it != m_metaCache.cend()) {
                    return it.value();
                }
                RowMeta meta;
                meta.isFavorite = Layout::isFavorite(entry);
                if (const auto& type = NewItem::detectType(entry); QLatin1String(type.id) != QLatin1String("login")) {
                    meta.kind = NewItem::typeName(type);
                }
                meta.hasSafetyWarning = safety && safety->affectedEntries.contains(entry->uuid());
                m_metaCache.insert(entry->uuid(), meta);
                return meta;
            }

            void ensureFontMetrics() const
            {
                const auto appFont = QApplication::font();
                const int zoom = Settings::uiZoomPercent();
                if (m_fontCacheValid && m_cachedZoom == zoom && m_cachedAppFont == appFont) {
                    return;
                }
                m_cachedAppFont = appFont;
                m_cachedZoom = zoom;
                m_titleFont = Type::listTitle();
                m_titleSelectedFont = Type::listTitleSelected();
                m_subtitleFont = Type::listSecondary();
                m_sectionFont = Type::listSection();
                m_letterFont = Type::captionStrong();
                m_titleMetrics = QFontMetrics(m_titleFont);
                m_titleSelectedMetrics = QFontMetrics(m_titleSelectedFont);
                m_subtitleMetrics = QFontMetrics(m_subtitleFont);
                m_fontCacheValid = true;
            }

            EntryView* const m_view;
            mutable QHash<QUuid, RowMeta> m_metaCache;
            mutable QVector<bool> m_headerRows;
            mutable bool m_headerRowsValid = false;
            mutable QPointer<const QAbstractItemModel> m_watchedModel;

            void watchModel(const QAbstractItemModel* model) const
            {
                if (m_watchedModel == model) {
                    return;
                }
                if (m_watchedModel) {
                    QObject::disconnect(m_watchedModel, nullptr, this, nullptr);
                }
                m_watchedModel = model;
                m_headerRowsValid = false;
                auto* self = const_cast<CardDelegate*>(this);
                const auto drop = [self] { self->m_headerRowsValid = false; };
                connect(model, &QAbstractItemModel::modelReset, self, drop);
                connect(model, &QAbstractItemModel::layoutChanged, self, drop);
                connect(model, &QAbstractItemModel::rowsInserted, self, drop);
                connect(model, &QAbstractItemModel::rowsRemoved, self, drop);
                connect(model, &QAbstractItemModel::rowsMoved, self, drop);
                connect(model,
                        &QAbstractItemModel::dataChanged,
                        self,
                        [self](const QModelIndex&, const QModelIndex&, const QList<int>& roles) {
                            if (roles.isEmpty() || roles.contains(Qt::DisplayRole)) {
                                self->m_headerRowsValid = false;
                            }
                        });
            }

            void rebuildHeaderRows(const QAbstractItemModel* model) const
            {
                const int rows = model->rowCount();
                m_headerRows.resize(rows);
                QString previousKey;
                bool havePrevious = false;
                for (int row = 0; row < rows; ++row) {
                    const auto idx = model->index(row, EntryModel::Title);
                    if (isSectionHeader(idx)) {
                        m_headerRows[row] = false;
                        havePrevious = false;
                        continue;
                    }
                    const QString key = letterKeyForTitle(idx.data(Qt::DisplayRole).toString());
                    m_headerRows[row] = !havePrevious || key != previousKey;
                    previousKey = key;
                    havePrevious = true;
                }
                m_headerRowsValid = true;
            }
            mutable const void* m_lastSafetyReport = nullptr;
            mutable QFont m_cachedAppFont;
            mutable int m_cachedZoom = 0;
            mutable bool m_fontCacheValid = false;
            mutable QFont m_titleFont;
            mutable QFont m_titleSelectedFont;
            mutable QFont m_subtitleFont;
            mutable QFont m_sectionFont;
            mutable QFont m_letterFont;
            mutable QFontMetrics m_titleMetrics{QFont()};
            mutable QFontMetrics m_titleSelectedMetrics{QFont()};
            mutable QFontMetrics m_subtitleMetrics{QFont()};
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
                m_view->viewport()->installEventFilter(this);
                installThemeRefresh(m_view, [this] {
                    applyBackground();
                    m_delegate->invalidateCache();
                    if (isActive() && m_refreshSortIcons) {
                        m_refreshSortIcons();
                    }
                    m_view->viewport()->update();
                });
                const auto refreshMetrics = [this] {
                    m_delegate->invalidateCache();
                    if (m_sortBar) {
                        m_sortBar->setFixedHeight(Metrics::s(SortBarHeight));
                    }
                    if (m_sortButton) {
                        m_sortButton->setFixedSize(Metrics::s(32), Metrics::s(32));
                    }
                    if (m_selectButton) {
                        m_selectButton->setFixedSize(Metrics::s(32), Metrics::s(32));
                    }
                    if (m_titleButton) {
                        m_titleButton->updateGeometry();
                    }
                    m_view->doItemsLayout();
                    m_view->viewport()->update();
                };
                connect(&Settings::changes(), &Settings::Changes::uiZoomChanged, this, refreshMetrics);
                connect(&Settings::changes(), &Settings::Changes::densityChanged, this, refreshMetrics);
                connect(&Settings::changes(), &Settings::Changes::accessibilityChanged, this, [this] {
                    m_view->viewport()->update();
                });
                const auto clearMeta = [this] {
                    m_delegate->invalidateCache();
                    m_typeFilterDirty = true;
                };
                connect(m_entries,
                        &QAbstractItemModel::dataChanged,
                        this,
                        [this](const QModelIndex& topLeft, const QModelIndex& bottomRight) {
                            for (int row = qMax(0, topLeft.row()); row <= bottomRight.row(); ++row) {
                                if (const auto* entry = m_entries->entryFromIndex(m_entries->index(row, 0))) {
                                    m_delegate->forgetEntry(entry->uuid());
                                }
                            }
                            m_delegate->invalidateHeaderRows();
                            m_typeFilterDirty = true;
                        });
                connect(m_entries, &QAbstractItemModel::modelReset, this, clearMeta);
                connect(m_entries, &QAbstractItemModel::rowsInserted, this, clearMeta);
                connect(m_entries, &QAbstractItemModel::rowsRemoved, this, clearMeta);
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

            QString emptyFilterText() const
            {
                if (m_filters.type) {
                    return QCoreApplication::translate("Qafl::EmptyState", "No items of this type");
                }
                switch (m_filters.attributes) {
                case 0:
                    return {};
                case Favorite:
                    return Layout::emptySearchText(Layout::favoritesQuery(), {});
                case Passkey:
                    return Layout::emptySearchText(Shell::passkeysQuery(), {});
                case Has2fa:
                    return Layout::emptySearchText(Shell::codesQuery(), {});
                default:
                    return EntryView::tr("Nothing here fits what you chose to show.");
                }
            }

            const NewItem::TypeInfo* typeFilter() const
            {
                return m_filters.type;
            }

            void setSplit(bool split)
            {
                m_view->setProperty(SplitProperty, split);
                applyBackground();
                m_view->viewport()->update();
            }

            QRect joinedRow() const
            {
                if (!m_active || !m_view->property(SplitProperty).toBool()
                    || m_view->property(SelectingProperty).toBool() || !onlyOneChosen(m_view)) {
                    return {};
                }
                const QModelIndex index = m_view->selectionModel()->selection().first().topLeft();
                const auto row = m_view->visualRect(index.siblingAtColumn(EntryModel::Title));
                return m_delegate->contentRect(row, index).intersected(m_view->viewport()->rect());
            }

            bool isSelecting() const
            {
                return m_view->property(SelectingProperty).toBool();
            }

            void setSelecting(bool selecting)
            {
                if (selecting == isSelecting()) {
                    return;
                }
                if (m_selectButton) {
                    m_selectButton->setChecked(selecting);
                }
                m_view->setProperty(SelectingProperty, selecting);
                if (selecting) {
                    m_view->setFocus(Qt::OtherFocusReason);
                } else if (!onlyOneChosen(m_view)) {
                    m_view->setCurrentEntry(m_view->entryFromIndex(m_view->currentIndex()));
                }
                m_view->setSelectionMode(selecting ? QAbstractItemView::MultiSelection
                                                   : QAbstractItemView::ExtendedSelection);
                refreshSelectButton();
                m_view->viewport()->update();
                emit m_view->entrySelectionChanged(m_view->currentEntry());
            }

            void setFilters(Filters filters)
            {
                if (m_filters == filters) {
                    return;
                }
                const EntrySelection selection(m_view);
                m_filters = filters;
                m_typeProxy->setFilters(filters);
                m_dates->setFilters(filters);
                applySort();
                selection.restore(m_view);
                rebuildFilterChips();
                updateHeaderTitle();
            }

            void addSortMenu(QToolButton* button)
            {
                // D1: icon-only ghost sort button; the current sort is in its
                // "Sort: Title (A–Z)" tooltip/accessible name.
                // The menu is opened by hand so Qt's own menu indicator never appears.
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
                addChoice(EntryView::tr("Recently used"),
                          CardSort::Used);
                const auto refreshIcons = [button, this] {
                    button->setIcon(icons()->icon(QStringLiteral("arrow-up-down"), true, QColor(current().textSecondary)));
                    refreshSelectButton();
                    rebuildFilterChips();
                };
                refreshIcons();
                const auto updateButton = [button, actions] {
                    const int sort = int(Settings::cardSort());
                    for (auto action : actions->actions()) {
                        action->setChecked(action->data().toInt() == sort);
                        if (action->isChecked()) {
                            const auto accessible = EntryView::tr("Sort") + QStringLiteral(": ") + action->text();
                            button->setAccessibleName(accessible);
                            button->setToolTip(accessible);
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
                connect(button, &QToolButton::clicked, button, [menu, updateButton, button] {
                    updateButton();
                    auto anchor = button->rect().bottomLeft();
                    if (button->isRightToLeft()) {
                        anchor = button->rect().bottomRight() - QPoint(menu->sizeHint().width(), 0);
                    }
                    menu->popup(button->mapToGlobal(anchor));
                });
            }

            // The list's own head stands above the list only, so the item's sheet starts at the top of the page.
            void addHead(QSplitter* splitter)
            {
                m_database = findDatabaseWidget(m_view);
                auto* host = new QWidget;
                host->setObjectName(QStringLiteral("qaflListColumn"));
                auto* column = new QVBoxLayout(host);
                column->setContentsMargins(0, 0, 0, 0);
                column->setSpacing(0);
                splitter->replaceWidget(splitter->indexOf(m_view), host);
                splitter->setStretchFactor(splitter->indexOf(host), 100);
                m_sortBar = new QWidget(host);
                m_sortBar->setObjectName(QStringLiteral("qaflCardSortBar"));
                m_sortBar->setFixedHeight(Metrics::s(SortBarHeight));
                auto row = new QHBoxLayout(m_sortBar);
                row->setContentsMargins(Metrics::margins(6, 0));
                row->setSpacing(Metrics::s(2));

                auto button = new QToolButton(m_sortBar);
                button->setObjectName(QStringLiteral("qaflCardSort"));
                button->setAutoRaise(true);
                button->setToolButtonStyle(Qt::ToolButtonIconOnly);
                button->setIconSize(Metrics::size(15, 15));
                button->setFixedSize(Metrics::s(32), Metrics::s(32));
                button->setFocusPolicy(Qt::StrongFocus);
                Type::apply(button, Type::controlLabel);

                m_titleButton = new TitleButton(m_sortBar);
                m_titleButton->setObjectName(QStringLiteral("qaflTypeFilter"));

                m_typeFilterMenu = new QMenu(m_titleButton);
                m_typeFilterMenu->setObjectName(QStringLiteral("qaflTypeFilterMenu"));
                m_typeFilterGroup = new QActionGroup(m_typeFilterMenu);
                m_typeFilterGroup->setExclusive(true);
                connect(m_typeFilterMenu, &QMenu::aboutToShow, this, [this] {
                    if (m_typeFilterDirty) {
                        rebuildTypeFilterMenu();
                        m_typeFilterDirty = false;
                    }
                });
                connect(m_typeFilterGroup, &QActionGroup::triggered, this, [this](QAction* action) {
                    const QString id = action->data().toString();
                    setFilters(id.isEmpty() ? Filters{} : Filters{NewItem::findType(id), m_filters.attributes});
                    m_typeFilterDirty = true;
                });
                connect(m_titleButton, &QToolButton::clicked, this, [this] {
                    if (m_typeFilterDirty) {
                        rebuildTypeFilterMenu();
                        m_typeFilterDirty = false;
                    }
                    auto anchor = m_titleButton->rect().bottomLeft();
                    if (m_titleButton->isRightToLeft()) {
                        anchor = m_titleButton->rect().bottomRight() - QPoint(m_typeFilterMenu->sizeHint().width(), 0);
                    }
                    m_typeFilterMenu->popup(m_titleButton->mapToGlobal(anchor));
                });

                addSortMenu(button);
                m_selectButton = new QToolButton(m_sortBar);
                m_selectButton->setObjectName(QStringLiteral("qaflSelectSeveral"));
                m_selectButton->setAutoRaise(true);
                m_selectButton->setCheckable(true);
                m_selectButton->setIconSize(Metrics::size(16, 16));
                m_selectButton->setFixedSize(Metrics::s(32), Metrics::s(32));
                m_selectButton->setFocusPolicy(Qt::StrongFocus);
                connect(m_selectButton, &QToolButton::clicked, this, [this](bool on) { setSelecting(on); });
                refreshSelectButton();

                row->addWidget(m_titleButton, 1);
                row->addWidget(button);
                row->addWidget(m_selectButton);
                m_chips = new QWidget(host);
                m_chips->setObjectName(QStringLiteral("qaflFilterChips"));
                m_chipLayout = new QGridLayout(m_chips);
                m_chipLayout->setContentsMargins(
                    Metrics::s(Metrics::Space3), 0, Metrics::s(Metrics::Space3), Metrics::s(Metrics::Space1));
                m_chipLayout->setSpacing(Metrics::s(Metrics::Space1));
                column->addWidget(m_sortBar);
                column->addWidget(m_chips);
                column->addWidget(m_view, 1);
                m_view->show();
                m_chips->hide();
                m_sortBar->show();
                m_sortButton = button;
                m_sortButton->setVisible(m_active);
                auto* countUpdate = new QTimer(this);
                countUpdate->setSingleShot(true);
                connect(countUpdate, &QTimer::timeout, this, &CardList::updateHeaderTitle);
                for (auto* model : QList<QAbstractItemModel*>{m_entries, m_typeProxy, m_dates}) {
                    const auto schedule = [countUpdate] { countUpdate->start(0); };
                    connect(model, &QAbstractItemModel::rowsInserted, this, schedule);
                    connect(model, &QAbstractItemModel::rowsRemoved, this, schedule);
                    connect(model, &QAbstractItemModel::modelReset, this, schedule);
                    connect(model, &QAbstractItemModel::dataChanged, this, schedule);
                }

                followVault();
                syncHeader();
            }

            // A folder, a search or a lock starts the list afresh: the chips go and the title follows.
            void followVault()
            {
                if (!m_database) {
                    return;
                }
                connect(m_database, &DatabaseWidget::groupChanged, this, [this] {
                    if (m_lastWasSearch || m_database->currentGroup() != m_lastGroup.data()) {
                        setFilters({});
                    }
                    syncHeader();
                });
                connect(m_database, &DatabaseWidget::listModeActivated, this, [this] {
                    if (m_lastWasSearch) {
                        setFilters({});
                    }
                    syncHeader();
                }, Qt::QueuedConnection);
                connect(m_database, &DatabaseWidget::searchModeActivated, this, [this] {
                    const QString query = m_database->getCurrentSearch();
                    if (!m_lastWasSearch || query != m_lastSearch) {
                        setFilters({});
                    }
                    syncHeader();
                });
                connect(m_database, &DatabaseWidget::databaseLocked, this, [this] {
                    setFilters({});
                    syncHeader();
                });
                connect(m_database, &DatabaseWidget::databaseReplaced, this, [this] {
                    setFilters({});
                    syncHeader();
                });
                connect(m_database, &DatabaseWidget::currentModeChanged, this, &CardList::syncHeader);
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
                    m_sortButton->setVisible(cards);
                    m_selectButton->setVisible(cards);
                }
                setSelecting(false);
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
                    m_filters = {};
                    m_typeProxy->setFilters({});
                    m_dates->setFilters({});
                    if (datesActive()) {
                        switchModel(m_columns);
                        m_dates->park();
                    } else if (m_view->model() != m_columns) {
                        switchModel(m_columns);
                    }
                    rebuildFilterChips();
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
                syncHeader();
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (watched == m_view->viewport()) {
                    return m_active && copyFromRow(event);
                }
                if (watched == m_view && event->type() == QEvent::KeyPress && isSelecting()
                    && static_cast<QKeyEvent*>(event)->key() == Qt::Key_Escape) {
                    setSelecting(false);
                    return true;
                }
                if (watched == m_view && event->type() == QEvent::KeyPress && m_active && m_filters.active() && !datesActive()) {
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
                if (isActive() && watched == m_sortBar && event->type() == QEvent::LanguageChange) {
                    syncHeader();
                }
                return QObject::eventFilter(watched, event);
            }

        private:
            // The copy button at the end of the row under the pointer. The press never reaches the list, so the
            // item that is open stays open.
            bool copyFromRow(QEvent* event)
            {
                const auto type = event->type();
                if (type != QEvent::MouseButtonPress && type != QEvent::MouseButtonRelease
                    && type != QEvent::MouseButtonDblClick && type != QEvent::MouseMove && type != QEvent::ToolTip) {
                    return false;
                }
                const auto position = type == QEvent::ToolTip ? static_cast<QHelpEvent*>(event)->pos()
                                                              : static_cast<QMouseEvent*>(event)->position().toPoint();
                const auto index = isSelecting() ? QModelIndex() : m_view->indexAt(position);
                auto* entry = index.isValid() && !isSectionHeader(index) ? m_view->entryFromIndex(index) : nullptr;
                const bool on = entry && !entry->password().isEmpty() && m_delegate->copyRect(index).contains(position);
                if (type == QEvent::MouseMove) {
                    if (on != m_overCopy) {
                        m_overCopy = on;
                        m_view->viewport()->setCursor(on ? Qt::PointingHandCursor : Qt::ArrowCursor);
                        m_view->viewport()->update();
                    }
                    return false;
                }
                if (!on) {
                    return false;
                }
                if (type == QEvent::ToolTip) {
                    QToolTip::showText(static_cast<QHelpEvent*>(event)->globalPos(), EntryView::tr("Copy password"), m_view);
                } else if (type == QEvent::MouseButtonRelease
                           && static_cast<QMouseEvent*>(event)->button() == Qt::LeftButton && m_database) {
                    m_database->setClipboardTextAndMinimize(entry->resolveMultiplePlaceholders(entry->password()));
                    Motion::showCopiedToast(m_view->window(), Motion::CopiedField::Password);
                }
                return true;
            }

            void refreshSelectButton()
            {
                if (!m_selectButton) {
                    return;
                }
                const bool on = m_selectButton->isChecked();
                const auto text = on ? EntryView::tr("Stop selecting") : EntryView::tr("Select several");
                m_selectButton->setToolTip(text);
                m_selectButton->setAccessibleName(text);
                m_selectButton->setIcon(icons()->icon(
                    QStringLiteral("select"), true, QColor(on ? current().accent : current().textSecondary)));
            }

            void updateLetterHeaders()
            {
                bool enabled = m_active && Settings::cardSort() == CardSort::Title && !datesActive();
                if (enabled && m_database) {
                    if (m_database->isSearchActive()) {
                        const QString query = m_database->getCurrentSearch().trimmed();
                        if (!query.isEmpty() && !Layout::isSidebarQuery(query)) {
                            enabled = false;
                        }
                    }
                }
                if (m_view->property("qaflLetterHeaders").toBool() != enabled) {
                    m_view->setProperty("qaflLetterHeaders", enabled);
                }
                if (m_active) {
                    // Rows are all one height unless letter strips or date headings are shown.
                    // Uniform heights let the view skip a sizeHint call per row on every layout.
                    m_view->setUniformRowHeights(!enabled && !datesActive());
                }
                m_view->doItemsLayout();
            }

            void syncHeader()
            {
                if (!m_sortBar || !m_database) {
                    return;
                }
                const bool inSearch = m_database->isSearchActive();
                const QString query = inSearch ? m_database->getCurrentSearch() : QString();
                auto* group = m_database->currentGroup();
                if (inSearch != m_lastWasSearch || query != m_lastSearch || group != m_lastGroup || m_database->isLocked()) {
                    setSelecting(false);
                }
                m_lastWasSearch = inSearch;
                m_lastSearch = query;
                m_lastGroup = group;

                m_titleButton->setEnabled(m_active);
                m_view->setProperty(FoldersProperty, inSearch && !Layout::isSidebarQuery(query.trimmed()));
                updateHeaderTitle();
                updateLetterHeaders();
            }

            void updateHeaderTitle()
            {
                if (!m_titleButton || !m_database) {
                    return;
                }
                const bool searching = m_database->isSearchActive();
                const auto query = searching ? m_database->getCurrentSearch() : QString();
                auto scope = Shell::sidebarSearchTitle(query);
                if (scope.isEmpty() && searching) {
                    scope = savedQueryName(query);
                }
                if (scope.isEmpty() && searching) {
                    for (const auto* name : {"qaflSavedSearches", "tagView", "qaflClassicSearches"}) {
                        const auto* list = m_database->findChild<QListView*>(QLatin1String(name));
                        if (list && !list->isHidden() && list->selectionModel()) {
                            QStringList queries;
                            QStringList labels;
                            for (const auto& index : list->selectionModel()->selectedIndexes()) {
                                if (!list->isRowHidden(index.row())) {
                                    queries.append(index.data(Qt::UserRole).toString());
                                    labels.append(index.data(Qt::DisplayRole).toString());
                                }
                            }
                            if (!labels.isEmpty() && queries.join(u' ') == query) {
                                scope = labels.join(QStringLiteral(", "));
                                break;
                            }
                        }
                    }
                }
                if (scope.isEmpty()) {
                    const auto* folder = m_database->currentGroup();
                    scope = searching ? EntryView::tr("Search results")
                                      : (folder ? folder->name() : EntryView::tr("All items"));
                }
                m_titleButton->setTitle(scope, formatNumber(entryCount(m_view)));
            }

            void rebuildFilterChips()
            {
                if (!m_chips) {
                    return;
                }
                while (auto* item = m_chipLayout->takeAt(0)) {
                    auto* chip = item->widget();
                    chip->hide();
                    chip->setObjectName(QString());
                    chip->deleteLater();
                    delete item;
                }
                const auto addChip = [this](const QString& label, const QString& id, Filters replacement) {
                    auto* chip = new QToolButton(m_chips);
                    chip->setObjectName(QStringLiteral("qaflFilterChip_") + id);
                    chip->setProperty("qaflFilterChip", true);
                    chip->setText(EntryView::tr("%1 ×").arg(label));
                    chip->setAccessibleName(EntryView::tr("Remove filter %1").arg(label));
                    chip->setFocusPolicy(Qt::StrongFocus);
                    chip->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
                    Type::apply(chip, Type::caption);
                    const int position = m_chipLayout->count();
                    m_chipLayout->addWidget(chip, position / 2, position % 2, Qt::AlignLeading);
                    chip->show();
                    connect(chip, &QToolButton::clicked, this, [this, replacement] {
                        m_titleButton->setFocus(Qt::OtherFocusReason);
                        setFilters(replacement);
                    });
                };
                if (m_filters.type) {
                    addChip(NewItem::typeName(*m_filters.type), QStringLiteral("type"), {nullptr, m_filters.attributes});
                }
                for (const auto& option : attributeFilters) {
                    if (m_filters.attributes & option.flag) {
                        addChip(EntryView::tr(option.label), QLatin1String(option.id),
                                {m_filters.type, m_filters.attributes & ~unsigned(option.flag)});
                    }
                }
                m_chips->setVisible(m_active && m_filters.active());
            }

            void rebuildTypeFilterMenu()
            {
                if (!m_typeFilterMenu || !m_typeFilterGroup) {
                    return;
                }
                m_typeFilterMenu->clear();
                if (m_titleButton) {
                    m_typeFilterMenu->setLayoutDirection(m_titleButton->layoutDirection());
                }

                auto* allAction = m_typeFilterMenu->addAction(icons()->icon("list"), EntryView::tr("Everything here"));
                allAction->setObjectName(QStringLiteral("qaflTypeFilterAction_all"));
                allAction->setCheckable(true);
                allAction->setChecked(!m_filters.active());
                allAction->setData(QString());
                m_typeFilterGroup->addAction(allAction);
                addAttributeAction(attributeFilters[0]); // favorites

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
                    if (count <= 0 && m_filters.type != &types[i]) {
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
                    action->setChecked(m_filters.type == &types[i]);
                    action->setData(QString::fromLatin1(types[i].id));
                    m_typeFilterGroup->addAction(action);
                }
                m_typeFilterMenu->addSeparator();
                for (const auto& option : attributeFilters) {
                    if (option.flag != Favorite) {
                        addAttributeAction(option);
                    }
                }
                addQueryMenus();
            }

            void addAttributeAction(const FilterOption& option)
            {
                auto* action =
                    m_typeFilterMenu->addAction(icons()->icon(QLatin1String(option.icon)), EntryView::tr(option.label));
                action->setObjectName(QStringLiteral("qaflAttributeFilter_") + QLatin1String(option.id));
                action->setCheckable(true);
                action->setChecked(m_filters.attributes & option.flag);
                connect(action, &QAction::triggered, this, [this, flag = option.flag](bool enabled) {
                    const unsigned flags =
                        enabled ? m_filters.attributes | flag : m_filters.attributes & ~unsigned(flag);
                    setFilters({m_filters.type, flags});
                    m_typeFilterDirty = true;
                });
            }

            // Tags and the searches saved in the vault, each a menu of its own while there are any.
            void addQueryMenus()
            {
                if (!m_database) {
                    return;
                }
                const auto current = m_database->getCurrentSearch();
                const auto fill = [&](const char* listName, const QString& title, const char* menuName, const char* icon) {
                    QMenu* menu = nullptr;
                    const auto* list = m_database->findChild<QListView*>(QLatin1String(listName));
                    const auto* model = list ? list->model() : nullptr;
                    for (int row = 0; model && row < model->rowCount(); ++row) {
                        const auto index = model->index(row, 0);
                        const auto query = index.data(Qt::UserRole).toString();
                        if (query.isEmpty() || list->isRowHidden(row)) {
                            continue;
                        }
                        if (!menu) {
                            m_typeFilterMenu->addSeparator();
                            menu = m_typeFilterMenu->addMenu(icons()->icon(QLatin1String(icon)), title);
                            menu->setObjectName(QLatin1String(menuName));
                        }
                        auto* action = menu->addAction(index.data(Qt::DisplayRole).toString());
                        action->setCheckable(true);
                        action->setChecked(query == current);
                        connect(action, &QAction::triggered, this, [this, query] {
                            setFilters({});
                            m_database->search(query);
                        });
                    }
                    return menu;
                };
                if (auto* tags = fill("tagView", EntryView::tr("By tag"), "qaflTagFilterMenu", "tag")) {
                    tags->addSeparator();
                    auto* keep = tags->addAction(EntryView::tr("Show tags in the sidebar"));
                    keep->setObjectName(QStringLiteral("qaflTagsInSidebar"));
                    keep->setCheckable(true);
                    keep->setChecked(Settings::sidebarTags());
                    connect(keep, &QAction::toggled, this, [](bool shown) { Settings::setSidebarTags(shown); });
                }
                fill("qaflSavedSearches", EntryView::tr("Saved searches"), "qaflSavedSearchMenu", "system-search");
            }

            QString savedQueryName(const QString& query) const
            {
                for (const auto* name : {"tagView", "qaflSavedSearches"}) {
                    const auto* list = m_database->findChild<QListView*>(QLatin1String(name));
                    const auto* model = list ? list->model() : nullptr;
                    for (int row = 0; model && row < model->rowCount(); ++row) {
                        const auto index = model->index(row, 0);
                        if (index.data(Qt::UserRole).toString() == query) {
                            return index.data(Qt::DisplayRole).toString();
                        }
                    }
                }
                return {};
            }

            void applyBackground()
            {
                if (!isActive()) {
                    m_view->setPalette(QPalette());
                    if (auto* vp = m_view->viewport()) {
                        vp->setPalette(QPalette());
                    }
                    return;
                }
                auto palette = m_view->palette();
                const auto colors = current();
                // Beside an open item the list stands on the window; alone it stands on the page's sheet.
                const bool onWindow = m_view->property(SplitProperty).toBool();
                palette.setColor(QPalette::All, QPalette::Base, QColor(onWindow ? colors.bgWindow : colors.bgSurface));
                palette.setColor(QPalette::All,
                                 QPalette::Window,
                                 QColor(m_active && !onWindow ? colors.bgSurface : colors.bgWindow));
                m_view->setPalette(palette);
                if (auto* vp = m_view->viewport()) {
                    vp->setPalette(palette);
                }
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
                    QAbstractProxyModel* target = m_filters.active() ? static_cast<QAbstractProxyModel*>(m_typeProxy)
                                                               : static_cast<QAbstractProxyModel*>(m_columns);
                    if (m_view->model() != target) {
                        switchModel(target);
                    }
                    if (wasDates) {
                        m_dates->park();
                    }
                    target->sort(EntryModel::Title, Qt::AscendingOrder);
                } else {
                    m_dates->setFilters(m_filters);
                    m_dates->setDateColumn(sort == CardSort::Created ? EntryModel::Created
                                           : sort == CardSort::Used  ? EntryModel::Accessed
                                                                     : EntryModel::Modified);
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
                // Letter-group strips make title-sort rows non-uniform.
                m_view->setUniformRowHeights(false);
                selection.restore(m_view);
                if (const auto index = m_view->currentIndex(); index.isValid()) {
                    m_view->selectionModel()->setCurrentIndex(index.siblingAtColumn(EntryModel::Title),
                                                              QItemSelectionModel::NoUpdate);
                }
                m_view->doItemsLayout();
                updateHeaderTitle();
                updateLetterHeaders();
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
            TitleButton* m_titleButton = nullptr;
            QToolButton* m_selectButton = nullptr;
            bool m_overCopy = false;
            QToolButton* m_sortButton = nullptr;
            QWidget* m_chips = nullptr;
            QGridLayout* m_chipLayout = nullptr;
            QMenu* m_typeFilterMenu = nullptr;
            QActionGroup* m_typeFilterGroup = nullptr;
            Filters m_filters;
            QPointer<Group> m_lastGroup;
            QString m_lastSearch;
            bool m_lastWasSearch = false;
            QAbstractItemDelegate* m_originalDelegate = nullptr;
            QByteArray m_defaultState;
            QByteArray m_listState;
            QByteArray m_searchState;
            bool m_active = false;
            bool m_initialSearch = false;
            bool m_typeFilterDirty = true;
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
        , m_nextValue(new QLabel(m_controls.cardsRow ? m_controls.cardsRow : m_controls.header->parentWidget()))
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
        SecretDots::install(m_value, 6, true);
        m_nextValue->setObjectName(QStringLiteral("qaflTotpNext"));
        m_nextValue->setTextFormat(Qt::PlainText);
        Type::apply(m_nextValue, Type::caption);
        m_copy->setObjectName(QStringLiteral("qaflCopyTotp"));
        m_copy->setAutoRaise(true);
        m_copy->setFocusPolicy(Qt::TabFocus);
        m_copy->setFixedSize(Metrics::s(28), Metrics::s(28));
        m_copy->setIconSize(Metrics::size(16, 16));
        Type::apply(m_copy, Type::controlLabel);

        if (m_controls.cardsRow && m_controls.cardsValueSlot) {
            m_controls.cardsValueSlot->addWidget(m_value);
            m_controls.cardsValueSlot->addWidget(m_nextValue);
            m_controls.cardsRow->hide();
        } else {
            auto header = m_controls.header;
            header->insertWidget(header->indexOf(m_displayContainer), m_value);
            header->insertWidget(header->indexOf(m_controls.eye) + 1, m_copy);
        }
        m_value->hide();
        m_nextValue->hide();
        m_copy->hide();
        m_value->installEventFilter(this);
        m_controls.progress->installEventFilter(this);
        preview->installEventFilter(this);
        installThemeRefresh(preview, [this] {
            if (m_active) {
                sync();
                m_controls.progress->update();
            }
        });
        connect(&Settings::changes(), &Settings::Changes::uiZoomChanged, this, [this] {
            if (!m_active) {
                return;
            }
            if (m_controls.cardsRow && m_controls.cardsActionsSlot) {
                const int ringSide = Metrics::s(34);
                m_controls.progress->setFixedSize(ringSide, ringSide);
                const int btnH = Metrics::buttonHeightSmall();
                m_controls.eye->setFixedSize(btnH, btnH);
                m_copy->setFixedHeight(btnH);
                const int iconSide = Metrics::iconSizeSmall();
                m_controls.eye->setIconSize({iconSide, iconSide});
                m_copy->setIconSize({iconSide, iconSide});
            }
            m_controls.progress->update();
        });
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
                const auto colors = current();
                m_copy->setProperty("qaflCopiedFeedback", true);
                m_copy->setIcon(icons()->icon(QStringLiteral("dialog-ok"), true, QColor(colors.accent)));
                if (m_controls.cardsRow) {
                    m_copy->setText(QCoreApplication::translate("Qafl::Cards", "Copied"));
                }
                QPointer<QToolButton> copyBtn(m_copy);
                QPointer<TotpPreview> self(this);
                QTimer::singleShot(1400, this, [copyBtn, self] {
                    if (copyBtn && self) {
                        copyBtn->setProperty("qaflCopiedFeedback", false);
                        self->sync();
                    }
                });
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
                if (auto* rowLayout = qobject_cast<QBoxLayout*>(m_controls.cardsRow->layout())) {
                    rowLayout->insertWidget(0, m_displayContainer, 0, Qt::AlignVCenter);
                } else {
                    m_controls.cardsActionsSlot->addWidget(m_displayContainer, 0, Qt::AlignVCenter);
                }
                m_controls.cardsActionsSlot->addWidget(eye, 0, Qt::AlignVCenter);
                m_controls.cardsActionsSlot->addWidget(m_copy, 0, Qt::AlignVCenter);
                const int btnH = Metrics::buttonHeightSmall();
                const int iconSide = Metrics::iconSizeSmall();
                eye->setFixedSize(btnH, btnH);
                eye->setIconSize({iconSide, iconSide});
                m_copy->setAutoRaise(false);
                m_copy->setProperty("qaflQuietButton", true);
                m_copy->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
                m_copy->setMinimumSize(0, btnH);
                m_copy->setMaximumSize(QWIDGETSIZE_MAX, btnH);
                m_copy->setIconSize({iconSide, iconSide});
                Type::apply(m_value, Type::verificationCode);
                const int ringSide = Metrics::s(34);
                progress->setFixedSize(ringSide, ringSide);
            } else {
                progress->setFixedSize(Metrics::s(16), Metrics::s(16));
            }
            // Upstream updates its original label even while its widget is hidden. Keep that label outside
            // the card, including during an entry change from a revealed code to a new masked one.
            code->hide();
            code->setParent(m_parking.get());
            code->clear();
        } else {
            if (m_controls.cardsRow && m_controls.cardsActionsSlot) {
                if (auto* rowLayout = qobject_cast<QBoxLayout*>(m_controls.cardsRow->layout())) {
                    rowLayout->removeWidget(m_displayContainer);
                }
                m_controls.cardsActionsSlot->removeWidget(m_displayContainer);
                m_controls.cardsActionsSlot->removeWidget(eye);
                m_controls.cardsActionsSlot->removeWidget(m_copy);
                m_copy->setAutoRaise(true);
                m_copy->setProperty("qaflQuietButton", false);
                m_copy->setToolButtonStyle(Qt::ToolButtonIconOnly);
                m_copy->setFixedSize(Metrics::s(28), Metrics::s(28));
                m_copy->setText({});
                m_copy->hide();
                m_nextValue->clear();
                m_nextValue->hide();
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
        const auto align = QStyle::visualAlignment(m_preview->layoutDirection(), Qt::AlignLeading | Qt::AlignVCenter);
        m_value->setAlignment(align);
        m_nextValue->setAlignment(align);
        auto palette = m_value->palette();
        palette.setColor(QPalette::All, QPalette::WindowText, QColor(revealed ? colors.textPrimary : colors.textSecondary));
        m_value->setPalette(palette);
        auto nextPalette = m_nextValue->palette();
        nextPalette.setColor(QPalette::All, QPalette::WindowText, QColor(colors.textSecondary));
        m_nextValue->setPalette(nextPalette);
        m_value->setTextInteractionFlags(revealed ? m_controls.code->textInteractionFlags() : Qt::NoTextInteraction);
        m_value->setToolTip(revealed ? m_controls.code->toolTip() : QString());
        eye->setIcon(icons()->onOffIcon(QStringLiteral("password-show"), revealed));
        const auto eyeText = revealed ? EntryPreviewWidget::tr("Hide one-time code")
                                      : EntryPreviewWidget::tr("Show one-time code");
        eye->setToolTip(eyeText);
        eye->setAccessibleName(eyeText);
        if (!m_copy->property("qaflCopiedFeedback").toBool()) {
            m_copy->setIcon(icons()->icon(QStringLiteral("attributes-copy"), true, QColor(colors.textSecondary)));
            if (m_controls.cardsRow) {
                m_copy->setText(QCoreApplication::translate("Qafl::Cards", "Copy code"));
            }
        }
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
            SecretDots::setMasked(m_value, false);
            m_value->clear();
            m_nextValue->clear();
            m_nextValue->hide();
            return;
        }
        if (!m_controls.eye->isChecked()) {
            m_value->setText(QStringLiteral("••• •••"));
            SecretDots::setMasked(m_value, true);
            m_nextValue->clear();
            m_nextValue->hide();
            return;
        }
        SecretDots::setMasked(m_value, false);
        bool valid = false;
        auto code = m_entry->totp(&valid);
        if (valid) {
            code.insert(code.size() / 2, QLatin1Char(' '));
        }
        m_value->setText(code);

        const auto settings = m_entry->totpSettings();
        bool nextValid = false;
        if (valid && settings && settings->step > 0) {
            auto nextCode = Totp::generateTotp(settings, &nextValid, Clock::currentSecondsSinceEpoch() + settings->step);
            if (nextValid && !nextCode.isEmpty()) {
                nextCode.insert(nextCode.size() / 2, QLatin1Char(' '));
                m_nextValue->setText(
                    QCoreApplication::translate("Qafl::Cards", "Next: %1").arg(isolateLtr(nextCode)));
                m_nextValue->setVisible(m_controls.cardsRow != nullptr);
            } else {
                m_nextValue->clear();
                m_nextValue->hide();
            }
        } else {
            m_nextValue->clear();
            m_nextValue->hide();
        }
    }

    bool TotpPreview::eventFilter(QObject* watched, QEvent* event)
    {
        if (!m_active) {
            return false;
        }
        if (watched == m_preview) {
            if (event->type() == QEvent::Hide || event->type() == QEvent::HideToParent) {
                m_value->clear();
                m_nextValue->clear();
                m_nextValue->hide();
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
                m_nextValue->clear();
                m_nextValue->hide();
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
            const bool large = bar->width() >= 28;
            const qreal inset = large ? 3.0 : (bar->width() >= 20 ? 3.0 : 2.0);
            const qreal stroke = large ? 2.6 : (bar->width() >= 20 ? 2.4 : 2.0);
            const auto circle = QRectF(bar->rect()).adjusted(inset, inset, -inset, -inset);
            painter.setPen(QPen(QColor(colors.borderSubtle), stroke));
            painter.drawEllipse(circle);
            const auto span = 360.0 * bar->value() / (std::max)(1, bar->maximum());
            const bool urgent = bar->value() <= 5;
            painter.setPen(
                QPen(QColor(urgent ? colors.warningIcon : colors.accent), stroke, Qt::SolidLine, Qt::RoundCap));
            painter.drawArc(circle, 90 * 16, -qRound(span * 16));
            if (large) {
                painter.setFont(Type::badge());
                painter.setPen(QColor(urgent ? colors.warning : colors.textSecondary));
                painter.drawText(bar->rect(), Qt::AlignCenter, QString::number(bar->value()));
            }
            return true;
        }
        return false;
    }

    void polishEntryList(EntryView* view, EntryModel* entries, std::function<void(bool)> finishRestore)
    {
        const Qafl::Trace::Scope trace("cold-polish-entrylist");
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

    QString letterGroupKey(const QString& title)
    {
        return letterKeyForTitle(title);
    }

    void addHead(EntryView* view, QSplitter* splitter)
    {
        if (auto cards = controller(view)) {
            cards->addHead(splitter);
        }
    }

    void setSplit(EntryView* view, bool split)
    {
        if (auto* list = controller(view)) {
            list->setSplit(split);
        }
    }

    QRect joinedRow(const EntryView* view)
    {
        const auto* list = controller(view);
        return list ? list->joinedRow() : QRect();
    }

    bool isSelecting(const EntryView* view)
    {
        const auto* list = controller(view);
        return list && list->isSelecting();
    }

    void setSelecting(EntryView* view, bool selecting)
    {
        if (auto* list = controller(view)) {
            list->setSelecting(selecting);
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
            cards->setFilters({});
        }
    }

    const NewItem::TypeInfo* activeTypeFilter(const EntryView* view)
    {
        const auto* cards = view ? controller(view) : nullptr;
        return cards ? cards->typeFilter() : nullptr;
    }

    QString emptyFilterText(const EntryView* view)
    {
        const auto* cards = view ? controller(view) : nullptr;
        return cards ? cards->emptyFilterText() : QString();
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
