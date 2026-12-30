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

#ifndef QAFL_ICONS_H
#define QAFL_ICONS_H

#include "gui/DatabaseIcons.h"

#include <QColor>
#include <QIcon>
#include <QString>
#include <QStringList>
#include <QUrl>

#include <functional>

class Database;
class DatabaseTabWidget;
class Entry;
class QAbstractButton;
class QAbstractItemModel;
class QLabel;
class QObject;
class QVariant;
class QWidget;
template<typename T> class QSharedPointer;

// The Qafl icon theme (DESIGN.md section 6): Lucide icons in share/icons/qafl/, a separate Qt
// icon theme that inherits KeePassXC's "application" theme, so every icon Qafl doesn't replace
// still comes from upstream. Icons.cpp calls these through one-line QAFL-HOOKs.
namespace Qafl::IconTheme
{
    // Theme name for QIcon::setThemeName(); registers the theme's resources on first use.
    QString name();

    // Icon color on a selected item-view row. Qafl selects rows with a soft tint and keeps the
    // row text in text.primary, so icons follow the text instead of the accent-on color
    // (which is white in the light theme and would vanish on the tint).
    QColor selectedIconColor(const QColor& upstream);

    // Disabled icon color (icon.disabled). In the light theme text.disabled is so pale that
    // disabled toolbar icons looked missing, so icons get a slightly darker gray.
    QColor disabledIconColor(const QColor& upstream);

    // Adds the icon's badge layer (share/icons/qafl/badges/<name>.svg), painted in warning.icon
    // on top of the recolored icon. Icons without a badge are returned unchanged.
    QIcon withBadge(const QIcon& icon, const QString& name);
    QIcon favoriteStar(bool filled);
    QIcon outlineIcon(const QString& iconName);

    // The Qafl app tile (docs/design/qafl-logo). Draws qafl-app-small.svg when the icon is drawn at
    // SmallAppIconMaxPx device pixels or less (title bar, taskbar list, 16 to 24 px rows), and the
    // master qafl-app.svg above that. Every place that shows the logo uses this, never a typed letter.
    constexpr int SmallAppIconMaxPx = 24;
    QIcon appIcon();

    QStringList databaseIconNames();
    QPixmap databaseIcon(int index, int size);

    constexpr int ColumnTileSize = 16;
    constexpr int CardTileSize = 24;
    constexpr int ListRowTileSize = 32;
    constexpr int DetailTileSize = 60;
    QString letters(QStringView title);
    // A button that shows and hides something carries what a press does: an open eye while it is hidden and a
    // crossed one while it shows. These two are for places that mean the eye itself.
    inline constexpr auto OpenEye = "password-show-off";
    inline constexpr auto CrossedEye = "password-show-on";

    // Whether this picture number says nothing about the item, so a letter tile may stand for it.
    bool isUnchosenIcon(int number);
    int letterTileHue(QStringView title);
    QPixmap letterTile(const QString& letters, int hue, int size, qreal scale);
    void clearLetterTiles();
    QUrl normalizedOrigin(const Entry* entry);
    bool hasBuiltInBrand(const QUrl& origin);
    // The picture an item of this name and address would get by itself, for a login still being written.
    QPixmap draftIconPixmap(const QString& title, const QString& address, int number, IconSize size, const QWidget* widget, int tileSize);
    QPixmap entryIconPixmap(const Entry* entry, IconSize size, const QWidget* widget, int tileSize);
    QVariant entryListIcon(const Entry* entry, const QObject* modelParent);

    void watchDatabaseIcons(QObject* context, std::function<void()> refresh);
    void watchDatabaseIconModel(QAbstractItemModel* model);
    void watchPublicTabIcons(DatabaseTabWidget* tabs);
    void watchPublicUnlockIcon(QLabel* label, const QSharedPointer<Database>& db);
    void watchPublicIconButton(QAbstractButton* button);
} // namespace Qafl::IconTheme

#endif // QAFL_ICONS_H
