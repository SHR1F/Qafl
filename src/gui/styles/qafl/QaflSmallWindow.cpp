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
#include "gui/styles/qafl/QaflSheet.h"
#include "gui/styles/qafl/QaflType.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPushButton>
#include <QVBoxLayout>
#include <QWindow>

namespace Qafl
{
    namespace
    {
        using Sheet::Gap;
        using Sheet::Padding;
        using Sheet::Shadow;

        void color(QLabel* label, QRgb ink)
        {
            auto palette = label->palette();
            palette.setColor(QPalette::All, QPalette::WindowText, QColor(ink));
            label->setPalette(palette);
        }
    } // namespace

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
        sheet->setSpacing(Metrics::s(Gap));
        // The width is the window's, the height follows the words in place().
        sheet->setSizeConstraint(QLayout::SetNoConstraint);
        m_title->setObjectName(QStringLiteral("qaflSmallWindowTitle"));
        m_title->setTextFormat(Qt::PlainText);
        m_title->setWordWrap(true);
        Type::startWithLanguage(m_title);
        Type::apply(m_title, Type::pageTitle);
        sheet->addWidget(m_title);
        m_body->setContentsMargins(0, 0, 0, 0);
        m_body->setSpacing(Metrics::s(Gap));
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
        Type::startWithLanguage(label, Qt::AlignTop);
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
        if (qstrcmp(look, "qaflLinkButton") == 0) {
            Painter::followKeys(button);
        }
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
        Sheet::place(this,
                     layout()->hasHeightForWidth() ? layout()->totalHeightForWidth(width())
                                                   : layout()->totalSizeHint().height());
    }

    void SmallWindow::showEvent(QShowEvent* event)
    {
        if (!m_veil) {
            m_veil = Sheet::dimHost(this);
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
        Sheet::paint(this);
    }
} // namespace Qafl
