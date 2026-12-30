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
#include "gui/styles/qafl/QaflMetrics.h"

#include "gui/styles/qafl/QaflPalette.h"
#include "gui/styles/qafl/QaflType.h"
#include "gui/qafl/safety/QaflWatchtower.h"
#include "core/Entry.h"
#include "core/PasswordGenerator.h"
#include "gui/Clipboard.h"
#include "gui/DatabaseWidget.h"
#include "gui/Icons.h"

#include <QCoreApplication>
#include <QDesktopServices>
#include <QDialog>
#include <QEvent>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QScrollArea>
#include <QStyle>
#include <QVBoxLayout>

namespace Qafl::Cockpit
{
    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::Cockpit)
        };

        QRgb syntaxColorFor(QChar ch, const Tokens& colors)
        {
            if (ch.isLetter()) {
                return colors.pwLetter;
            }
            if (ch.isDigit()) {
                return colors.pwDigit;
            }
            return colors.pwSymbol;
        }
    } // namespace

    QString formatSyntaxPasswordHtml(const QString& password)
    {
        if (password.isEmpty()) {
            return {};
        }
        const auto colors = current();
        const QString letterHex = QColor(colors.pwLetter).name();
        const QString digitHex = QColor(colors.pwDigit).name();
        const QString symbolHex = QColor(colors.pwSymbol).name();

        QString html;
        html.reserve(password.size() * 44 + 48);
        html += QStringLiteral("<span dir=\"ltr\" style=\"white-space:pre;\">");
        for (const QChar ch : password) {
            const QString& hex = ch.isLetter() ? letterHex : (ch.isDigit() ? digitHex : symbolHex);
            html += QStringLiteral("<span style=\"color:");
            html += hex;
            html += QStringLiteral(";\">");
            html += QString(ch).toHtmlEscaped();
            html += QStringLiteral("</span>");
        }
        html += QStringLiteral("</span>");
        return html;
    }

    void applySyntaxPassword(QLabel* label, const QString& password)
    {
        if (!label) {
            return;
        }
        if (password.isEmpty()) {
            label->setTextFormat(Qt::PlainText);
            label->clear();
            return;
        }
        label->setTextFormat(Qt::RichText);
        label->setText(formatSyntaxPasswordHtml(password));
    }
} // namespace Qafl::Cockpit
