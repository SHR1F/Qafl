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

#include "QaflDateBox.h"

#include "QaflMetrics.h"
#include "QaflPalette.h"
#include "gui/Icons.h"
#include "gui/qafl/settings/QaflSettings.h"

#include <QCalendarWidget>
#include <QDateTimeEdit>
#include <QEvent>
#include <QLayout>
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QTableView>
#include <QTextCharFormat>
#include <QToolButton>

namespace Qafl
{
    namespace
    {
        // The card behind the calendar. Qt opens it as a bare window with square corners.
        class CalendarCard : public QObject
        {
        public:
            explicit CalendarCard(QWidget* popup)
                : QObject(popup)
            {
                popup->setWindowFlag(Qt::FramelessWindowHint);
                popup->setWindowFlag(Qt::NoDropShadowWindowHint);
                popup->setAttribute(Qt::WA_TranslucentBackground);
                popup->installEventFilter(this);
            }

            bool eventFilter(QObject* watched, QEvent* event) override
            {
                auto* popup = qobject_cast<QWidget*>(watched);
                if (event->type() != QEvent::Paint || !popup) {
                    return QObject::eventFilter(watched, event);
                }
                const auto colors = current();
                const qreal radius = Metrics::s(Metrics::RadiusContainer);
                QPainter painter(popup);
                painter.setRenderHint(QPainter::Antialiasing);
                painter.setPen(QPen(QColor(colors.borderStrong), 1));
                painter.setBrush(QColor(colors.bgElevated));
                painter.drawRoundedRect(QRectF(popup->rect()).adjusted(0.5, 0.5, -0.5, -0.5), radius, radius);
                return true;
            }
        };

        void paintCalendar(QCalendarWidget* calendar)
        {
            const auto colors = current();
            const QColor card(colors.bgElevated);
            const QColor text(colors.textPrimary);
            auto palette = calendar->palette();
            palette.setColor(QPalette::All, QPalette::Window, card);
            palette.setColor(QPalette::All, QPalette::Base, card);
            palette.setColor(QPalette::All, QPalette::AlternateBase, card);
            palette.setColor(QPalette::All, QPalette::WindowText, text);
            palette.setColor(QPalette::All, QPalette::Text, text);
            palette.setColor(QPalette::Disabled, QPalette::Text, QColor(colors.textDisabled));
            palette.setColor(QPalette::All, QPalette::Highlight, QColor(colors.accentSelected));
            palette.setColor(QPalette::All, QPalette::HighlightedText, text);
            calendar->setPalette(palette);

            // Every day is a day: no red weekend, whose days differ from country to country anyway.
            calendar->setWeekdayTextFormat(Qt::Saturday, {});
            calendar->setWeekdayTextFormat(Qt::Sunday, {});
            QTextCharFormat header;
            header.setForeground(QColor(colors.textSecondary));
            header.setBackground(card);
            calendar->setHeaderTextFormat(header);

            if (auto* bar = calendar->findChild<QWidget*>(QStringLiteral("qt_calendar_navigationbar"))) {
                auto quiet = palette;
                quiet.setColor(QPalette::All, QPalette::Highlight, card);
                bar->setPalette(quiet);
                for (auto* button : bar->findChildren<QToolButton*>()) {
                    button->setPalette(quiet);
                }
            }
            if (auto* days = calendar->findChild<QTableView*>(QStringLiteral("qt_calendar_calendarview"))) {
                days->setPalette(palette);
                days->viewport()->setPalette(palette);
            }
            const bool mirrored = calendar->isRightToLeft();
            const QPair<const char*, const char*> arrows[] = {
                {"qt_calendar_prevmonth", mirrored ? "chevron-right" : "chevron-left"},
                {"qt_calendar_nextmonth", mirrored ? "chevron-left" : "chevron-right"}};
            for (const auto& [name, icon] : arrows) {
                if (auto* arrow = calendar->findChild<QToolButton*>(QLatin1String(name))) {
                    arrow->setIcon(icons()->icon(QLatin1String(icon), true, QColor(colors.textSecondary)));
                    arrow->setIconSize(QSize(Metrics::s(16), Metrics::s(16)));
                    arrow->setFixedSize(QSize(Metrics::s(32), Metrics::s(32)));
                }
            }
        }
    } // namespace

    void dressDateBox(QDateTimeEdit* box)
    {
        if (!box || !isActive()) {
            return;
        }
        box->setCalendarPopup(true);
        // Set before the format: Qt mirrors a format that it reads while the box is right to left.
        box->setLayoutDirection(Qt::LeftToRight);
        box->setLocale(QLocale::c());
        box->setDisplayFormat(QStringLiteral("yyyy-MM-dd HH:mm"));
        if (auto* text = box->findChild<QLineEdit*>()) {
            text->setLayoutDirection(Qt::LeftToRight);
        }

        auto* calendar = box->calendarWidget();
        const auto language = Settings::uiLocale();
        const bool arabic = language.language() == QLocale::Arabic;
        // The Emirates' Arabic has the month names everybody knows and the 0-9 of the rest of Qafl.
        calendar->setLocale(arabic ? QLocale(QLocale::Arabic, QLocale::UnitedArabEmirates) : language);
        calendar->setLayoutDirection(language.textDirection());
        calendar->setVerticalHeaderFormat(QCalendarWidget::NoVerticalHeader);
        // Arabic has no short day names, and seven whole ones make a very wide calendar.
        calendar->setHorizontalHeaderFormat(arabic ? QCalendarWidget::SingleLetterDayNames
                                                   : QCalendarWidget::ShortDayNames);
        if (auto* popup = calendar->window(); popup && popup->windowType() == Qt::Popup) {
            new CalendarCard(popup);
            if (popup->layout()) {
                const int edge = Metrics::s(Metrics::Space2);
                popup->layout()->setContentsMargins(edge, edge, edge, edge);
            }
        }
        installThemeRefresh(calendar, [calendar] { paintCalendar(calendar); });
        paintCalendar(calendar);
    }
} // namespace Qafl
