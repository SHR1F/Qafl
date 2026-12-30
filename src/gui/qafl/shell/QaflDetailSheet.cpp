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

#include "gui/qafl/shell/QaflDetailSheet.h"

#include "gui/EntryPreviewWidget.h"
#include "gui/entry/EntryView.h"
#include "gui/qafl/settings/QaflSettings.h"
#include "gui/styles/qafl/QaflCards.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflPalette.h"

#include <QEvent>
#include <QPainter>
#include <QPointer>
#include <QScrollBar>
#include <QSplitter>
#include <QStyle>
#include <QStyleOptionSlider>
#include <QTimer>

namespace Qafl::Layout
{
    namespace
    {
        constexpr int PlainHandle = 5; // between the table and the details below it

        // A thin bar over the end of the list, there while the list moves or the pointer is on it. An ordinary
        // one would stand between the chosen row and the sheet that the row belongs to.
        class ListScrollBar final : public QScrollBar
        {
        public:
            explicit ListScrollBar(QTreeView* view)
                : QScrollBar(Qt::Vertical, view)
                , m_view(view)
            {
                setObjectName(QStringLiteral("qaflListScrollBar"));
                setFocusPolicy(Qt::NoFocus);
                setAttribute(Qt::WA_NoSystemBackground);
                setAttribute(Qt::WA_OpaquePaintEvent, false);
                setCursor(Qt::ArrowCursor);
                m_rest.setSingleShot(true);
                m_rest.setInterval(900);
                connect(&m_rest, &QTimer::timeout, this, &ListScrollBar::refresh);
                auto* bar = view->verticalScrollBar();
                connect(bar, &QScrollBar::rangeChanged, this, &ListScrollBar::follow);
                connect(bar, &QScrollBar::valueChanged, this, [this](int value) {
                    setValue(value);
                    m_rest.start();
                    refresh();
                });
                connect(this, &QScrollBar::valueChanged, bar, &QScrollBar::setValue);
                view->installEventFilter(this);
                follow();
            }

            void setUsed(bool used)
            {
                m_used = used;
                m_view->setVerticalScrollBarPolicy(used ? Qt::ScrollBarAlwaysOff : Qt::ScrollBarAsNeeded);
                follow();
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                switch (event->type()) {
                case QEvent::Resize:
                case QEvent::LayoutDirectionChange:
                    follow();
                    break;
                case QEvent::Enter:
                case QEvent::Leave:
                    QTimer::singleShot(0, this, &ListScrollBar::refresh);
                    break;
                default:
                    break;
                }
                return QScrollBar::eventFilter(watched, event);
            }

            void paintEvent(QPaintEvent*) override
            {
                QStyleOptionSlider option;
                initStyleOption(&option);
                const auto handle =
                    style()->subControlRect(QStyle::CC_ScrollBar, &option, QStyle::SC_ScrollBarSlider, this);
                const qreal width = Metrics::sf(underMouse() || isSliderDown() ? 8.0 : 5.0);
                const qreal gap = Metrics::sf(2.0);
                const QRectF body(isRightToLeft() ? gap : this->width() - gap - width,
                                  handle.top() + gap,
                                  width,
                                  qMax<qreal>(handle.height() - 2 * gap, 2 * width));
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                painter.setPen(Qt::NoPen);
                QColor ink(current().textSecondary);
                ink.setAlphaF(isHighContrast() ? 1.0F : isSliderDown() ? 0.75F : 0.45F);
                painter.setBrush(ink);
                painter.drawRoundedRect(body, width / 2.0, width / 2.0);
            }

        private:
            void follow()
            {
                const auto* bar = m_view->verticalScrollBar();
                setRange(bar->minimum(), bar->maximum());
                setPageStep(bar->pageStep());
                setSingleStep(bar->singleStep());
                setValue(bar->value());
                const auto area = m_view->viewport()->geometry();
                const int width = Metrics::s(12);
                setGeometry(
                    m_view->isRightToLeft() ? area.left() : area.right() + 1 - width, area.top(), width, area.height());
                raise();
                refresh();
            }

            void refresh()
            {
                setVisible(m_used && maximum() > minimum()
                           && (isHighContrast() || m_rest.isActive() || isSliderDown() || m_view->underMouse()));
            }

            QTreeView* const m_view;
            QTimer m_rest;
            bool m_used = false;
        };

