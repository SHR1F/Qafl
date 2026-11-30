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

#ifndef QAFL_SETTINGS_H
#define QAFL_SETTINGS_H

#include <QObject>

class QGridLayout;

namespace Qafl::Settings
{
    enum class ListStyle { Cards, Columns };
    enum class IconStyle { Outline, Classic };
    enum class LetterTiles { Default, Always, Never };

    class Changes : public QObject
    {
        Q_OBJECT

    signals:
        void listStyleChanged();
        void databaseIconsChanged();
        void letterTilesChanged();
        void tagsExpandedChanged(bool expanded);
    };

    ListStyle listStyle();
    void setListStyle(ListStyle style);
    IconStyle iconStyle();
    void setIconStyle(IconStyle style);
    LetterTiles letterTiles();
    void setLetterTiles(LetterTiles mode);
    Changes& changes();

    int cardWidth();
    void setCardWidth(int width);
    constexpr int MinimumCardWidth = 300;

    bool tagsExpanded();
    void setTagsExpanded(bool expanded);

    void addAppearanceControls(QGridLayout* interfaceLayout);
    void loadAppearanceControls(QGridLayout* interfaceLayout);
    void saveAppearanceControls(QGridLayout* interfaceLayout);
} // namespace Qafl::Settings

#endif // QAFL_SETTINGS_H
