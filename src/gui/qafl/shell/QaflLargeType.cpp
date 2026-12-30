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

#include "gui/qafl/shell/QaflCockpit.h"

#include "gui/DatabaseWidget.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflSmallWindow.h"
#include "gui/styles/qafl/QaflType.h"

#include <QCoreApplication>
#include <QGridLayout>
#include <QLabel>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QVBoxLayout>

namespace Qafl::Cockpit
{
    namespace
    {
        constexpr int TileWidth = 45;
        constexpr int TileHeight = 60;
        constexpr int TileGap = 5;
        constexpr int Columns = 9;
        constexpr int MostRows = 6;

        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::Cockpit)
        };

        void color(QLabel* label, QRgb ink)
        {
            auto palette = label->palette();
            palette.setColor(QPalette::All, QPalette::WindowText, QColor(ink));
            label->setPalette(palette);
        }

        class Tile final : public QWidget
        {
        public:
            Tile(int number, QChar letter, QWidget* parent)
                : QWidget(parent)
                , m_letter(letter)
                , m_shown(new QLabel(this))
                , m_number(new QLabel(QString::number(number), this))
            {
                setObjectName(QStringLiteral("qaflLargeTypeTile"));
                setFixedSize(Metrics::size(TileWidth, TileHeight));
                auto* lines = new QVBoxLayout(this);
                lines->setContentsMargins(0, Metrics::s(5), 0, Metrics::s(4));
                lines->setSpacing(0);
                m_shown->setObjectName(QStringLiteral("qaflLargeTypeChar"));
                m_number->setObjectName(QStringLiteral("qaflLargeTypeIndex"));
                for (auto* label : {m_shown, m_number}) {
                    label->setTextFormat(Qt::PlainText);
                    label->setAlignment(Qt::AlignCenter);
                }
                Type::apply(m_shown, Type::largeTypeChar);
                Type::apply(m_number, Type::largeTypeIndex);
                const bool space = letter == QLatin1Char(' ');
                m_shown->setText(space ? QStringLiteral("\u2423") : QString(letter));
                if (space) {
                    m_shown->setAccessibleName(Text::tr("Space"));
                    setToolTip(Text::tr("Space"));
                }
                lines->addWidget(m_shown, 1);
                lines->addWidget(m_number);
                refresh();
                installThemeRefresh(this, [this] { refresh(); });
            }

            void wipe()
            {
                m_letter = QChar();
                m_shown->clear();
                m_number->clear();
                setToolTip({});
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                const auto colors = current();
                QPainter painter(this);
                painter.setRenderHint(QPainter::Antialiasing);
                painter.setPen(isHighContrast() ? QPen(QColor(colors.borderStrong), 1.0) : QPen(Qt::NoPen));
                painter.setBrush(QColor(colors.bgSurfaceAlt));
                painter.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), Metrics::sf(9.0), Metrics::sf(9.0));
            }

        private:
            void refresh()
            {
                const auto colors = current();
                color(m_shown,
                      m_letter.isDigit()    ? colors.pwDigit
                      : m_letter.isLetter() ? colors.pwLetter
                                            : colors.pwSymbol);
                color(m_number, colors.textSecondary);
                update();
            }

            QChar m_letter;
            QLabel* const m_shown;
            QLabel* const m_number;
        };
    } // namespace

    QDialog* showLargeType(QWidget* parent, const QString& title, const QString& secret, DatabaseWidget* database)
    {
        static QPointer<SmallWindow> open;
        if (open) {
            open->reject();
        }
        if (secret.isEmpty()) {
            return nullptr;
        }
        auto* window = new SmallWindow(parent, Text::tr("Password, one character at a time"));
        open = window;
        window->setObjectName(QStringLiteral("qaflLargeTypeDialog"));
        window->setAttribute(Qt::WA_DeleteOnClose);
        const auto count = Text::tr("%n characters", nullptr, int(secret.size()));
        window->addText(title.isEmpty() ? count
                                        : Text::tr("%1, %2").arg(QChar(0x2068) + title + QChar(0x2069), count));

        auto* scroll = new QScrollArea(window);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setWidgetResizable(true);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        for (auto* ground : {static_cast<QWidget*>(scroll), scroll->viewport()}) {
            auto palette = ground->palette();
            palette.setColor(QPalette::All, QPalette::Window, QColor(current().bgSurface));
            palette.setColor(QPalette::All, QPalette::Base, QColor(current().bgSurface));
            ground->setPalette(palette);
        }
        auto* page = new QWidget(scroll);
        // A password is read from the left, also in Arabic.
        page->setLayoutDirection(Qt::LeftToRight);
        auto* grid = new QGridLayout(page);
        grid->setContentsMargins(0, 0, 0, 0);
        grid->setSpacing(Metrics::s(TileGap));
        QList<Tile*> tiles;
        for (int i = 0; i < secret.size(); ++i) {
            auto* tile = new Tile(i + 1, secret.at(i), page);
            grid->addWidget(tile, i / Columns, i % Columns);
            tiles.append(tile);
        }
        const int rows = int((secret.size() + Columns - 1) / Columns);
        grid->setColumnStretch(Columns, 1);
        grid->setRowStretch(rows, 1);
        scroll->setWidget(page);
        page->setAutoFillBackground(false); // setWidget() turns it on
        const int shown = qMin(rows, MostRows);
        // Half a row more tells that there is something to scroll to.
        const int peek = rows > MostRows ? qRound(Metrics::sf(TileHeight) * 0.5) : 0;
        const int height = shown * Metrics::s(TileHeight) + (shown - 1) * Metrics::s(TileGap) + peek;
        scroll->setFixedHeight(height);
        window->body()->addWidget(scroll);

        auto* close = window->addButton(Text::tr("Close"));
        close->setObjectName(QStringLiteral("qaflLargeTypeDone"));
        QObject::connect(close, &QPushButton::clicked, window, &QDialog::reject);
        QObject::connect(window, &QDialog::finished, window, [tiles] {
            for (auto* tile : tiles) {
                tile->wipe();
            }
        });
        window->closeWith(database);
        window->open();
        close->setFocus();
        return window;
    }
} // namespace Qafl::Cockpit
