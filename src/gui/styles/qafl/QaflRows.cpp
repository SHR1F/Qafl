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

#include "gui/styles/qafl/QaflRows.h"

#include "gui/Icons.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflType.h"

#include <QEvent>
#include <QKeyEvent>
#include <QPainter>
#include <QPainterPath>
#include <QStyle>
#include <QTextLayout>
#include <QVBoxLayout>
#include <QtMath>

#include <algorithm>
#include <utility>

namespace Qafl
{
    namespace
    {
        constexpr int GapHeight = 2;
        constexpr qreal InnerRadius = 5.0;

        QPainterPath segment(const QRectF& r, qreal top, qreal bottom)
        {
            const qreal limit = std::min(r.width(), r.height()) / 2.0;
            top = std::min(top, limit);
            bottom = std::min(bottom, limit);
            QPainterPath path(QPointF(r.left() + top, r.top()));
            path.lineTo(r.right() - top, r.top());
            path.arcTo(QRectF(r.right() - 2 * top, r.top(), 2 * top, 2 * top), 90, -90);
            path.lineTo(r.right(), r.bottom() - bottom);
            path.arcTo(QRectF(r.right() - 2 * bottom, r.bottom() - 2 * bottom, 2 * bottom, 2 * bottom), 0, -90);
            path.lineTo(r.left() + bottom, r.bottom());
            path.arcTo(QRectF(r.left(), r.bottom() - 2 * bottom, 2 * bottom, 2 * bottom), 270, -90);
            path.lineTo(r.left(), r.top() + top);
            path.arcTo(QRectF(r.left(), r.top(), 2 * top, 2 * top), 180, -90);
            path.closeSubpath();
            return path;
        }

        bool startsRightToLeft(const QString& text)
        {
            return text.isRightToLeft();
        }

        // One or more lines of words that stand at the row's start side, whatever language they are in.
        // Returns the height; draws only with a painter.
        qreal words(QPainter* painter,
                    const QRectF& rect,
                    const QString& text,
                    const QFont& font,
                    const QColor& color,
                    bool uiRightToLeft,
                    bool leftToRight,
                    int maxLines)
        {
            if (text.isEmpty() || rect.width() <= 0) {
                return 0;
            }
            QTextOption option;
            option.setTextDirection(leftToRight ? Qt::LeftToRight
                                                : (startsRightToLeft(text) ? Qt::RightToLeft : Qt::LeftToRight));
            option.setAlignment(Qt::AlignAbsolute | (uiRightToLeft ? Qt::AlignRight : Qt::AlignLeft));
            option.setWrapMode(maxLines == 1 ? QTextOption::NoWrap : QTextOption::WrapAtWordBoundaryOrAnywhere);
            const QFontMetricsF metrics(font);
            const QString shown = maxLines == 1 ? metrics.elidedText(text, Qt::ElideRight, rect.width()) : text;
            QTextLayout layout(shown, font);
            layout.setTextOption(option);
            layout.beginLayout();
            qreal y = 0;
            for (int line = 0; line < maxLines; ++line) {
                auto textLine = layout.createLine();
                if (!textLine.isValid()) {
                    break;
                }
                textLine.setLineWidth(rect.width());
                textLine.setPosition(QPointF(0, y));
                y += metrics.lineSpacing();
            }
            layout.endLayout();
            if (painter) {
                painter->setPen(color);
                layout.draw(painter, rect.topLeft());
            }
            return y;
        }

        constexpr int RowPadding = 14;
        constexpr int GlyphColumn = 28;
        constexpr int PictureSide = 32;
        constexpr int WordsGap = 12;
        constexpr int ArrowSide = 16;
        constexpr int MaxDetailLines = 4;
    } // namespace

    QPainterPath RowGroup::segment(const QRectF& row, bool first, bool last)
    {
        const qreal outer = Metrics::sf(Metrics::RadiusContainer);
        const qreal inner = Metrics::sf(InnerRadius);
        return Qafl::segment(row, first ? outer : inner, last ? outer : inner);
    }

    RowGroup::RowGroup(QWidget* parent)
        : QFrame(parent)
    {
        setFrameShape(QFrame::NoFrame);
    }

