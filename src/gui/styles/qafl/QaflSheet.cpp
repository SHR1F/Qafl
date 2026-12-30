/*
 *  Copyright (C) 2026 Qafl contributors
 *  SPDX-License-Identifier: GPL-2.0-or-later
 */

#include "QaflSheet.h"

#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflSmallWindow.h"
#include "gui/styles/qafl/QaflType.h"

#include <QApplication>
#include <QColorDialog>
#include <QElapsedTimer>
#include <QEvent>
#include <QFileDialog>
#include <QFontDialog>
#include <QLabel>
#include <QLayout>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QProgressDialog>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QThread>
#include <QTimer>
#include <QVBoxLayout>
#include <QWindow>
#include <QWizard>

namespace Qafl::Sheet
{
    namespace
    {
        constexpr qreal Radius = 20.0;
        constexpr int NarrowRoom = 420; // the sheet itself, as SmallWindow counts it
        constexpr int WideRoom = 760;
        constexpr int SmallHost = 700; // a window lower than this may be covered whole
        constexpr int OpeningMs = 250; // until then a sheet still finds its size
        constexpr int Edge = 8; // where the mouse can take a sheet that may be resized
        constexpr auto DressedMark = "qaflDressed";

        std::function<void(QWidget*)> g_arrange;

        // A window of its own kind, and whatever else it asked for: to stay on top, for one.
        void giveUpTitleBar(QWidget* window)
        {
            window->setWindowFlags((window->windowFlags() & ~Qt::WindowType_Mask) | Qt::Dialog | Qt::FramelessWindowHint
                                   | Qt::NoDropShadowWindowHint);
        }

        // What is inside goes to the edges of the sheet and brings its own words.
        bool fillsSheet(const QWidget* window)
        {
            return window && window->property("qaflFillsSheet").toBool();
        }

        // The window it belongs to, while that one is on the screen.
        QWidget* hostOf(const QWidget* window)
        {
            auto* host = window->parentWidget() ? window->parentWidget()->window() : nullptr;
            return host && host->isVisible() && !host->isMinimized() ? host : nullptr;
        }

        // `level` counts the event loops that ran when the window was made. More of them now means that something
        // it opened has not returned yet, and that code still uses it.
        void deleteAtLevel(QDialog* window, int level)
        {
            if (QThread::currentThread()->loopLevel() <= level) {
                window->deleteLater();
            } else {
                QTimer::singleShot(50, window, [window, level] { deleteAtLevel(window, level); });
            }
        }

        bool hasSheet(const QWidget* window)
        {
            return qobject_cast<const SmallWindow*>(window) || isDressed(window);
        }

        // Dims the window underneath, so the eye stays on the question.
        class Veil final : public QWidget
        {
        public:
            explicit Veil(QWidget* window)
                : QWidget(window)
            {
                setAttribute(Qt::WA_TransparentForMouseEvents);
                setGeometry(window->rect());
                window->installEventFilter(this);
                raise();
                show();
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (event->type() == QEvent::Resize) {
                    setGeometry(static_cast<QWidget*>(watched)->rect());
                }
                return QWidget::eventFilter(watched, event);
            }

            void paintEvent(QPaintEvent*) override
            {
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                painter.setPen(Qt::NoPen);
                painter.setBrush(isHighContrast() ? QColor(0, 0, 0, 160)
                                 : isDark()       ? QColor(0, 0, 0, 120)
                                                  : QColor(28, 24, 18, 82));
                if (hasSheet(parentWidget())) { // a sheet over a sheet: not its shadow
                    const qreal edge = Metrics::sf(Shadow);
                    painter.drawRoundedRect(QRectF(rect()).adjusted(edge, edge, -edge, -edge), Metrics::sf(Radius), Metrics::sf(Radius));
                } else {
                    painter.drawRect(rect());
                }
            }
        };

