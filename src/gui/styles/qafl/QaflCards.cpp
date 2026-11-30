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

#include "QaflIcons.h"
#include "QaflPalette.h"
#include "QaflSettings.h"
#include "gui/entry/EntryView.h"

#include <QHeaderView>
#include <QPainter>
#include <QSignalBlocker>
#include <QStyledItemDelegate>

#include <utility>

namespace Qafl::Cards
{
    namespace
    {
        constexpr int RowHeight = 48;
        constexpr int Padding = 16;
        constexpr int IconSize = IconTheme::CardTileSize;
        constexpr int TextGap = 12;
        constexpr int IndicatorSize = 16;
        constexpr int IndicatorGap = 8;
        constexpr auto ControllerProperty = "qaflCardListController";

        class CardDelegate : public QStyledItemDelegate
        {
        public:
            explicit CardDelegate(EntryView* view)
                : QStyledItemDelegate(view)
                , m_view(view)
            {
            }

            QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex&) const override
            {
                return {0, RowHeight};
            }

            void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
            {
                auto item = option;
                // Use just the roles needed by the card; its icon is rendered at the card's own size.
                item.index = index;
                item.backgroundBrush = index.data(Qt::BackgroundRole).value<QBrush>();
                item.font = index.data(Qt::FontRole).value<QFont>().resolve(option.font);
                item.text = index.data(Qt::DisplayRole).toString();
                const auto& rect = item.rect;
                const auto tokens = current();
                const auto visual = [&item, &rect](const QRect& logical) {
                    return QStyle::visualRect(item.direction, rect, logical);
                };

                painter->save();
                painter->setClipRect(rect, Qt::IntersectClip);
                m_view->style()->drawPrimitive(QStyle::PE_PanelItemViewItem, &item, painter, m_view);

                const auto titleIcon =
                    IconTheme::entryIconPixmap(m_view->entryFromIndex(index), ::IconSize::Default, m_view, IconSize);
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

                auto titleFont = item.font;
                titleFont.setWeight(QFont::DemiBold);
                auto subtitleFont = option.font;
                subtitleFont.setWeight(QFont::Normal);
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
                painter->drawText(visual(QRect(leading, top, width, titleMetrics.height())),
                                  alignment | Qt::TextSingleLine,
                                  titleMetrics.elidedText(item.text, Qt::ElideRight, width));
                if (!subtitle.isEmpty()) {
                    painter->setFont(subtitleFont);
                    painter->setPen(QColor(tokens.textSecondary));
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
            CardList(EntryView* view, std::function<void(bool)> finishRestore)
                : QObject(view)
                , m_view(view)
                , m_delegate(new CardDelegate(view))
                , m_finishRestore(std::move(finishRestore))
            {
                connect(&Settings::changes(), &Settings::Changes::listStyleChanged, this, &CardList::apply);
            }

            bool active() const
            {
                return m_active;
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
                    header->hide();
                    for (int column = 0; column < header->count(); ++column) {
                        header->setSectionHidden(column, column != EntryModel::Title);
                    }
                    header->setSectionResizeMode(EntryModel::Title, QHeaderView::Stretch);
                    if (m_view->currentIndex().isValid()) {
                        m_view->selectionModel()->setCurrentIndex(
                            m_view->currentIndex().siblingAtColumn(EntryModel::Title), QItemSelectionModel::NoUpdate);
                    }
                } else {
                    const auto state = columnState();
                    // Keep the card-mode guard during restore so sort changes won't resize the saved columns.
                    header->setSortIndicator(-1, Qt::AscendingOrder);
                    header->restoreState(state.isEmpty() ? m_defaultState : state);
                    if (state.isEmpty()) {
                        header->setSectionHidden(EntryModel::ParentGroup, !m_view->inSearchMode());
                    }
                    m_active = false;
                    m_view->setItemDelegateForColumn(EntryModel::Title, m_originalDelegate);
                    m_view->setAlternatingRowColors(true);
                    m_view->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
                    m_view->setTreePosition(-1);
                    header->show();
                    m_finishRestore(!(m_view->inSearchMode() ? m_searchState : m_listState).isEmpty());
                }
                m_view->doItemsLayout();
            }

        private:
            EntryView* const m_view;
            CardDelegate* const m_delegate;
            const std::function<void(bool)> m_finishRestore;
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

    void polishEntryList(EntryView* view, std::function<void(bool)> finishRestore)
    {
        if (!isActive()) {
            return;
        }
        auto cards = new CardList(view, std::move(finishRestore));
        view->setProperty(ControllerProperty, QVariant::fromValue(static_cast<QObject*>(cards)));
        cards->apply();
    }

    bool isEntryListActive(const EntryView* view)
    {
        const auto cards = controller(view);
        return cards && cards->active();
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
