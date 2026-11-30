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

    class Changes : public QObject
    {
        Q_OBJECT

    signals:
        void listStyleChanged();
        void tagsExpandedChanged(bool expanded);
    };

    ListStyle listStyle();
    void setListStyle(ListStyle style);
    Changes& changes();

    int cardWidth();
    void setCardWidth(int width);
    constexpr int MinimumCardWidth = 300;

    bool tagsExpanded();
    void setTagsExpanded(bool expanded);

    void addListStyleControl(QGridLayout* interfaceLayout);
    void loadListStyleControl(QGridLayout* interfaceLayout);
    void saveListStyleControl(QGridLayout* interfaceLayout);
} // namespace Qafl::Settings

#endif // QAFL_SETTINGS_H
