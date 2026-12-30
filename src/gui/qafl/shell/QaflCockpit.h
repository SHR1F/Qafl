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

#ifndef QAFL_COCKPIT_H
#define QAFL_COCKPIT_H

#include <QFrame>
#include <QPointer>
#include <QString>
#include <QToolButton>

class DatabaseWidget;
class Entry;
class QDialog;
class QLabel;
class QPushButton;
class QWidget;

namespace Qafl::Cockpit
{
    // Format a password into syntax-colored HTML using pwLetter / pwDigit / pwSymbol tokens.
    QString formatSyntaxPasswordHtml(const QString& password);
    void applySyntaxPassword(QLabel* label, const QString& password);

    // A secret one character at a time, numbered, for typing it somewhere else. Wiped when it closes or the vault locks.
    QDialog* showLargeType(QWidget* parent, const QString& title, const QString& secret, DatabaseWidget* db = nullptr);
} // namespace Qafl::Cockpit

#endif // QAFL_COCKPIT_H
