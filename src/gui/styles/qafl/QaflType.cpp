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

        QFont scaledPxFont(qreal pxAtDefault, QFont::Weight weight, qreal letterSpacing = 0.0)
        {
            auto font = QApplication::font();
            // Default UI font is 9 pt (12 px at 96 DPI); scale proportionally with user font-size settings.
            font.setPointSizeF(qMax<qreal>(8.0, pxAtDefault * baseSize(font) / 12.0));
            font.setStyleName({});
            font.setWeight(weight);
            if (letterSpacing > 0.0) {
                font.setLetterSpacing(QFont::AbsoluteSpacing, letterSpacing);
            }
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
                setObjectName(QStringLiteral("qaflWidgetFont"));
                widget->installEventFilter(this);
                refresh();
            }

            void setStyle(Style style)
            {
                m_style = style;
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
            Style m_style;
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

    QFont listTitle()
    {
        return scaledPxFont(14.0, QFont::Medium);
    }

    QFont listTitleSelected()
    {
        return scaledPxFont(14.0, QFont::DemiBold);
    }

    QFont listSecondary()
    {
        return scaledPxFont(12.5, QFont::Normal);
    }

    QFont listSection()
    {
        return scaledPxFont(11.5, QFont::DemiBold, 0.6);
    }

    QFont controlLabel()
    {
        return scaledPxFont(13.5, QFont::DemiBold);
    }

    QFont controlLabelRegular()
    {
        return scaledPxFont(13.5, QFont::Medium);
    }

    QFont detailTitle()
    {
        return scaledPxFont(23.0, QFont::DemiBold);
    }

    QFont fieldLabel()
    {
        return scaledPxFont(12.0, QFont::Normal);
    }

    QFont fieldValue()
    {
        return scaledPxFont(14.5, QFont::Normal);
    }

    QFont fieldValueMono()
    {
        auto font = mono();
        font.setPointSizeF(qMax<qreal>(8.0, 14.5 * baseSize(QApplication::font()) / 12.0));
        font.setLetterSpacing(QFont::AbsoluteSpacing, 0.5);
        return font;
    }

    QFont metaText()
    {
        return scaledPxFont(13.0, QFont::Normal);
    }

    QFont keycap()
    {
        return scaledPxFont(12.0, QFont::Medium);
    }

    QFont keycapMono()
    {
        auto font = mono();
        font.setPointSizeF(qMax<qreal>(8.0, 12.0 * baseSize(QApplication::font()) / 12.0));
        font.setWeight(QFont::Medium);
        return font;
    }

    void apply(QWidget* widget, Style style)
    {
        for (auto* child : widget->children()) {
            if (auto* existing = dynamic_cast<WidgetFont*>(child)) {
                existing->setStyle(style);
                return;
            }
        }
        new WidgetFont(widget, style);
    }

    void applyMono(QWidget* widget)
    {
        widget->setLayoutDirection(Qt::LeftToRight);
        apply(widget, mono);
    }
} // namespace Qafl::Type
