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

#include "gui/qafl/quick/QaflQuickParts.h"

#include "gui/Icons.h"
#include "gui/qafl/quick/QaflQuickAccess.h"
#include "gui/qafl/shell/QaflSearchRow.h"
#include "gui/styles/qafl/QaflIcons.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflMotion.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflType.h"

#include <QAbstractListModel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QStyle>
#include <QVariantAnimation>

namespace Qafl::Quick
{
    using namespace detail;
    using Metrics::s;
    using Metrics::sf;

    namespace
    {
        QString enterKey()
        {
            return QaflQuickAccess::tr("Enter");
        }

        // What pressing Enter does with an item, at the end of its row.
        struct RunWord
        {
            QRect area;
            QRect cap; // empty when the row is only under the mouse, because Enter is for the chosen one
        };

        RunWord runWord(const QRect& row, bool selected)
        {
            const int words = QFontMetrics(Type::caption()).horizontalAdvance(QaflQuickAccess::tr("Fill"));
            const int cap = selected ? keycapWidth(enterKey()) : 0;
            const int width = s(8) + words + (selected ? s(6) + cap : 0) + s(8);
            const int height = s(30);
            RunWord word;
            word.area = QRect(row.right() - s(6) - width + 1, row.center().y() - height / 2, width, height);
            if (selected) {
                word.cap = QRect(word.area.right() - s(8) - cap + 1, word.area.top(), cap, height);
            }
            return word;
        }

        int commandRowHeight()
        {
            return qMax(s(42), QFontMetrics(Type::body()).height() + s(16));
        }

        int sideRoom()
        {
            return s(6 + 12);
        }

        // Where a row's picture and words start, for items, commands and actions alike.
        struct RowPlaces
        {
            QRect picture;
            QRect text;
        };

        RowPlaces rowPlaces(const QRect& row, int picture, int before = 0)
        {
            const int place = Metrics::listIconTileSize();
            const int start = row.left() + s(10) + before;
            RowPlaces places;
            places.picture = QRect(start + (place - picture) / 2, row.center().y() - picture / 2, picture, picture);
            places.text = row;
            places.text.setLeft(start + place + s(10));
            places.text.setRight(row.right() - s(12));
            return places;
        }
    } // namespace

    class ResultList::Model final : public QAbstractListModel
    {
    public:
        using QAbstractListModel::QAbstractListModel;

        int rowCount(const QModelIndex& parent = {}) const override
        {
            return parent.isValid() ? 0 : rows.size();
        }

        Qt::ItemFlags flags(const QModelIndex& index) const override
        {
            return index.isValid() && rows.at(index.row()).pickable() ? Qt::ItemIsEnabled | Qt::ItemIsSelectable
                                                                      : Qt::ItemFlags(Qt::NoItemFlags);
        }

        QVariant data(const QModelIndex& index, int role) const override
        {
            if (!index.isValid()) {
                return {};
            }
            const auto& row = rows.at(index.row());
            switch (role) {
            case Qt::DisplayRole: return row.title;
            case Qt::AccessibleTextRole: {
                QStringList parts{row.title, row.username, row.host, row.detail};
                parts.removeAll(QString());
                return parts.join(QStringLiteral(", "));
            }
            default: return {};
            }
        }

        void replace(QList<Row> next)
        {
            beginResetModel();
            rows = std::move(next);
            endResetModel();
        }

        QList<Row> rows;
    };

    class ResultList::Delegate final : public QStyledItemDelegate
    {
    public:
        Delegate(ResultList* list, const Model* model)
            : QStyledItemDelegate(list)
            , m_list(list)
            , m_model(model)
        {
        }

        static int height(const Row& row, int width)
        {
            switch (row.kind) {
            case Row::Kind::Item: return itemRowHeight();
            case Row::Kind::Command: return commandRowHeight();
            case Row::Kind::Note: return noteHeight(row.title, width);
            case Row::Kind::Nothing:
                return s(18) + wrappedHeight(Type::subtitle(), row.title, width - 2 * sideRoom())
                       + (row.detail.isEmpty()
                              ? 0
                              : s(6) + wrappedHeight(Type::caption(), row.detail, width - 2 * sideRoom()))
                       + s(16);
            }
            return itemRowHeight();
        }