    void RowGroup::paintEvent(QPaintEvent*)
    {
        if (!isActive()) {
            return;
        }
        QList<QRect> gaps;
        for (auto* child : children()) {
            auto* widget = qobject_cast<QWidget*>(child);
            if (widget && !widget->isHidden() && dynamic_cast<RowGap*>(widget)) {
                gaps.append(widget->geometry());
            }
        }
        std::sort(gaps.begin(), gaps.end(), [](const QRect& a, const QRect& b) { return a.top() < b.top(); });

        const auto colors = current();
        const bool outlined = isHighContrast();
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setPen(outlined ? QPen(QColor(colors.borderSubtle), 1.0) : QPen(Qt::NoPen));
        painter.setBrush(QColor(colors.bgSurfaceAlt));
        qreal top = 0;
        for (qsizetype i = 0; i <= gaps.size(); ++i) {
            const bool last = i == gaps.size();
            const QRectF row(0, top, width(), (last ? height() : gaps[i].top()) - top);
            if (row.height() > 0) {
                const qreal inset = outlined ? 0.5 : 0.0;
                painter.drawPath(segment(row.adjusted(inset, inset, -inset, -inset), i == 0, last));
            }
            if (!last) {
                if (isDark()) {
                    // The card's own dark is too close to the rows' to show as a cut; the window's is not.
                    painter.fillRect(gaps[i], QColor(colors.bgWindow));
                }
                top = gaps[i].bottom() + 1;
            }
        }
    }

    RowGap::RowGap(QWidget* parent)
        : QWidget(parent)
    {
        setFixedHeight(Metrics::s(GapHeight));
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        setAttribute(Qt::WA_TransparentForMouseEvents);
    }

    RowList::RowList(QWidget* parent)
        : RowGroup(parent)
        , m_lines(new QVBoxLayout(this))
    {
        m_lines->setContentsMargins(0, 0, 0, 0);
        m_lines->setSpacing(0);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
        setVisible(false);
    }

    void RowList::addRow(QWidget* row)
    {
        insertRow(m_rows.size(), row);
    }

    void RowList::insertRow(qsizetype index, QWidget* row)
    {
        index = qBound<qsizetype>(0, index, m_rows.size());
        auto* gap = new RowGap(this);
        m_lines->insertWidget(int(index) * 2, row);
        m_lines->insertWidget(int(index) * 2, gap);
        m_gaps.insert(index, gap);
        m_rows.insert(index, row);
        row->installEventFilter(this);
        syncGaps();
    }

    void RowList::removeRow(QWidget* row)
    {
        const auto index = m_rows.indexOf(row);
        if (index < 0) {
            return;
        }
        m_rows.removeAt(index);
        delete m_gaps.takeAt(index);
        delete row;
        syncGaps();
    }

    void RowList::clearRows()
    {
        const auto rows = std::exchange(m_rows, {});
        const auto gaps = std::exchange(m_gaps, {});
        qDeleteAll(rows);
        qDeleteAll(gaps);
        syncGaps();
    }

    QList<QWidget*> RowList::rows() const
    {
        return m_rows;
    }

    bool RowList::eventFilter(QObject* watched, QEvent* event)
    {
        if (event->type() == QEvent::ShowToParent || event->type() == QEvent::HideToParent) {
            syncGaps();
        }
        return RowGroup::eventFilter(watched, event);
    }

    void RowList::syncGaps()
    {
        bool any = false;
        for (qsizetype i = 0; i < m_rows.size(); ++i) {
            const bool shown = !m_rows.at(i)->isHidden();
            m_gaps.at(i)->setVisible(shown && any);
            any = any || shown;
        }
        setVisible(any);
        update();
    }

    ListRow::ListRow(QWidget* parent)
        : QAbstractButton(parent)
    {
        setFocusPolicy(Qt::TabFocus);
        setAttribute(Qt::WA_Hover);
        setCursor(Qt::PointingHandCursor);
        QSizePolicy policy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        policy.setHeightForWidth(true);
        setSizePolicy(policy);
    }

    void ListRow::setGlyph(const QString& iconName)
    {
        m_glyph = iconName;
        update();
    }

    void ListRow::setPicture(const QPixmap& picture)
    {
        m_picture = picture;
        update();
    }

    void ListRow::setWords(const QString& title, const QString& detail)
    {
        m_detail = detail;
        setText(title);
        setAccessibleName(title);
        setAccessibleDescription(detail);
        updateGeometry();
        update();
    }

    void ListRow::setLeftToRight(bool title, bool detail)
    {
        m_titleLtr = title;
        m_detailLtr = detail;
        update();
    }

    void ListRow::setEnd(End end)
    {
        m_end = end;
        updateGeometry();
        update();
    }

    void ListRow::setEndText(const QString& text)
    {
        m_endText = text;
        updateGeometry();
        update();
    }

    void ListRow::setControl(QWidget* control)
    {
        if (m_control && m_control != control) {
            m_control->deleteLater();
        }
        m_control = control;
        m_controlOnHover = false;
        if (control) {
            control->setParent(this);
            control->show();
            placeControl();
        }
        updateGeometry();
        update();
    }

    void ListRow::setHoverControl(QWidget* control)
    {
        setControl(control);
        m_controlOnHover = control;
        placeControl();
        syncHoverControl();
    }

