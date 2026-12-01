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

#include "QaflType.h"

#include "QaflPalette.h"

#include <QApplication>
#include <QEvent>
#include <QFontDatabase>
#include <QScopedValueRollback>
#include <QScreen>
#include <QWidget>

namespace Qafl::Type
{
    namespace
    {
        qreal baseSize(const QFont& base)
        {
            if (base.pointSizeF() > 0) {
                return base.pointSizeF();
            }
            return base.pixelSize() * 72.0 / QGuiApplication::primaryScreen()->logicalDotsPerInchY();
        }

        QFont uiFont(qreal offset, QFont::Weight weight, qreal minimum = 0)
        {
            auto font = QApplication::font();
            font.setPointSizeF(qMax(minimum, baseSize(font) + offset));
            font.setStyleName({});
            font.setWeight(weight);
            return font;
        }

        class WidgetFont : public QObject
        {
        public:
            WidgetFont(QWidget* widget, Style style)
                : QObject(widget)
                , m_widget(widget)
                , m_style(style)
            {
                widget->installEventFilter(this);
                refresh();
            }

        protected:
            bool eventFilter(QObject*, QEvent* event) override
            {
                if (isActive() && (event->type() == QEvent::ApplicationFontChange || event->type() == QEvent::StyleChange
                                   || event->type() == QEvent::Polish || event->type() == QEvent::FontChange)) {
                    refresh();
                }
                return false;
            }

        private:
            void refresh()
            {
                if (m_refreshing) {
                    return;
                }
                const auto font = m_style();
                if (m_widget->font() != font) {
                    const QScopedValueRollback guard(m_refreshing, true);
                    m_widget->setFont(font);
                }
            }

            QWidget* const m_widget;
            const Style m_style;
            bool m_refreshing = false;
        };
    } // namespace

    QFont caption()
    {
        return uiFont(-1, QFont::Normal, 9);
    }

    QFont captionStrong()
    {
        return uiFont(-1, QFont::DemiBold, 9);
    }

    QFont body()
    {
        return uiFont(0, QFont::Normal);
    }

    QFont bodyStrong()
    {
        return uiFont(0, QFont::DemiBold);
    }

    QFont subtitle()
    {
        return uiFont(1, QFont::DemiBold);
    }

    QFont title()
    {
        return uiFont(4, QFont::DemiBold);
    }

    QFont display()
    {
        return uiFont(10, QFont::DemiBold);
    }

    QFont mono()
    {
        auto font = QFontDatabase::systemFont(QFontDatabase::FixedFont);
        for (const auto& family : {QStringLiteral("Cascadia Mono"), QStringLiteral("Consolas")}) {
            if (QFontDatabase::hasFamily(family)) {
                font.setFamily(family);
                break;
            }
        }
        font.setStyleHint(QFont::Monospace);
        font.setFixedPitch(true);
        font.setPointSizeF(baseSize(QApplication::font()));
        font.setStyleName({});
        font.setWeight(QFont::Normal);
        font.setStyle(QFont::StyleNormal);
        return font;
    }

    void apply(QWidget* widget, Style style)
    {
        new WidgetFont(widget, style);
    }

    void applyMono(QWidget* widget)
    {
        widget->setLayoutDirection(Qt::LeftToRight);
        apply(widget, mono);
    }
} // namespace Qafl::Type