        class DetailSheet final : public QObject
        {
        public:
            DetailSheet(QSplitter* splitter, EntryView* view, EntryPreviewWidget* page)
                : QObject(page)
                , m_splitter(splitter)
                , m_view(view)
                , m_page(page)
                , m_bar(new ListScrollBar(view))
            {
                page->installEventFilter(this);
                view->viewport()->installEventFilter(this);
                if (auto* handle = splitter->handle(1)) {
                    handle->installEventFilter(this);
                }
                connect(view->verticalScrollBar(), &QScrollBar::valueChanged, this, &DetailSheet::moveSeam);
                connect(view, &EntryView::entrySelectionChanged, this, &DetailSheet::moveSeam, Qt::QueuedConnection);
                connect(&Settings::changes(),
                        &Settings::Changes::listStyleChanged,
                        this,
                        &DetailSheet::refresh,
                        Qt::QueuedConnection);
                connect(&Settings::changes(),
                        &Settings::Changes::cardSortChanged,
                        this,
                        &DetailSheet::moveSeam,
                        Qt::QueuedConnection);
                installThemeRefresh(page, [this] {
                    refresh();
                    m_page->update();
                });
                refresh();
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                switch (event->type()) {
                case QEvent::ShowToParent:
                case QEvent::HideToParent:
                    if (watched == m_page) {
                        refresh();
                    }
                    break;
                case QEvent::Resize:
                case QEvent::LayoutDirectionChange:
                    moveSeam();
                    break;
                case QEvent::Paint:
                    if (watched == m_view->viewport()) {
                        // Rows change height and place in many ways, and each of them repaints the list.
                        if (m_split && seam() != m_seam) {
                            QMetaObject::invokeMethod(this, &DetailSheet::moveSeam, Qt::QueuedConnection);
                        }
                    } else if (m_split && watched == m_page) {
                        QPainter painter(m_page);
                        const bool open = m_seam.isValid();
                        Painter::drawSheet(painter,
                                           QRectF(m_page->rect()),
                                           m_page->isRightToLeft(),
                                           open ? m_seam.top() + 1.0 : -1.0,
                                           open ? m_seam.bottom() : -1.0);
                        return true;
                    } else if (m_split) {
                        paintHandle(qobject_cast<QWidget*>(watched));
                        return true;
                    }
                    break;
                default:
                    break;
                }
                return QObject::eventFilter(watched, event);
            }

        private:
            void refresh()
            {
                const bool split = isActive() && Settings::listStyle() == Settings::ListStyle::Cards
                                   && m_splitter->orientation() == Qt::Horizontal && !m_page->isHidden();
                if (split != m_split) {
                    m_split = split;
                    m_splitter->setHandleWidth(split ? 1 : PlainHandle);
                    const int inset = split ? Metrics::s(6) : 0;
                    m_page->setContentsMargins(inset, inset, inset, inset);
                    m_page->setAutoFillBackground(!split);
                    m_bar->setUsed(split);
                    Cards::setSplit(m_view, split);
                    if (auto* list = m_splitter->parentWidget()) {
                        list->setProperty("qaflNoSheet", split);
                        for (auto* parent = list->parentWidget(); parent; parent = parent->parentWidget()) {
                            if (parent->objectName() == QLatin1String("qaflSheet")) {
                                parent->update();
                                break;
                            }
                        }
                    }
                    m_page->update();
                }
                moveSeam();
            }

            // Where the chosen row meets the sheet, in the sheet's own coordinates.
            QRect seam() const
            {
                if (!m_split) {
                    return {};
                }
                const auto row = Cards::joinedRow(m_view);
                if (row.isEmpty()) {
                    return {};
                }
                const int top = m_view->viewport()->mapTo(m_splitter, row.topLeft()).y() - m_page->y();
                return QRect(0, top, 1, row.height()).intersected(m_page->rect());
            }

            void moveSeam()
            {
                const auto next = seam();
                if (next == m_seam) {
                    return;
                }
                const auto dirty = m_seam.united(next).adjusted(0, -2, 0, 2);
                m_seam = next;
                const int edge = Metrics::s(Metrics::RadiusSheet);
                m_page->update(m_page->isRightToLeft() ? m_page->width() - edge : 0, dirty.top(), edge, dirty.height());
                if (auto* handle = m_splitter->handle(1)) {
                    handle->update();
                }
            }

            void paintHandle(QWidget* handle)
            {
                const auto colors = current();
                QPainter painter(handle);
                painter.fillRect(handle->rect(), QColor(colors.bgWindow));
                if (m_seam.isValid()) {
                    const QRect part(0, m_seam.top() + m_page->y() - handle->y(), handle->width(), m_seam.height());
                    painter.fillRect(part, QColor(colors.bgSurface));
                    const QColor line(isHighContrast() ? colors.borderStrong : colors.borderSubtle);
                    painter.fillRect(QRect(part.left(), part.top(), part.width(), 1), line);
                    painter.fillRect(QRect(part.left(), part.bottom(), part.width(), 1), line);
                }
            }

            QSplitter* const m_splitter;
            EntryView* const m_view;
            EntryPreviewWidget* const m_page;
            ListScrollBar* const m_bar;
            QRect m_seam;
            bool m_split = false;
        };
    } // namespace

    void installDetailSheet(QSplitter* splitter, EntryView* view)
    {
        auto* page = splitter ? qobject_cast<EntryPreviewWidget*>(splitter->widget(1)) : nullptr;
        if (view && page) {
            new DetailSheet(splitter, view, page);
        }
    }
} // namespace Qafl::Layout