        class Dresser final : public QObject
        {
        public:
            explicit Dresser(QWidget* window)
                : QObject(window)
                , m_window(window)
                , m_title(new QLabel(window))
            {
                window->setProperty(DressedMark, true);
                giveUpTitleBar(window);
                window->setAttribute(Qt::WA_TranslucentBackground);
                m_title->setObjectName(QStringLiteral("qaflSmallWindowTitle"));
                m_title->setTextFormat(Qt::PlainText);
                m_title->setWordWrap(true);
                m_title->setAttribute(Qt::WA_TransparentForMouseEvents);
                m_title->setProperty("qaflSecondary", false); // not one of the quiet texts of the window
                m_title->hide();
                window->installEventFilter(this);
                installThemeRefresh(m_title, [this] { paintTitle(); });
            }

            ~Dresser() override
            {
                delete m_dim;
            }

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (m_scroll && watched == m_scroll->widget()) {
                    if (event->type() == QEvent::LayoutRequest) { // a scroll area keeps this to itself
                        QTimer::singleShot(0, this, [this] { fit(); });
                    }
                    return false;
                }
                if (watched != m_window || m_delivering || !m_window->isWindow()
                    || !(m_window->windowFlags() & Qt::FramelessWindowHint)) {
                    return false;
                }
                switch (event->type()) {
                case QEvent::Paint:
                    paint(m_window);
                    return true;
                case QEvent::Show:
                    if (!event->spontaneous()) {
                        putInOrder();
                        dim();
                        deliver(event);
                        m_shown.start();
                        fit();
                        QTimer::singleShot(0, m_window, [this] { Painter::forgetKeys(m_window); });
                        return true;
                    }
                    break;
                case QEvent::Hide:
                    if (!event->spontaneous()) {
                        delete m_dim;
                    }
                    break;
                case QEvent::LayoutRequest:
                    if (m_window->isVisible() && m_ordered) {
                        // A question of Qt would count its own size again here, and stop its words from wrapping.
                        if (!qobject_cast<QMessageBox*>(m_window.data())) {
                            deliver(event);
                        }
                        fit();
                        return true;
                    }
                    break;
                case QEvent::Resize:
                    placeTitle();
                    if (qobject_cast<QProgressDialog*>(m_window.data()) && m_ordered) { // it puts its parts where it likes
                        deliver(event);
                        m_window->layout()->setGeometry(m_window->contentsRect());
                        return true;
                    }
                    break;
                case QEvent::WindowTitleChange:
                    m_title->setText(m_window->windowTitle());
                    if (m_ordered) {
                        makeRoom();
                    }
                    break;
                case QEvent::MouseButtonPress:
                    return grabbed(static_cast<QMouseEvent*>(event));
                case QEvent::MouseMove:
                    if (m_resizable) {
                        m_window->setCursor(cursorFor(edgesAt(static_cast<QMouseEvent*>(event)->pos())));
                    }
                    break;
                case QEvent::Leave:
                    if (m_resizable) {
                        m_window->unsetCursor();
                    }
                    break;
                default:
                    break;
                }
                return false;
            }

        private:
            // The window's own handling first, and then ours.
            void deliver(QEvent* event)
            {
                m_delivering = true;
                QCoreApplication::sendEvent(m_window, event);
                m_delivering = false;
                if (m_ordered) { // the window may have resized itself meanwhile
                    placeTitle();
                }
            }