        QSize sizeHint(const QStyleOptionViewItem&, const QModelIndex& index) const override
        {
            return {0, height(m_model->rows.at(index.row()), m_list->viewport()->width())};
        }

        void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
        {
            const auto& row = m_model->rows.at(index.row());
            const auto direction = option.direction;
            painter->save();
            painter->setClipRect(option.rect);
            painter->setRenderHint(QPainter::Antialiasing);
            switch (row.kind) {
            case Row::Kind::Note: drawNote(painter, option.rect, row.title, direction); break;
            case Row::Kind::Nothing: paintNothing(painter, option.rect, row); break;
            case Row::Kind::Item:
            case Row::Kind::Command:
                paintRow(painter,
                         rowBody(option.rect),
                         row,
                         direction,
                         option.state.testFlag(QStyle::State_Selected),
                         option.state.testFlag(QStyle::State_MouseOver));
                break;
            }
            painter->restore();
        }

    private:
        static void paintNothing(QPainter* painter, const QRect& space, const Row& row)
        {
            const auto colors = current();
            auto rect = space.adjusted(sideRoom(), s(18), -sideRoom(), 0);
            painter->setFont(Type::subtitle());
            painter->setPen(QColor(colors.textPrimary));
            Painter::drawWrapped(painter, rect, Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap, row.title);
            rect.adjust(0, wrappedHeight(Type::subtitle(), row.title, rect.width()) + s(6), 0, 0);
            painter->setFont(Type::caption());
            painter->setPen(QColor(colors.textSecondary));
            Painter::drawWrapped(painter, rect, Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap, row.detail);
        }

        void paintRow(QPainter* painter,
                      const QRect& rect,
                      const Row& row,
                      Qt::LayoutDirection direction,
                      bool selected,
                      bool hovered) const
        {
            const auto colors = current();
            const QColor primary(colors.textPrimary);
            const QColor secondary(selected ? colors.accentSubtleText : colors.textSecondary);
            const auto visual = [&](const QRect& logical) { return QStyle::visualRect(direction, rect, logical); };
            drawRowGround(painter, rect, selected, hovered);

            if (row.kind == Row::Kind::Command) {
                auto places = rowPlaces(rect, s(18));
                drawTintedIcon(painter, row.icon, visual(places.picture), secondary);
                if (selected) {
                    const int width = keycapWidth(enterKey());
                    const QRect cap(rect.right() - s(14) - width + 1, rect.top(), width, rect.height());
                    drawKeycap(painter, visual(cap), enterKey(), true);
                    places.text.setRight(cap.left() - s(10));
                }
                drawRowText(painter, visual(places.text), row.title, Type::body(), primary, direction);
                return;
            }

            auto places = rowPlaces(rect, Metrics::listIconTileSize());
            if (row.entry) {
                drawRowPicture(painter, visual(places.picture), itemPicture(row.entry, m_list), secondary);
            }
            if (selected || hovered) {
                const auto word = runWord(rect, selected);
                const auto mouse = m_list->viewport()->mapFromGlobal(QCursor::pos());
                if (m_list->viewport()->underMouse() && visual(word.area).contains(mouse)) {
                    painter->setPen(Qt::NoPen);
                    painter->setBrush(QColor(selected ? colors.bgSurface : colors.bgControlHover));
                    painter->drawRoundedRect(visual(word.area), sf(8), sf(8));
                }
                painter->setFont(Type::caption());
                painter->setPen(secondary);
                const QRect text = word.area.adjusted(s(8), 0, selected ? -(s(8 + 6) + word.cap.width()) : -s(8), 0);
                painter->drawText(visual(text), Qt::AlignCenter, QaflQuickAccess::tr("Fill"));
                if (selected) {
                    drawKeycap(painter, visual(word.cap), enterKey(), true);
                }
                places.text.setRight(word.area.left() - s(6));
            }
            drawItemText(painter,
                         visual(places.text),
                         direction,
                         row.title,
                         row.username,
                         row.host,
                         row.highlights,
                         primary,
                         secondary);
        }

        ResultList* const m_list;
        const Model* const m_model;
    };

