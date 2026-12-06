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

#ifndef QAFL_VAULTSETTINGS_H
#define QAFL_VAULTSETTINGS_H

class QColor;
class Database;
class DatabaseSettingsDialog;
class QPushButton;
class QStandardItem;
class QString;

namespace Qafl::VaultSettings
{
    void install(DatabaseSettingsDialog* dialog);
    void setHeading(DatabaseSettingsDialog* dialog, const Database& database);
    void setPublicColorPreview(QPushButton* button, const QColor& color);
    void showSecurityPage(DatabaseSettingsDialog* dialog, int index);
    void showRemoteSection(DatabaseSettingsDialog* dialog);
    QStandardItem* storedBrowserKeyItem(const QString& value);
} // namespace Qafl::VaultSettings

#endif // QAFL_VAULTSETTINGS_H