            void putInOrder()
            {
                if (m_ordered) {
                    return;
                }
                m_ordered = true;
                const QSize asked = m_window->size();
                m_title->setText(m_window->windowTitle());
                Type::startWithLanguage(m_title);
                Type::apply(m_title, Type::pageTitle);
                paintTitle();
                if (auto* layout = m_window->layout()) {
                    layout->setContentsMargins(0, 0, 0, 0);
                    layout->setSpacing(qMax(layout->spacing(), Metrics::s(10)));
                }
                if (g_arrange) {
                    g_arrange(m_window);
                }
                for (auto* area : m_window->findChildren<QAbstractScrollArea*>()) {
                    if (area->window() == m_window) {
                        Painter::seeThrough(area->verticalScrollBar());
                        Painter::seeThrough(area->horizontalScrollBar());
                    }
                }
                auto* layout = m_window->layout();
                const int room = m_window->property("qaflSheetRoom").toInt();
                m_width = room > 0 ? Metrics::s(room)
                                   : qBound(Metrics::s(NarrowRoom), asked.width() + 2 * padding(), Metrics::s(WideRoom));
                if (layout) {
                    m_width = qMax(m_width, layout->totalMinimumSize().width() + 2 * padding());
                    m_resizable = !m_window->property("qaflFits").toBool() && layout->expandingDirections() & Qt::Vertical
                                  && !qobject_cast<QMessageBox*>(m_window.data());
                }
                m_width += Metrics::s(2 * Shadow);
                m_height = m_resizable ? asked.height() + 2 * (Metrics::s(Shadow) + padding()) : 0;
                m_window->setMinimumSize(0, 0);
                m_window->setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
                m_window->setMouseTracking(m_resizable);
                makeRoom();
            }

            int padding() const
            {
                return fillsSheet(m_window) ? 0 : Metrics::s(Padding);
            }

            // The title stands in the margin of the window, above whatever layout the window has.
            void makeRoom()
            {
                const int side = Metrics::s(Shadow) + padding();
                const bool titled = !m_title->text().isEmpty() && !fillsSheet(m_window);
                m_title->setVisible(titled);
                const int width = qMax(m_window->width(), m_width) - 2 * side;
                m_titleHeight = titled ? m_title->heightForWidth(width) : 0;
                const QMargins margins(side, side + m_titleHeight + (titled ? Metrics::s(Gap) : 0), side, side);
                if (m_window->contentsMargins() != margins) {
                    m_window->setContentsMargins(margins);
                }
                placeTitle();
            }

            void placeTitle()
            {
                const int side = Metrics::s(Shadow + Padding);
                m_title->setGeometry(side, side, m_window->width() - 2 * side, m_titleHeight);
            }

            // As wide as it was made, as high as its words need.
            void fit()
            {
                auto* layout = m_window->layout();
                if (!layout || !m_window->isVisible()) {
                    return;
                }
                if (qobject_cast<QMessageBox*>(m_window.data())) { // it fixes its own size when it is shown
                    m_window->setMinimumSize(0, 0);
                    m_window->setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
                    for (const auto* name : {"qt_msgbox_label", "qt_msgbox_informativelabel"}) {
                        if (auto* words = m_window->findChild<QLabel*>(QLatin1String(name)); words && !words->wordWrap()) {
                            words->setWordWrap(true);
                        }
                    }
                    layout->activate();
                }
                if (m_window->property("qaflFits").toBool() && !m_scroll
                    && layout->totalHeightForWidth(m_width) > mostHeight()) {
                    layout = scrollInstead();
                }
                const int width = m_resizable && m_placed ? qMax(m_window->width(), m_width) : m_width;
                const int needed = m_scroll                      ? heightWithScroll(layout)
                                   : layout->hasHeightForWidth() ? layout->totalHeightForWidth(width)
                                                                 : layout->totalSizeHint().height();
                const int height = m_resizable ? qMax(m_placed ? m_window->height() : m_height, layout->totalMinimumSize().height())
                                               : needed;
                if (m_placed && QSize(width, height) == m_window->size()) {
                    return;
                }
                if (m_placed && m_resizable) {
                    m_window->resize(width, height);
                    return;
                }
                const bool settled = m_placed && m_shown.hasExpired(OpeningMs);
                if (settled && m_window->pos() != m_put) { // it was dragged there
                    m_home = m_window->pos();
                }
                m_window->resize(width, m_window->height());
                place(m_window, height);
                if (settled) {
                    stayAt(m_home);
                } else {
                    m_home = m_window->pos();
                }
                m_put = m_window->pos();
                m_placed = true;
            }