    ResultList::ResultList(QWidget* parent)
        : QListView(parent)
        , m_model(new Model(this))
    {
        setObjectName(QStringLiteral("qaflQuickResults"));
        setFrameShape(QFrame::NoFrame);
        // The search field keeps the keyboard; the keys that move in the list arrive there.
        setFocusPolicy(Qt::NoFocus);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        setSelectionMode(QAbstractItemView::SingleSelection);
        setEditTriggers(QAbstractItemView::NoEditTriggers);
        setMouseTracking(true);
        viewport()->setAutoFillBackground(false);
        viewport()->setAttribute(Qt::WA_Hover);
        setModel(m_model);
        setItemDelegate(new Delegate(this, m_model));
    }

    ResultList::~ResultList() = default;

    void ResultList::setRows(QList<Row> rows)
    {
        m_pressed = QModelIndex();
        m_model->replace(std::move(rows));
        choose(-1);
        for (int i = 0; i < m_model->rows.size(); ++i) {
            if (m_model->rows.at(i).pickable()) {
                choose(i);
                break;
            }
        }
        scrollToTop();
    }

    const QList<Row>& ResultList::rows() const
    {
        return m_model->rows;
    }

    const Row* ResultList::chosenRow() const
    {
        const auto index = currentIndex();
        return index.isValid() && m_model->rows.at(index.row()).pickable() ? &m_model->rows.at(index.row()) : nullptr;
    }

    void ResultList::choose(int row)
    {
        setCurrentIndex(row >= 0 ? m_model->index(row) : QModelIndex());
    }

    void ResultList::move(int offset)
    {
        const int step = offset < 0 ? -1 : 1;
        int found = currentIndex().row();
        for (int left = qAbs(offset), at = found + step; left > 0 && at >= 0 && at < m_model->rows.size(); at += step) {
            if (m_model->rows.at(at).pickable()) {
                found = at;
                --left;
            }
        }
        if (found >= 0 && found != currentIndex().row()) {
            choose(found);
            scrollTo(currentIndex());
        }
    }

    int ResultList::heightFor(int width, int room) const
    {
        int height = 0;
        for (const auto& row : m_model->rows) {
            const int next = height + Delegate::height(row, width);
            if (next > room && height > 0) {
                break;
            }
            height = next;
        }
        return height;
    }

    bool ResultList::onRun(const QPoint& point) const
    {
        const auto index = indexAt(point);
        if (!index.isValid()) {
            return false;
        }
        const auto& row = m_model->rows.at(index.row());
        if (row.kind != Row::Kind::Item) {
            return row.pickable();
        }
        const auto body = rowBody(visualRect(index));
        return QStyle::visualRect(layoutDirection(), body, runWord(body, index == currentIndex()).area).contains(point);
    }

    void ResultList::mousePressEvent(QMouseEvent* event)
    {
        const auto index = indexAt(event->position().toPoint());
        m_pressed = QModelIndex();
        if (event->button() != Qt::LeftButton || !index.isValid() || !m_model->rows.at(index.row()).pickable()) {
            return;
        }
        if (onRun(event->position().toPoint())) {
            m_pressed = index;
        }
        choose(index.row());
        emit chosen();
    }

    void ResultList::mouseReleaseEvent(QMouseEvent* event)
    {
        const auto pressed = std::exchange(m_pressed, QPersistentModelIndex());
        if (event->button() == Qt::LeftButton && pressed.isValid() && indexAt(event->position().toPoint()) == pressed) {
            emit ran();
        }
    }

    void ResultList::mouseDoubleClickEvent(QMouseEvent* event)
    {
        // On the word at the end the first press has already done it.
        const auto index = indexAt(event->position().toPoint());
        if (event->button() == Qt::LeftButton && index.isValid() && index == currentIndex()) {
            emit ran();
        }
    }

    void ResultList::mouseMoveEvent(QMouseEvent* event)
    {
        // No dragging: the word under the mouse lights up, nothing else follows it.
        const auto index = indexAt(event->position().toPoint());
        viewport()->setCursor(index.isValid() && m_model->rows.at(index.row()).pickable()
                                      && onRun(event->position().toPoint())
                                  ? Qt::PointingHandCursor
                                  : Qt::ArrowCursor);
        viewport()->update();
    }

