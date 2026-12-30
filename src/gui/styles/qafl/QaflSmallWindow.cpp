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

#include "QaflSmallWindow.h"

#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflPainter.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflType.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScreen>
#include <QStyle>
#include <QVBoxLayout>
#include <QWindow>

namespace Qafl
{
    namespace
    {
        constexpr int Shadow = 26;
        constexpr int Padding = 24;
        constexpr qreal Radius = 20.0;

        void color(QLabel* label, QRgb ink)
        {
            auto palette = label->palette();
            palette.setColor(QPalette::All, QPalette::WindowText, QColor(ink));
            label->setPalette(palette);
        }
    } // namespace

    // Dims the window underneath, so the eye stays on the question.
    class SmallWindow::Veil final : public QWidget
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
            painter.fillRect(rect(), isHighContrast() ? QColor(0, 0, 0, 160) : isDark() ? QColor(0, 0, 0, 120) : QColor(28, 24, 18, 82));
        }
    };

    SmallWindow::SmallWindow(QWidget* parent, const QString& title, Width width)
        : QDialog(parent, Qt::Dialog | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint)
        , m_title(new QLabel(this))
        , m_body(new QVBoxLayout)
        , m_buttons(new QHBoxLayout)
        , m_buttonsHost(new QWidget(this))
    {
        setModal(true);
        setAttribute(Qt::WA_TranslucentBackground);
        const int room = width == Width::Narrow ? 420 : width == Width::Usual ? 500 : 640;
        setFixedWidth(Metrics::s(room + 2 * Shadow));

        auto* sheet = new QVBoxLayout(this);
        const int side = Metrics::s(Shadow + Padding);
        sheet->setContentsMargins(side, side, side, side);
        sheet->setSpacing(Metrics::s(14));
        // The width is the window's, the height follows the words in place().
        sheet->setSizeConstraint(QLayout::SetNoConstraint);
        m_title->setObjectName(QStringLiteral("qaflSmallWindowTitle"));
        m_title->setTextFormat(Qt::PlainText);
        m_title->setWordWrap(true);
        m_title->setAlignment(Qt::AlignLeading | Qt::AlignVCenter);
        Type::apply(m_title, Type::pageTitle);
        sheet->addWidget(m_title);
        m_body->setContentsMargins(0, 0, 0, 0);
        m_body->setSpacing(Metrics::s(14));
        sheet->addLayout(m_body);
        m_buttonsHost->hide();
        auto* line = new QHBoxLayout(m_buttonsHost);
        line->setContentsMargins(0, Metrics::s(4), 0, 0);
        line->setSpacing(0);
        m_buttons->setSpacing(Metrics::s(Metrics::Space2));
        line->addLayout(m_buttons);
        line->addStretch(1);
        sheet->addWidget(m_buttonsHost);
        setTitle(title);
        installThemeRefresh(this, [this] {
            color(m_title, current().textPrimary);
            update();
        });
        color(m_title, current().textPrimary);
    }

    SmallWindow::~SmallWindow()
    {
        delete m_veil;
    }

    void SmallWindow::setTitle(const QString& title)
    {
        setWindowTitle(title);
        setAccessibleName(title);
        m_title->setText(title);
        m_title->setVisible(!title.isEmpty());
    }

    void SmallWindow::setTitleLeftToRight(bool leftToRight)
    {
        m_title->setLayoutDirection(leftToRight ? Qt::LeftToRight : layoutDirection());
        m_title->setAlignment(Qt::AlignVCenter | Qt::AlignAbsolute | (isRightToLeft() ? Qt::AlignRight : Qt::AlignLeft));
    }

    QVBoxLayout* SmallWindow::body() const
    {
        return m_body;
    }

    QLabel* SmallWindow::addText(const QString& text)
    {
        auto* label = new QLabel(text, this);
        label->setTextFormat(Qt::PlainText);
        label->setWordWrap(true);
        label->setAlignment(Qt::AlignLeading | Qt::AlignTop);
        Type::apply(label, Type::body);
        color(label, current().textSecondary);
        installThemeRefresh(label, [label] { color(label, current().textSecondary); });
        m_body->addWidget(label);
        return label;
    }

    QPushButton* SmallWindow::add(const QString& text, const char* look)
    {
        auto* button = new QPushButton(text, m_buttonsHost);
        button->setProperty(look, true);
        button->setAccessibleName(text);
        button->setAutoDefault(false);
        button->setMinimumHeight(Metrics::buttonHeight());
        Type::apply(button, Type::controlLabel);
        m_buttons->addWidget(button);
        m_buttonsHost->show();
        return button;
    }

    QPushButton* SmallWindow::addMainButton(const QString& text)
    {
        auto* button = add(text, "qaflPrimaryButton");
        button->setDefault(true);
        return button;
    }

    QPushButton* SmallWindow::addButton(const QString& text)
    {
        return add(text, "qaflSecondaryButton");
    }

    QPushButton* SmallWindow::addWordButton(const QString& text)
    {
        return add(text, "qaflLinkButton");
    }

    bool SmallWindow::event(QEvent* event)
    {
        if (event->type() == QEvent::LayoutRequest && isVisible()) {
            const auto handled = QDialog::event(event);
            place();
            return handled;
        }
        return QDialog::event(event);
    }

    void SmallWindow::place()
    {
        const auto* host = parentWidget() ? parentWidget()->window() : nullptr;
        int height = layout()->hasHeightForWidth() ? layout()->totalHeightForWidth(width())
                                                   : layout()->totalSizeHint().height();
        const auto* screen = host && host->screen() ? host->screen() : this->screen();
        const QRect room = screen ? screen->availableGeometry() : QRect();
        // A list gives way before the sheet grows past the window it belongs to, or past the screen.
        const int most = host && host->isVisible() ? host->height() : room.height();
        if (most > 0) {
            height = qMin(height, qMax(layout()->totalMinimumSize().height(), most - Metrics::s(2 * Metrics::Space4)));
        }
        resize(width(), height);
        QRect frame(QPoint(), size());
        frame.moveCenter(host && host->isVisible() ? host->mapToGlobal(host->rect().center()) : room.center());
        if (!room.isEmpty()) {
            frame.moveLeft(qBound(room.left(), frame.left(), qMax(room.left(), room.right() - frame.width())));
            frame.moveTop(qBound(room.top(), frame.top(), qMax(room.top(), room.bottom() - frame.height())));
        }
        move(frame.topLeft());
    }

    void SmallWindow::showEvent(QShowEvent* event)
    {
        if (auto* host = parentWidget() ? parentWidget()->window() : nullptr; host && host->isVisible() && !m_veil) {
            m_veil = new Veil(host);
        }
        place();
        QDialog::showEvent(event);
    }

    void SmallWindow::hideEvent(QHideEvent* event)
    {
        delete m_veil;
        QDialog::hideEvent(event);
    }

    void SmallWindow::mousePressEvent(QMouseEvent* event)
    {
        // The empty parts of the sheet move it, as a title bar would.
        if (event->button() == Qt::LeftButton && windowHandle()) {
            windowHandle()->startSystemMove();
        }
        QDialog::mousePressEvent(event);
    }

    void SmallWindow::paintEvent(QPaintEvent*)
    {
        const auto colors = current();
        QPainter painter(this);
        painter.setRenderHint(QPainter::Antialiasing);
        const qreal shadow = Metrics::sf(Shadow);
        const QRectF sheet = QRectF(rect()).adjusted(shadow, shadow, -shadow, -shadow);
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
} // namespace Qafl