            // What opens further down, or a line that something was wrong, must not move what is above it as long
            // as there is room below. And once it is gone, the sheet stands where it stood.
            void stayAt(const QPoint& home)
            {
                const auto* host = hostOf(m_window);
                const auto* screen = host && host->screen() ? host->screen() : m_window->screen();
                if (!screen) {
                    return;
                }
                const auto room = screen->availableGeometry();
                const int bottom = host ? qMin(room.bottom(), host->mapToGlobal(host->rect().bottomLeft()).y()) : room.bottom();
                QRect frame = m_window->geometry();
                frame.moveTopLeft(home);
                if (frame.bottom() > bottom) {
                    frame.moveBottom(qMin(frame.bottom(), qMax(bottom, m_window->geometry().bottom())));
                }
                m_window->move(frame.left(), qMax(room.top(), frame.top()));
            }

            // Not past the screen, and not past the window it belongs to unless that one is small.
            int mostHeight() const
            {
                const auto* host = hostOf(m_window);
                const auto* screen = host && host->screen() ? host->screen() : m_window->screen();
                const int most = screen ? screen->availableGeometry().height() : QWIDGETSIZE_MAX;
                return host ? qMin(most, qMax(host->height(), Metrics::s(SmallHost))) : most;
            }

            int heightWithScroll(const QLayout* layout) const
            {
                const auto* inside = m_scroll->widget()->layout();
                const int width = m_scroll->viewport()->width();
                const int whole = inside->hasHeightForWidth() ? inside->totalHeightForWidth(width) : inside->totalSizeHint().height();
                return qMin(mostHeight(), layout->totalSizeHint().height() - m_scroll->sizeHint().height() + whole);
            }

            // Without room for the whole sheet, on a small screen at a large scale or once more of it unfolds,
            // what is inside scrolls.
            QLayout* scrollInstead()
            {
                auto* all = m_window->layout();
                // The line of buttons stays in view below it.
                auto* last = all->itemAt(all->count() - 1);
                auto* buttons = last && last->layout() ? all->takeAt(all->count() - 1)->layout() : nullptr;
                auto* inside = new QWidget;
                inside->setLayout(all); // brings its widgets along
                auto* scroll = new QScrollArea(m_window);
                scroll->setFrameShape(QFrame::NoFrame);
                scroll->setWidgetResizable(true);
                scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
                scroll->viewport()->setAutoFillBackground(false);
                Painter::seeThrough(scroll->verticalScrollBar());
                scroll->setWidget(inside);
                inside->setAutoFillBackground(false); // the sheet shows through
                inside->setMinimumSize(1, 1); // as high as its words need at this width, and not at the narrowest one
                auto* lines = new QVBoxLayout(m_window);
                lines->setContentsMargins(0, 0, 0, 0);
                lines->setSizeConstraint(QLayout::SetNoConstraint);
                lines->setSpacing(all->spacing());
                lines->addWidget(scroll, 1);
                if (buttons) {
                    buttons->setParent(nullptr);
                    lines->addLayout(buttons);
                }
                scroll->setMinimumHeight(0);
                QTimer::singleShot(0, scroll, [scroll] { scroll->verticalScrollBar()->setValue(0); });
                scroll->show();
                m_scroll = scroll;
                inside->installEventFilter(this);
                return lines;
            }

            void dim()
            {
                if (m_window->isModal() && !m_dim) {
                    m_dim = dimHost(m_window);
                }
            }

            void paintTitle()
            {
                auto palette = m_title->palette();
                palette.setColor(QPalette::All, QPalette::WindowText, QColor(current().textPrimary));
                m_title->setPalette(palette);
            }