    ActionRow::ActionRow(const QString& name,
                         const QString& icon,
                         const QString& text,
                         const QString& keys,
                         QWidget* parent)
        : QPushButton(text, parent)
        , m_icon(icon)
        , m_keys(keys)
    {
        setObjectName(name);
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover);
        setAutoDefault(false);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        if (!keys.isEmpty()) {
            setAccessibleDescription(keys);
        }
    }

    QSize ActionRow::sizeHint() const
    {
        return {s(280), commandRowHeight()};
    }

    void ActionRow::paintEvent(QPaintEvent*)
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const auto colors = current();
        const auto row = rowBody(rect());
        const bool chosen = hasFocus();
        const auto visual = [&](const QRect& logical) { return QStyle::visualRect(layoutDirection(), row, logical); };
        drawRowGround(&painter, row, chosen, underMouse());
        const QColor secondary(chosen ? colors.accentSubtleText : colors.textSecondary);
        auto places = rowPlaces(row, s(18));
        drawTintedIcon(&painter, icons()->icon(m_icon), visual(places.picture), secondary);
        if (!m_keys.isEmpty()) {
            const int width = keycapWidth(m_keys);
            const QRect cap(row.right() - s(10) - width + 1, row.top(), width, row.height());
            drawKeycap(&painter, visual(cap), m_keys, chosen);
            places.text.setRight(cap.left() - s(10));
        }
        drawRowText(&painter, visual(places.text), text(), Type::body(), QColor(colors.textPrimary), layoutDirection());
    }

    ItemHeader::ItemHeader(QWidget* parent)
        : QPushButton(parent)
    {
        setObjectName(QStringLiteral("qaflQuickBack"));
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover);
        setAutoDefault(false);
        setFocusPolicy(Qt::NoFocus); // Esc and Shift+Tab go back without passing through it
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    }

    void ItemHeader::setItem(const Row& row)
    {
        m_row = row;
        setAccessibleName(QaflQuickAccess::tr("Back to the results"));
        setToolTip(accessibleName());
        update();
    }

    QSize ItemHeader::sizeHint() const
    {
        return {s(280), itemRowHeight()};
    }

    void ItemHeader::paintEvent(QPaintEvent*)
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const auto colors = current();
        const auto row = rowBody(rect());
        const auto visual = [&](const QRect& logical) { return QStyle::visualRect(layoutDirection(), row, logical); };

        // The arrow stands on its own round place, which lights up with the mouse anywhere on the line.
        const int side = s(28);
        const auto place = visual(QRect(row.left() + s(8), row.center().y() - side / 2, side, side));
        painter.setPen(Qt::NoPen);
        painter.setBrush(QColor(underMouse() ? colors.bgControlHover : colors.bgControl));
        painter.drawEllipse(place);
        const bool rtl = isRightToLeft();
        const QPointF middle = QRectF(place).center();
        const qreal arm = sf(4);
        const qreal toward = rtl ? 1.0 : -1.0;
        QPainterPath arrow;
        arrow.moveTo(middle.x() - toward * arm * 0.5, middle.y() - arm);
        arrow.lineTo(middle.x() + toward * arm * 0.5, middle.y());
        arrow.lineTo(middle.x() - toward * arm * 0.5, middle.y() + arm);
        painter.setBrush(Qt::NoBrush);
        painter.setPen(QPen(QColor(colors.textSecondary), sf(1.8), Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        painter.drawPath(arrow);

        const auto places = rowPlaces(row, Metrics::listIconTileSize(), side + s(8));
        if (m_row.entry) {
            drawRowPicture(&painter, visual(places.picture), itemPicture(m_row.entry, this), QColor(colors.textSecondary));
        }
        drawItemText(&painter,
                     visual(places.text),
                     layoutDirection(),
                     m_row.title,
                     m_row.username,
                     m_row.host,
                     {},
                     QColor(colors.textPrimary),
                     QColor(colors.textSecondary));
    }

    Hint::Hint(const QString& name, const QString& keys, const QString& text, QWidget* parent)
        : QPushButton(text, parent)
        , m_keys(keys)
    {
        setObjectName(name);
        setCursor(Qt::PointingHandCursor);
        setAttribute(Qt::WA_Hover);
        setAutoDefault(false);
        setFocusPolicy(Qt::NoFocus);
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
        setAccessibleDescription(keys);
    }

    QSize Hint::sizeHint() const
    {
        const QFontMetrics words(Type::caption());
        return {s(6) + keycapWidth(m_keys) + s(7) + words.horizontalAdvance(text()) + s(6),
                qMax(s(26), words.height() + s(8))};
    }

    void Hint::paintEvent(QPaintEvent*)
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const auto colors = current();
        if (underMouse()) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor(colors.bgSurface2));
            painter.drawRoundedRect(rect(), sf(8), sf(8));
        }
        const auto visual = [&](const QRect& logical) { return QStyle::visualRect(layoutDirection(), rect(), logical); };
        const QRect cap(s(6), 0, keycapWidth(m_keys), height());
        drawKeycap(&painter, visual(cap), m_keys, false);
        painter.setFont(Type::caption());
        painter.setPen(QColor(underMouse() ? colors.textPrimary : colors.textSecondary));
        painter.drawText(visual(QRect(cap.right() + s(7) + 1, 0, width() - cap.right() - s(7) - 1, height())),
                         QStyle::visualAlignment(layoutDirection(), Qt::AlignLeading | Qt::AlignVCenter) | Qt::TextSingleLine,
                         text());
    }

    Bolt::Bolt(QWidget* parent)
        : QWidget(parent)
    {
        setObjectName(QStringLiteral("qaflQuickBolt"));
        setAttribute(Qt::WA_TransparentForMouseEvents);
        setFocusPolicy(Qt::NoFocus);
    }

    QRect Bolt::tile() const
    {
        const int side = s(32);
        // A little inside, so that the bolt goes round the tile on every side.
        const QRect place(s(4), (height() - side) / 2, side, side);
        return QStyle::visualRect(layoutDirection(), rect(), place);
    }

    QString Bolt::text() const
    {
        return m_text;
    }

    void Bolt::say(const QString& text)
    {
        m_text = text;
        setAccessibleName(text);
        if (m_slide) {
            m_slide->stop();
        }
        if (!Motion::enabled() || !isVisible()) {
            m_reveal = 1.0;
            update();
            return;
        }
        auto* slide = new QVariantAnimation(this);
        m_slide = slide;
        slide->setDuration(Motion::Duration::Island);
        slide->setEasingCurve(Motion::settle());
        // Said again while the bolt is out: it goes on from where it is and only the words change.
        slide->setStartValue(m_reveal);
        slide->setEndValue(1.0);
        connect(slide, &QVariantAnimation::valueChanged, this, [this](const QVariant& value) {
            m_reveal = value.toReal();
            update();
        });
        slide->start(QAbstractAnimation::DeleteWhenStopped);
    }

    void Bolt::quiet()
    {
        if (m_slide) {
            m_slide->stop();
        }
        m_text.clear();
        setAccessibleName({});
        m_reveal = 0.0;
        update();
    }

    void Bolt::paintEvent(QPaintEvent*)
    {
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const auto place = tile();
        if (m_reveal > 0.0) {
            const auto brand = brandTokens(isDark());
            const bool rtl = isRightToLeft();
            const auto visual = [&](const QRectF& r) {
                return rtl ? QRectF(width() - r.right(), r.top(), r.width(), r.height()) : r;
            };
            const qreal room = s(4);
            const qreal full = width();
            const qreal home = place.width() + 2 * room;
            const QRectF strip(0, place.top() - room, home + (full - home) * m_reveal, home);
            const auto shape = Painter::boltPath(visual(strip), sf(Metrics::RadiusBoltStart), sf(Metrics::RadiusBoltEnd), rtl);
            painter.fillPath(shape, QColor(brand.door));
            painter.setClipPath(shape);
            painter.setOpacity(qBound(0.0, (m_reveal - 0.35) / 0.4, 1.0));
            const QRectF words(home + sf(8), strip.top(), full - home - sf(8 + 16), strip.height());
            painter.setFont(Type::bodyStrong());
            painter.setPen(QColor(brand.doorText));
            painter.drawText(visual(words),
                             QStyle::visualAlignment(layoutDirection(), Qt::AlignLeading | Qt::AlignVCenter) | Qt::TextSingleLine,
                             painter.fontMetrics().elidedText(m_text, Qt::ElideRight, qRound(words.width())));
            painter.setOpacity(1.0);
            painter.setClipping(false);
        }
        IconTheme::appIcon().paint(&painter, place);
    }
} // namespace Qafl::Quick