    void ListRow::syncHoverControl()
    {
        if (m_control && m_controlOnHover) {
            m_control->setVisible(isEnabled() && (m_hovered || hasFocus() || m_control->hasFocus()));
        }
    }

    bool ListRow::event(QEvent* event)
    {
        switch (event->type()) {
        case QEvent::HoverEnter:
        case QEvent::HoverLeave:
            m_hovered = event->type() == QEvent::HoverEnter;
            syncHoverControl();
            break;
        case QEvent::LayoutRequest:
            // Buttons came or went inside the control at the end.
            if (m_control && !m_controlOnHover && m_control->size() != m_control->sizeHint()) {
                placeControl();
                updateGeometry();
                update();
            }
            break;
        case QEvent::Hide:
            // A row that comes back under a pointer that has left would keep its button for good.
            m_hovered = false;
            syncHoverControl();
            break;
        case QEvent::EnabledChange: syncHoverControl(); break;
        default: break;
        }
        return QAbstractButton::event(event);
    }

    void ListRow::focusInEvent(QFocusEvent* event)
    {
        QAbstractButton::focusInEvent(event);
        syncHoverControl();
    }

    void ListRow::focusOutEvent(QFocusEvent* event)
    {
        QAbstractButton::focusOutEvent(event);
        syncHoverControl();
    }

    QWidget* ListRow::control() const
    {
        return m_control;
    }

    void ListRow::setDanger(bool danger)
    {
        m_danger = danger;
        update();
    }

    void ListRow::setPressable(bool pressable)
    {
        m_pressable = pressable;
        setFocusPolicy(pressable ? Qt::TabFocus : Qt::NoFocus);
        setCursor(pressable ? Qt::PointingHandCursor : Qt::ArrowCursor);
        update();
    }

    bool ListRow::hitButton(const QPoint& position) const
    {
        return m_pressable && QAbstractButton::hitButton(position);
    }

    QString ListRow::detail() const
    {
        return m_detail;
    }

    int ListRow::arrowWidth() const
    {
        return m_end != End::Nothing && m_pressable ? Metrics::s(ArrowSide) + Metrics::s(Metrics::Space3) : 0;
    }

    int ListRow::endWidth() const
    {
        const int gap = Metrics::s(Metrics::Space3);
        if (m_control) {
            return m_control->sizeHint().expandedTo(m_control->minimumSize()).boundedTo(m_control->maximumSize()).width()
                   + gap + arrowWidth();
        }
        int width = 0;
        if (!m_endText.isEmpty()) {
            width += QFontMetrics(Type::listSecondary()).horizontalAdvance(m_endText) + gap;
        }
        return width + arrowWidth();
    }

    // In left-to-right coordinates; the caller mirrors it.
    QRect ListRow::wordsRect(int width) const
    {
        int left = Metrics::s(RowPadding);
        if (!m_picture.isNull()) {
            left += Metrics::s(PictureSide) + Metrics::s(WordsGap);
        } else if (!m_glyph.isEmpty()) {
            left += Metrics::s(GlyphColumn) + Metrics::s(WordsGap);
        }
        return {left, 0, qMax(0, width - left - Metrics::s(RowPadding) - endWidth()), height()};
    }

    bool ListRow::hasHeightForWidth() const
    {
        return true;
    }

    int ListRow::heightForWidth(int width) const
    {
        const auto rect = wordsRect(width);
        const qreal title = QFontMetricsF(Type::listTitle()).lineSpacing();
        const qreal detail = words(
            nullptr, QRectF(0, 0, rect.width(), 0), m_detail, Type::listSecondary(), {}, false, m_detailLtr, MaxDetailLines);
        const int least = m_detail.isEmpty() ? Metrics::d(48, 46, 42) : Metrics::d(58, 54, 48);
        const int control = m_control ? m_control->sizeHint().height() + Metrics::s(12) : 0;
        return qMax(qMax(least, control), qCeil(title + detail) + Metrics::s(18));
    }

    QSize ListRow::sizeHint() const
    {
        const int width = qMax(Metrics::s(240), this->width());
        return {width, heightForWidth(width)};
    }

    QSize ListRow::minimumSizeHint() const
    {
        return {Metrics::s(120), Metrics::d(48, 46, 42)};
    }

    void ListRow::placeControl()
    {
        if (!m_control) {
            return;
        }
        const auto size =
            m_control->sizeHint().expandedTo(m_control->minimumSize()).boundedTo(m_control->maximumSize());
        const QRect logical(
            width() - Metrics::s(RowPadding) - arrowWidth() - size.width(), (height() - size.height()) / 2, size.width(), size.height());
        m_control->setGeometry(QStyle::visualRect(layoutDirection(), rect(), logical));
    }

    void ListRow::resizeEvent(QResizeEvent* event)
    {
        QAbstractButton::resizeEvent(event);
        placeControl();
    }