            Qt::Edges edgesAt(const QPoint& at) const
            {
                const int shadow = Metrics::s(Shadow);
                const auto sheet = m_window->rect().adjusted(shadow, shadow, -shadow, -shadow);
                const int edge = Metrics::s(Edge);
                Qt::Edges edges;
                if (!sheet.adjusted(-edge, -edge, edge, edge).contains(at)) {
                    return edges;
                }
                edges.setFlag(Qt::LeftEdge, at.x() < sheet.left() + edge);
                edges.setFlag(Qt::RightEdge, at.x() > sheet.right() - edge);
                edges.setFlag(Qt::TopEdge, at.y() < sheet.top() + edge);
                edges.setFlag(Qt::BottomEdge, at.y() > sheet.bottom() - edge);
                return edges;
            }

            static QCursor cursorFor(Qt::Edges edges)
            {
                if (edges == (Qt::LeftEdge | Qt::TopEdge) || edges == (Qt::RightEdge | Qt::BottomEdge)) {
                    return Qt::SizeFDiagCursor;
                }
                if (edges == (Qt::RightEdge | Qt::TopEdge) || edges == (Qt::LeftEdge | Qt::BottomEdge)) {
                    return Qt::SizeBDiagCursor;
                }
                if (edges & (Qt::LeftEdge | Qt::RightEdge)) {
                    return Qt::SizeHorCursor;
                }
                return edges ? Qt::SizeVerCursor : Qt::ArrowCursor;
            }

            // The empty parts of the sheet move it, as a title bar would, and its edges resize it.
            bool grabbed(const QMouseEvent* event)
            {
                auto* handle = m_window->windowHandle();
                if (event->button() != Qt::LeftButton || !handle) {
                    return false;
                }
                if (const auto edges = m_resizable ? edgesAt(event->pos()) : Qt::Edges()) {
                    handle->startSystemResize(edges);
                } else {
                    handle->startSystemMove();
                }
                return false;
            }

            QPointer<QWidget> m_window;
            QLabel* m_title;
            QPointer<QWidget> m_dim;
            QPointer<QScrollArea> m_scroll;
            QElapsedTimer m_shown;
            QPoint m_home; // where it opened, or where it was dragged to
            QPoint m_put; // where it was put last
            int m_titleHeight = 0;
            int m_width = 0;
            int m_height = 0;
            bool m_ordered = false;
            bool m_placed = false;
            bool m_resizable = false;
            bool m_delivering = false;
        };

        // Dialogs of KeePassXC and of Qt get their shape when they say their name for the first time. At that
        // moment there is no window of the system yet, so it can still be one without a title bar.
        class Watch final : public QObject
        {
        public:
            using QObject::QObject;

        protected:
            bool eventFilter(QObject* watched, QEvent* event) override
            {
                if (event->type() == QEvent::WindowTitleChange && isActive()) {
                    auto* dialog = qobject_cast<QDialog*>(watched);
                    if (dialog && wants(dialog)) {
                        dress(dialog);
                    }
                }
                return false;
            }

