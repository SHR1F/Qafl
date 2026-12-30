/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "gui/qafl/safety/QaflSafetyList.h"

#include "gui/qafl/safety/QaflWatchtower_p.h"
#include "gui/qafl/shell/QaflLanguage.h"
#include "gui/styles/qafl/QaflIcons.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflRows.h"
#include "gui/styles/qafl/QaflType.h"

#include "core/Database.h"
#include "core/Entry.h"
#include "core/EntryAttributes.h"
#include "gui/Icons.h"

#include <QContextMenuEvent>
#include <QKeyEvent>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QStyledItemDelegate>
#include <QToolTip>

#include <algorithm>
#include <cmath>

namespace Qafl::Watchtower
{

    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::Watchtower)
        };

        constexpr int RowHeight = 60;
        constexpr int HeaderHeight = 36;
        constexpr int Gap = 2;
        constexpr int Pad = 14;
        constexpr int TileSide = 36;
        constexpr int ButtonHeight = 34;
        constexpr int MoreSide = 32;

        int buttonWidth(const QString& text)
        {
            return QFontMetrics(Type::controlLabel()).horizontalAdvance(text) + Metrics::s(2 * Pad + 2);
        }

        QString isolated(const QString& text)
        {
            return text.isEmpty() ? text : QChar(0x2068) + text + QChar(0x2069);
        }
    } // namespace

    QString actionText(RowAction action)
    {
        switch (action) {
        case RowAction::Change: return Text::tr("Change it");
        case RowAction::AddCode: return Text::tr("Add a code");
        case RowAction::UseHttps: return Text::tr("Use https");
        case RowAction::Open: return Text::tr("Open");
        case RowAction::SecurityPage: return Text::tr("Open the site's security page");
        case RowAction::LeaveOut: return Text::tr("Leave it out");
        case RowAction::CheckAgain: return Text::tr("Check it again");
        }
        return {};
    }

    RowAction mainAction(Category category, const Item& item)
    {
        switch (category) {
        case Category::Reused:
        case Category::Weak:
        case Category::Breached:
        case Category::Old: return RowAction::Change;
        case Category::Expired:
        case Category::Expiring:
            // A card or a passport is not renewed with a password.
            return item.entry && !item.entry->password().isEmpty() && detail::isLogin(item.entry) ? RowAction::Change
                                                                                                 : RowAction::Open;
        case Category::Upgrades:
            return item.plainHttp ? RowAction::UseHttps : item.suggestTotp ? RowAction::AddCode : RowAction::Open;
        case Category::Ignored: return RowAction::CheckAgain;
        case Category::Count: break;
        }
        return RowAction::Open;
    }

    QUrl securityPage(const Entry* entry)
    {
        const auto url = siteForWebsite(entry->attributes()->value(EntryAttributes::URLKey)).security;
        return url.isValid() && url.scheme() == u"https" ? url : QUrl();
    }

    class IssueModel final : public QAbstractListModel
    {
    public:
        enum Role
        {
            DetailRole = Qt::UserRole + 1,
            HeaderRole,
            ButtonRole,
        };

        using QAbstractListModel::QAbstractListModel;

        struct Row
        {
            Item item;
            Category category = Category::Count;
            int header = 0; // how many items share the password of the rows below
        };

        void setItems(const Report* report, const QList<Category>& categories, const QWeakPointer<Database>& database)
        {
            beginResetModel();
            m_rows.clear();
            m_database = database;
            for (const auto category : report ? categories : QList<Category>()) {
                // One group of items needs no line of its own: the heading of the page says it.
                const bool headers = category == Category::Reused && report->reuseHeaders.size() > 1;
                int cluster = -1;
                for (const auto& item : report->of(category)) {
                    if (headers && item.cluster != cluster) {
                        cluster = item.cluster;
                        m_rows.append({{}, category, item.clusterSize});
                    }
                    m_rows.append({item, category, 0});
                }
            }
            endResetModel();
        }

        int rowCount(const QModelIndex& parent = {}) const override
        {
            return parent.isValid() ? 0 : static_cast<int>(m_rows.size());
        }

        const Row* row(int row) const
        {
            return row >= 0 && row < m_rows.size() ? &m_rows.at(row) : nullptr;
        }

        Entry* entryAt(const QModelIndex& index) const
        {
            const auto* found = index.model() == this ? row(index.row()) : nullptr;
            return found ? found->item.entry.data() : nullptr;
        }

        int firstItem() const
        {
            return !m_rows.isEmpty() && m_rows.first().header > 0 ? 1 : 0;
        }

        int items() const
        {
            return static_cast<int>(
                std::count_if(m_rows.cbegin(), m_rows.cend(), [](const Row& row) { return row.header == 0; }));
        }

        // Where a block of rows begins and ends.
        bool isFirst(int row) const
        {
            return row == 0 || m_rows.at(row - 1).header > 0;
        }

        bool isLast(int row) const
        {
            return row + 1 >= m_rows.size() || m_rows.at(row + 1).header > 0;
        }

        Qt::ItemFlags flags(const QModelIndex& index) const override
        {
            return entryAt(index) ? Qt::ItemIsSelectable | Qt::ItemIsEnabled : Qt::NoItemFlags;
        }

        QList<RowAction> actionsFor(const Row& row) const
        {
            QList<RowAction> actions{mainAction(row.category, row.item)};
            if (row.category == Category::Ignored) {
                return actions;
            }
            if (!actions.contains(RowAction::Open)) {
                actions.append(RowAction::Open);
            }
            if (row.category == Category::Upgrades && !securityPage(row.item.entry).isEmpty()) {
                actions.append(RowAction::SecurityPage);
            }
            actions.append(RowAction::LeaveOut);
            return actions;
        }

        QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override
        {
            const auto* found = index.model() == this ? row(index.row()) : nullptr;
            if (!found) {
                return {};
            }
            if (found->header > 0) {
                if (role == Qt::DisplayRole || role == Qt::AccessibleTextRole) {
                    return detail::clusterText(found->header);
                }
                return role == HeaderRole ? QVariant(true) : QVariant();
            }
            const auto database = m_database.toStrongRef();
            const auto& item = found->item;
            if (!database || !item.entry) {
                return {};
            }
            switch (role) {
            case Qt::DisplayRole:
            case Qt::AccessibleTextRole: return detail::entryTitle(item.entry, *database).simplified();
            case DetailRole: return detailOf(*found, *database);
            case ButtonRole: return actionText(mainAction(found->category, item));
            case Qt::AccessibleDescriptionRole: {
                QStringList parts{detailOf(*found, *database)};
                for (const auto action : actionsFor(*found)) {
                    parts.append(actionText(action));
                }
                parts.removeAll(QString());
                return parts.join(QStringLiteral(". "));
            }
            default: return {};
            }
        }

    private:
        static QString detailOf(const Row& row, const Database& database)
        {
            const auto& item = row.item;
            QStringList parts{isolated(detail::entryUsername(item.entry, database).simplified()), item.reason};
            if (item.suggestTotp) {
                parts.append(Text::tr("No one-time code saved"));
            }
            if (item.suggestPasskey) {
                parts.append(Text::tr("Supports passkeys"));
            }
            parts.removeAll(QString());
            return parts.join(QStringLiteral(" · "));
        }

        QWeakPointer<Database> m_database;
        QList<Row> m_rows;
    };

    class IssueDelegate final : public QStyledItemDelegate
    {
    public:
        explicit IssueDelegate(IssueList* list)
            : QStyledItemDelegate(list)
            , m_list(list)
        {
        }

        QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex& index) const override
        {
            const bool header = index.data(IssueModel::HeaderRole).toBool();
            const int words = QFontMetrics(Type::bodyStrong()).height() + QFontMetrics(Type::caption()).height();
            return {1, header ? Metrics::s(HeaderHeight) : qMax(Metrics::s(RowHeight), words + Metrics::s(18)) + Metrics::s(Gap)};
        }

        void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
        {
            const auto colors = current();
            const bool rtl = option.direction == Qt::RightToLeft;
            painter->save();
            painter->setRenderHint(QPainter::Antialiasing);
            const auto* model = static_cast<const IssueModel*>(index.model());
            const auto* row = model->row(index.row());
            if (row && row->header > 0) {
                const QRectF words = QRectF(option.rect).adjusted(Metrics::sf(2), Metrics::sf(8), -Metrics::sf(2), 0);
                Painter::drawItemText(
                    *painter, words, index.data().toString(), Type::captionStrong(), QColor(colors.textSecondary), rtl);
            } else if (row && row->item.entry) {
                paintRow(*painter, option, index, *row, *model, rtl);
            }
            painter->restore();
        }

    private:
        void paintRow(QPainter& painter,
                      const QStyleOptionViewItem& option,
                      const QModelIndex& index,
                      const IssueModel::Row& row,
                      const IssueModel& model,
                      bool rtl) const
        {
            const auto colors = current();
            const bool focused = option.state.testFlag(QStyle::State_HasFocus);
            const bool lit = m_list->m_lit == index;
            const auto part = lit ? m_list->m_litPart : IssueList::Part::Nothing;
            const bool pressed = m_list->m_pressed == index;
            const auto body = option.rect.adjusted(0, 0, 0, -Metrics::s(Gap));
            const auto shape =
                RowGroup::segment(QRectF(body).adjusted(0.5, 0, -0.5, 0), model.isFirst(index.row()), model.isLast(index.row()));
            painter.setPen(isHighContrast() ? QPen(QColor(colors.borderStrong), 1.0) : QPen(Qt::NoPen));
            const bool down = pressed && m_list->m_pressedPart == IssueList::Part::Row;
            painter.setBrush(QColor(down                             ? colors.bgControlHover
                                    : part == IssueList::Part::Row ? colors.bgControl
                                                                   : colors.bgSurfaceAlt));
            painter.drawPath(shape);

            const auto visual = [&](const QRect& logical) { return QStyle::visualRect(option.direction, body, logical); };
            const int side = Metrics::s(TileSide);
            const QRect tile = visual({body.left() + Metrics::s(Pad), body.center().y() - side / 2, side, side});
            const auto picture = IconTheme::entryIconPixmap(row.item.entry, IconSize::Default, option.widget, side);
            if (!picture.isNull()) {
                painter.drawPixmap(tile, picture);
            }

            const auto button = m_list->buttonRect(index);
            const auto more = m_list->moreRect(index);
            const auto text = index.data(IssueModel::ButtonRole).toString();
            paintButton(painter,
                        button,
                        text,
                        index.row() == model.firstItem() && row.category != Category::Ignored,
                        part == IssueList::Part::Button,
                        pressed && m_list->m_pressedPart == IssueList::Part::Button,
                        rtl);
            if (more.isValid() && (lit || (focused && Painter::shouldDrawRowRing(option)))) {
                if (part == IssueList::Part::More) {
                    painter.setPen(Qt::NoPen);
                    painter.setBrush(QColor(colors.bgControlHover));
                    painter.drawRoundedRect(
                        QRectF(more), Metrics::sf(Metrics::RadiusControl), Metrics::sf(Metrics::RadiusControl));
                }
                const int glyph = Metrics::s(16);
                QRect at(0, 0, glyph, glyph);
                at.moveCenter(more.center());
                icons()->icon(QStringLiteral("ellipsis"), true, QColor(colors.textSecondary)).paint(&painter, at);
            }

            const int start = body.left() + Metrics::s(Pad + 12) + side;
            const int taken = more.isValid() ? more.width() + Metrics::s(4) : 0;
            const int end = body.right() - Metrics::s(Pad) - button.width() - taken - Metrics::s(10);
            const QRectF words = visual(QRect(QPoint(start, body.top()), QPoint(qMax(start, end), body.bottom())));
            const auto detail = index.data(IssueModel::DetailRole).toString();
            const auto titleFont = Type::bodyStrong();
            const auto detailFont = Type::caption();
            const qreal titleHeight = QFontMetricsF(titleFont).height();
            const qreal detailHeight = detail.isEmpty() ? 0.0 : QFontMetricsF(detailFont).height();
            const qreal top = words.center().y() - (titleHeight + detailHeight) / 2.0;
            Painter::drawItemText(painter,
                                  {words.left(), top, words.width(), titleHeight},
                                  index.data().toString(),
                                  titleFont,
                                  QColor(colors.textPrimary),
                                  rtl);
            Painter::drawItemText(painter,
                                  {words.left(), top + titleHeight, words.width(), detailHeight},
                                  // The line is Qafl's own words around an account name, so it reads like the page.
                                  (rtl ? QChar(0x200F) : QChar(0x200E)) + detail,
                                  detailFont,
                                  QColor(colors.textSecondary),
                                  rtl);
            if (focused && Painter::shouldDrawRowRing(option)) {
                const qreal ring = focusRingWidth();
                const qreal inset = ring / 2.0 + 1.0;
                painter.setPen(QPen(QColor(colors.accent), ring));
                painter.setBrush(Qt::NoBrush);
                painter.drawPath(RowGroup::segment(QRectF(body).adjusted(inset, inset, -inset, -inset),
                                                   model.isFirst(index.row()),
                                                   model.isLast(index.row())));
            }
        }

        static void paintButton(QPainter& painter,
                                const QRect& rect,
                                const QString& text,
                                bool filled,
                                bool hovered,
                                bool down,
                                bool rtl)
        {
            const auto colors = current();
            const bool lit = hovered || down;
            if (filled) {
                painter.setPen(Qt::NoPen);
                painter.setBrush(QColor(lit ? colors.accentHover : colors.accent));
                painter.drawPath(Painter::boltPath(QRectF(rect), rtl));
            } else {
                painter.setPen(isHighContrast() ? QPen(QColor(colors.borderStrong), 1.0) : QPen(Qt::NoPen));
                painter.setBrush(QColor(lit ? colors.bgControlHover : colors.bgControl));
                painter.drawRoundedRect(
                    QRectF(rect), Metrics::sf(Metrics::RadiusControl), Metrics::sf(Metrics::RadiusControl));
            }
            painter.setFont(Type::controlLabel());
            painter.setPen(QColor(filled ? colors.accentOn : colors.textPrimary));
            painter.drawText(rect, Qt::AlignCenter | Qt::TextSingleLine, text);
        }

        IssueList* m_list;
    };

    IssueList::IssueList(QWidget* parent)
        : QListView(parent)
        , m_model(new IssueModel(this))
    {
        setFrameShape(QFrame::NoFrame);
        setModel(m_model);
        setItemDelegate(new IssueDelegate(this));
        setUniformItemSizes(false);
        setLayoutMode(QListView::Batched);
        setBatchSize(128);
        setResizeMode(QListView::Adjust);
        setSelectionMode(QAbstractItemView::SingleSelection);
        setEditTriggers(QAbstractItemView::NoEditTriggers);
        setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setMouseTracking(true);
        viewport()->setMouseTracking(true);
        viewport()->setAutoFillBackground(false);
        Painter::followKeys(this);
        setAccessibleName(Text::tr("Items of this check"));
        setAccessibleDescription(
            Text::tr("Press Enter to open an item, Space for its button and Delete to leave it out."));
        refresh();
        installThemeRefresh(this, [this] { refresh(); });
    }

    void IssueList::refresh()
    {
        auto colors = palette();
        colors.setColor(QPalette::Base, Qt::transparent);
        setPalette(colors);
        viewport()->update();
    }

    void IssueList::setItems(const Report* report,
                             const QList<Category>& categories,
                             const QWeakPointer<Database>& database)
    {
        for (auto* menu : findChildren<QMenu*>(QString(), Qt::FindDirectChildrenOnly)) {
            menu->close();
        }
        m_lit = QPersistentModelIndex();
        m_pressed = QPersistentModelIndex();
        m_pressedPart = Part::Nothing;
        m_model->setItems(report, categories, database);
    }

    int IssueList::itemCount() const
    {
        return m_model->items();
    }

    int IssueList::heightFor(int rows) const
    {
        int height = 0;
        for (int i = 0; i < qMin(rows, m_model->rowCount()); ++i) {
            height += sizeHintForRow(i);
        }
        return height;
    }

    QRect IssueList::buttonRect(const QModelIndex& index) const
    {
        const auto row = visualRect(index).adjusted(0, 0, 0, -Metrics::s(Gap));
        const int width = buttonWidth(index.data(IssueModel::ButtonRole).toString());
        const int height = qMin(Metrics::s(ButtonHeight), row.height() - Metrics::s(8));
        return QStyle::visualRect(
            layoutDirection(),
            row,
            QRect(row.right() - Metrics::s(Pad) - width + 1, row.top() + (row.height() - height) / 2, width, height));
    }

    QRect IssueList::moreRect(const QModelIndex& index) const
    {
        const auto* found = m_model->row(index.row());
        const auto row = visualRect(index).adjusted(0, 0, 0, -Metrics::s(Gap));
        if (!found || found->category == Category::Ignored || row.width() < Metrics::s(380)) {
            return {};
        }
        const int side = Metrics::s(MoreSide);
        const int width = buttonWidth(index.data(IssueModel::ButtonRole).toString());
        return QStyle::visualRect(layoutDirection(),
                                  row,
                                  QRect(row.right() - Metrics::s(Pad + 4) - width - side + 1,
                                        row.top() + (row.height() - side) / 2,
                                        side,
                                        side));
    }

    IssueList::Part IssueList::partAt(const QPoint& position, const QModelIndex& index) const
    {
        if (!m_model->entryAt(index)) {
            return Part::Nothing;
        }
        return buttonRect(index).contains(position) ? Part::Button
               : moreRect(index).contains(position) ? Part::More
                                                    : Part::Row;
    }

    void IssueList::light(const QModelIndex& index, Part part)
    {
        if (m_lit == index && m_litPart == part) {
            return;
        }
        const QModelIndex before = m_lit;
        m_lit = index;
        m_litPart = part;
        viewport()->setCursor(part == Part::Nothing ? Qt::ArrowCursor : Qt::PointingHandCursor);
        for (const auto& changed : {before, index}) {
            if (changed.isValid()) {
                viewport()->update(visualRect(changed));
            }
        }
    }

    void IssueList::act(const QModelIndex& index, RowAction action)
    {
        const QPointer<Entry> entry = m_model->entryAt(index);
        // The answer can take the row away, so it comes when the press is over.
        QMetaObject::invokeMethod(
            this,
            [this, entry, action] {
                if (entry && !entry->isRecycled()) {
                    emit acted(entry, action);
                }
            },
            Qt::QueuedConnection);
    }

    void IssueList::mouseMoveEvent(QMouseEvent* event)
    {
        const auto position = event->position().toPoint();
        const auto index = indexAt(position);
        light(index, partAt(position, index));
    }

    void IssueList::mousePressEvent(QMouseEvent* event)
    {
        const auto position = event->position().toPoint();
        const auto index = indexAt(position);
        const auto part = partAt(position, index);
        if (event->button() != Qt::LeftButton || part == Part::Nothing) {
            return;
        }
        setCurrentIndex(index);
        m_pressed = index;
        m_pressedPart = part;
        viewport()->update(visualRect(index));
    }

    void IssueList::mouseReleaseEvent(QMouseEvent* event)
    {
        const QModelIndex pressed = std::exchange(m_pressed, QPersistentModelIndex());
        const auto part = std::exchange(m_pressedPart, Part::Nothing);
        if (event->button() != Qt::LeftButton || !pressed.isValid()) {
            return;
        }
        viewport()->update(visualRect(pressed));
        const auto position = event->position().toPoint();
        if (indexAt(position) != pressed || partAt(position, pressed) != part) {
            return;
        }
        if (part == Part::More) {
            const auto more = moreRect(pressed);
            showMenu(pressed, viewport()->mapToGlobal(isRightToLeft() ? more.bottomRight() : more.bottomLeft()));
        } else {
            const auto* row = m_model->row(pressed.row());
            act(pressed, part == Part::Button ? mainAction(row->category, row->item) : RowAction::Open);
        }
    }

    void IssueList::mouseDoubleClickEvent(QMouseEvent* event)
    {
        mousePressEvent(event);
    }

    bool IssueList::viewportEvent(QEvent* event)
    {
        if (event->type() == QEvent::Leave) {
            light({}, Part::Nothing);
        } else if (event->type() == QEvent::Wheel) {
            const bool taken = QListView::viewportEvent(event);
            const auto position = viewport()->mapFromGlobal(QCursor::pos());
            const auto index = indexAt(position);
            light(index, partAt(position, index));
            return taken;
        } else if (event->type() == QEvent::ToolTip) {
            // Only words that were cut are said again.
            auto* help = static_cast<QHelpEvent*>(event);
            const auto index = indexAt(help->pos());
            const auto part = partAt(help->pos(), index);
            QToolTip::showText(help->globalPos(), part == Part::More ? Text::tr("More") : QString(), viewport());
            return true;
        }
        return QListView::viewportEvent(event);
    }

    void IssueList::focusInEvent(QFocusEvent* event)
    {
        if (!currentIndex().isValid() && m_model->rowCount() > 0) {
            setCurrentIndex(m_model->index(m_model->firstItem()));
        }
        QListView::focusInEvent(event);
    }

    void IssueList::keyPressEvent(QKeyEvent* event)
    {
        const auto index = currentIndex();
        const auto* row = m_model->entryAt(index) ? m_model->row(index.row()) : nullptr;
        if (row) {
            switch (event->key()) {
            case Qt::Key_Return:
            case Qt::Key_Enter:
                if (!event->isAutoRepeat()) {
                    act(index, RowAction::Open);
                }
                return;
            case Qt::Key_Space:
                if (!event->isAutoRepeat()) {
                    act(index, mainAction(row->category, row->item));
                }
                return;
            case Qt::Key_Delete:
                if (!event->isAutoRepeat() && row->category != Category::Ignored) {
                    act(index, RowAction::LeaveOut);
                }
                return;
            default: break;
            }
        }
        QListView::keyPressEvent(event);
    }

    void IssueList::contextMenuEvent(QContextMenuEvent* event)
    {
        const bool keyboard = event->reason() == QContextMenuEvent::Keyboard;
        const auto index = keyboard ? currentIndex() : indexAt(event->pos());
        showMenu(index, keyboard ? viewport()->mapToGlobal(visualRect(index).center()) : event->globalPos());
    }

    void IssueList::showMenu(const QModelIndex& index, const QPoint& position)
    {
        const auto* row = m_model->entryAt(index) ? m_model->row(index.row()) : nullptr;
        if (!row) {
            return;
        }
        auto* menu = new QMenu(this);
        menu->setObjectName(QStringLiteral("qaflSafetyRowMenu"));
        menu->setAttribute(Qt::WA_DeleteOnClose);
        for (const auto action : m_model->actionsFor(*row)) {
            if (action == RowAction::LeaveOut) {
                menu->addSeparator();
            }
            menu->addAction(actionText(action), this, [this, at = QPersistentModelIndex(index), action] {
                if (at.isValid()) {
                    act(at, action);
                }
            });
        }
        menu->popup(position);
    }
} // namespace Qafl::Watchtower