    void ListRow::changeEvent(QEvent* event)
    {
        QAbstractButton::changeEvent(event);
        if (event->type() == QEvent::LayoutDirectionChange || event->type() == QEvent::FontChange) {
            placeControl();
            updateGeometry();
        }
    }

    void ListRow::keyPressEvent(QKeyEvent* event)
    {
        if ((event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) && !event->isAutoRepeat() && m_pressable) {
            click();
            event->accept();
            return;
        }
        QAbstractButton::keyPressEvent(event);
    }

    void ListRow::paintEvent(QPaintEvent*)
    {
        const auto colors = current();
        const bool rtl = isRightToLeft();
        const auto visual = [this](const QRect& logical) {
            return QStyle::visualRect(layoutDirection(), rect(), logical);
        };
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setRenderHint(QPainter::SmoothPixmapTransform);

        const auto* group = parentWidget();
        const bool first = !group || y() <= 0;
        const bool last = !group || geometry().bottom() >= group->height() - 1;
        const bool lit = isEnabled() && m_pressable && (isDown() || underMouse());
        if (lit) {
            painter.setPen(Qt::NoPen);
            painter.setBrush(QColor(isDown() ? colors.bgControlHover : colors.bgControl));
            painter.drawPath(RowGroup::segment(QRectF(rect()), first, last));
        }
        if (Painter::shouldDrawFocusRing(this)) {
            const qreal ring = focusRingWidth();
            painter.setPen(QPen(QColor(colors.accent), ring));
            painter.setBrush(Qt::NoBrush);
            const qreal inset = ring / 2.0 + 1.0;
            painter.drawPath(RowGroup::segment(QRectF(rect()).adjusted(inset, inset, -inset, -inset), first, last));
        }

        const QColor quiet(!isEnabled() ? colors.textDisabled : m_danger ? colors.danger : colors.textSecondary);
        const QColor loud(!isEnabled() ? colors.textDisabled : m_danger ? colors.danger : colors.textPrimary);
        if (!m_picture.isNull()) {
            const int side = Metrics::s(PictureSide);
            painter.drawPixmap(visual({Metrics::s(RowPadding), (height() - side) / 2, side, side}), m_picture);
        } else if (!m_glyph.isEmpty()) {
            const int side = Metrics::s(18);
            const QRect at(Metrics::s(RowPadding) + (Metrics::s(GlyphColumn) - side) / 2, (height() - side) / 2, side, side);
            icons()->icon(m_glyph, true, quiet).paint(&painter, visual(at));
        }

        const auto area = wordsRect(width());
        const auto titleFont = Type::listTitle();
        const auto detailFont = Type::listSecondary();
        const qreal titleHeight = QFontMetricsF(titleFont).lineSpacing();
        const qreal detailHeight = words(
            nullptr, QRectF(0, 0, area.width(), 0), m_detail, detailFont, {}, rtl, m_detailLtr, MaxDetailLines);
        const qreal top = (height() - titleHeight - detailHeight) / 2.0;
        const QRectF block(visual(area));
        words(&painter, {block.left(), top, block.width(), titleHeight}, text(), titleFont, loud, rtl, m_titleLtr, 1);
        words(&painter,
              {block.left(), top + titleHeight, block.width(), detailHeight},
              m_detail,
              detailFont,
              QColor(isEnabled() ? colors.textSecondary : colors.textDisabled),
              rtl,
              m_detailLtr,
              MaxDetailLines);

        int end = width() - Metrics::s(RowPadding);
        if (m_end != End::Nothing && m_pressable) {
            const int side = Metrics::s(ArrowSide);
            end -= side;
            const auto name = m_end == End::Outside  ? QStringLiteral("external-link")
                              : m_end == End::Unfold ? QStringLiteral("chevron-down")
                              : rtl                  ? QStringLiteral("chevron-left")
                                                     : QStringLiteral("chevron-right");
            const QRect at = visual({end, (height() - side) / 2, side, side});
            painter.save();
            if (m_end == End::Unfold && isChecked()) {
                painter.translate(0, 2 * QRectF(at).center().y());
                painter.scale(1, -1);
            }
            icons()->icon(name, true, QColor(colors.textSecondary)).paint(&painter, at);
            painter.restore();
            end -= Metrics::s(Metrics::Space3);
        }
        if (!m_endText.isEmpty() && !m_control) {
            painter.setFont(detailFont);
            painter.setPen(QColor(isEnabled() ? colors.textSecondary : colors.textDisabled));
            const int width = QFontMetrics(detailFont).horizontalAdvance(m_endText);
            painter.drawText(visual({end - width, 0, width + 1, height()}), Qt::AlignCenter | Qt::TextSingleLine, m_endText);
        }
    }
} // namespace Qafl
