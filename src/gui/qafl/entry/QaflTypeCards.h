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

#ifndef QAFL_TYPE_CARDS_H
#define QAFL_TYPE_CARDS_H

#include "gui/styles/qafl/QaflFieldRow.h"

#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>

class DatabaseWidget;
class Entry;
class QDialog;
class QWidget;

namespace Qafl::TypeCards
{
    // Format a card number into 4-digit groups (revealed) or masked with trailing last 4 digits.
    QString formatCardNumber(const QString& raw, bool revealed);

    // Detect card network (VISA / MASTERCARD / AMEX / DISCOVER) from BIN prefix (only when revealed)
    // or from non-secret title hint.
    QString detectCardNetwork(const QString& rawNumber, bool revealed, const QString& titleHint = {});

    // Escape special Wi-Fi QR payload characters (\, ;, ,, :, ").
    QString escapeWifiField(const QString& value);

    // Build standard offline Wi-Fi QR payload: WIFI:T:<type>;S:<ssid>;P:<pass>;;
    QString buildWifiQrPayload(const QString& ssid, const QString& password, const QString& securityType);

    // Convert an entry title into an UPPER_SNAKE_CASE environment variable name.
    QString buildEnvVarName(const QString& title);

    // Build an .env assignment snippet (<VAR>="<secret>") or masked preview (<VAR>="••••••••").
    QString buildEnvSnippet(const QString& title, const QString& secret, bool masked = false);

    // Render a secret as syntax-colored HTML using Qafl's pw.letter / pw.digit / pw.symbol tokens.
    QString formatSyntaxPasswordHtml(const QString& secret);

    // Generate a local offline QR code SVG for a Wi-Fi payload using KeePassXC's built-in QrCode encoder.
    QByteArray generateWifiQrSvg(const QString& payload, int dpi = 96, int margin = 2);

    // Custom attribute keys that valuesOf() shows, so the list of extra fields can leave them out.
    QStringList handledCustomAttributes(const Entry* entry);

    // Everything a card, a Wi-Fi network, a key, an identity and the other kinds save besides a username, a password
    // and a website: named in the person's language, in the order people read them. Empty values are left out.
    // Some read better after the password; those come with `afterPassword`.
    QList<ValueRow::Value> valuesOf(const Entry* entry, bool afterPassword = false);

    // The small line under an item's name when it has no website: "Card", "Wi-Fi", or the card's network.
    QString kindLine(const Entry* entry);

    // Lets a guest join a saved Wi-Fi network with a phone camera. The code is made on this computer.
    bool isWifi(const Entry* entry);
    QDialog* showWifiCode(QWidget* parent, const Entry* entry, DatabaseWidget* database);
} // namespace Qafl::TypeCards

#endif // QAFL_TYPE_CARDS_H