        private:
            static bool wants(const QDialog* dialog)
            {
                return !qobject_cast<const SmallWindow*>(dialog) && !qobject_cast<const QFileDialog*>(dialog)
                       && !qobject_cast<const QColorDialog*>(dialog) && !qobject_cast<const QFontDialog*>(dialog)
                       && !qobject_cast<const QWizard*>(dialog) && dialog->windowType() != Qt::Popup
                       && !dialog->inherits("QAbstractPrintDialog") && !dialog->inherits("QPrintPreviewDialog");
            }
        };
    } // namespace

    void paint(QWidget* window)
    {
        const auto colors = current();
        QPainter painter(window);
        painter.setRenderHint(QPainter::Antialiasing);
        const qreal shadow = Metrics::sf(Shadow);
        const QRectF sheet = QRectF(window->rect()).adjusted(shadow, shadow, -shadow, -shadow);
        const qreal radius = Metrics::sf(Radius);
        if (!isHighContrast()) {
            painter.setPen(Qt::NoPen);
            const int rings = 12;
            for (int i = rings; i > 0; --i) {
                const qreal grow = shadow * 0.8 * i / rings;
                painter.setBrush(QColor(0, 0, 0, isDark() ? 11 : 5));
                painter.drawRoundedRect(sheet.adjusted(-grow, -grow, grow, grow).translated(0, shadow * 0.2), radius + grow, radius + grow);
            }
        }
        painter.setPen(QPen(QColor(isHighContrast() ? colors.borderStrong : colors.borderSubtle), isHighContrast() ? 2.0 : 1.0));
        painter.setBrush(QColor(colors.bgSurface));
        painter.drawRoundedRect(sheet.adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);
    }

    QWidget* dimHost(const QWidget* window)
    {
        auto* host = hostOf(window);
        return host ? new Veil(host) : nullptr;
    }

    void place(QWidget* window, int height)
    {
        const auto* host = hostOf(window);
        const auto* screen = host && host->screen() ? host->screen() : window->screen();
        const QRect room = screen ? screen->availableGeometry() : QRect();
        // A list gives way before the sheet grows past the window it belongs to, or past the screen. A sheet over
        // a smaller sheet may be larger than that one.
        const bool bounded = host && !hasSheet(host) && !window->property("qaflFits").toBool();
        const int most = bounded ? qMin(host->height(), room.height()) : room.height();
        if (most > 0 && window->layout()) {
            height = qMin(height, qMax(window->layout()->totalMinimumSize().height(), most - Metrics::s(2 * Metrics::Space4)));
        }
        window->resize(window->width(), height);
        QRect frame(QPoint(), window->size());
        frame.moveCenter(host ? host->mapToGlobal(host->rect().center()) : room.center());
        if (!room.isEmpty()) {
            frame.moveLeft(qBound(room.left(), frame.left(), qMax(room.left(), room.right() - frame.width())));
            frame.moveTop(qBound(room.top(), frame.top(), qMax(room.top(), room.bottom() - frame.height())));
        }
        window->move(frame.topLeft());
    }

    QPainterPath shapeInside(const QWidget* part)
    {
        QPainterPath shape;
        const auto* window = part->window();
        const QRectF whole(part->rect());
        if (!window || !isDressed(window) || !fillsSheet(window)) {
            shape.addRect(whole);
            return shape;
        }
        // The whole sheet's own round shape, moved to where this part stands, and only what is inside both.
        const int shadow = Metrics::s(Shadow);
        const QRectF sheet(QRect(part->mapFrom(window, QPoint(shadow, shadow)), window->size() - QSize(2 * shadow, 2 * shadow)));
        shape.addRoundedRect(sheet, Metrics::sf(Radius), Metrics::sf(Radius));
        if (!whole.contains(sheet)) {
            QPainterPath mine;
            mine.addRect(whole);
            shape = shape.intersected(mine);
        }
        return shape;
    }

    void dress(QWidget* window)
    {
        if (!isActive() || !window || !window->isWindow() || window->testAttribute(Qt::WA_WState_Created)) {
            return;
        }
        if (isDressed(window)) { // its own code chose other flags since then
            giveUpTitleBar(window);
            return;
        }
        new Dresser(window);
    }

    bool isDressed(const QWidget* window)
    {
        return window && window->property(DressedMark).toBool();
    }

    void deleteAfterUse(QDialog* window)
    {
        const int level = QThread::currentThread()->loopLevel();
        QObject::connect(window, &QDialog::finished, window, [window, level] {
            for (auto* inner : window->findChildren<QDialog*>()) {
                if (inner->isVisible() && !inner->close()) {
                    inner->done(QDialog::Rejected);
                }
            }
            deleteAtLevel(window, level);
        });
    }

    void dressDialogs(std::function<void(QWidget*)> arrange)
    {
        g_arrange = std::move(arrange);
        static QPointer<Watch> watch;
        if (!watch) {
            watch = new Watch(qApp);
            qApp->installEventFilter(watch);
        }
    }
} // namespace Qafl::Sheet
