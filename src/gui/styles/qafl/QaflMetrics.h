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

#ifndef QAFL_METRICS_H
#define QAFL_METRICS_H

#include "gui/styles/qafl/QaflPalette.h"
#include "gui/qafl/settings/QaflSettings.h"

#include <QMargins>
#include <QMarginsF>
#include <QSize>
#include <QtGlobal>

namespace Qafl::Metrics
{
    constexpr int SidebarWidthBase = 248;
    constexpr int SidebarMinWidthBase = 220;
    constexpr int SidebarMaxWidthBase = 320;
    constexpr int TopBarHeightBase = 52;
    constexpr int VaultSwitcherHeightBase = 42;
    // Density: Comfortable / Balanced (the default for new installs, DESIGN.md section 16) / Compact.
    constexpr int SidebarRowComfortable = 34;
    constexpr int SidebarRowBalanced = 32;
    constexpr int SidebarRowCompact = 28;
    constexpr int ListRowComfortable = 58;
    constexpr int ListRowBalanced = 56; // spec 2.1 and polish guide D: 56 px rows with a 32 px tile
    constexpr int ListRowCompact = 42;
    constexpr int ListIconTileComfortable = 34;
    constexpr int ListIconTileBalanced = 32;
    constexpr int ListIconTileCompact = 26;
    constexpr int DetailFieldMinHeightComfortable = 62;
    constexpr int DetailFieldMinHeightBalanced = 56;
    constexpr int DetailFieldMinHeightCompact = 50;
    constexpr int SettingsRowMinHeightComfortable = 56;
    constexpr int SettingsRowMinHeightBalanced = 50;
    constexpr int SettingsRowMinHeightCompact = 44;
    constexpr int HomeMaxColumnBase = 1040;
    constexpr int ButtonHeightSmallBase = 28;
    constexpr int ButtonHeightBase = 34;
    constexpr int IconSizeSmallBase = 16;
    constexpr int IconSizeMediumBase = 18;
    constexpr int IconSizeLargeBase = 24;

    // Spacing scale (DESIGN.md section 4: 4 px grid).
    constexpr int Space1 = 4;
    constexpr int Space2 = 8;
    constexpr int Space3 = 12;
    constexpr int Space4 = 16;
    constexpr int Space6 = 24;
    constexpr int Space8 = 32;

    // Corner radii (DESIGN.md section 4).
    constexpr int RadiusSmall = 6;
    constexpr int RadiusControl = 10;
    constexpr int RadiusContainer = 14;
    // The one surface of a page, and the row of the list that is part of it.
    constexpr int RadiusSheet = 18;
    constexpr int RadiusJoinedRow = 12;
    // The bolt: nearly square where it starts, round where it ends. Primary buttons, the selected
    // place in the sidebar and the island share it.
    constexpr int RadiusBoltStart = 9;
    constexpr int RadiusBoltEnd = 20;

    // Repeated component sizes.
    constexpr int CardRowHeightBase = 56;
    constexpr int SectionHeaderHeightBase = 28;
    constexpr int DialogFieldHeightBase = 40;
    constexpr int UnlockFieldHeightBase = 44;
    constexpr int ChipHeightBase = 24;
    constexpr int SearchHeightBase = 38;
    constexpr int ToggleWidthBase = 50;
    constexpr int ToggleHeightBase = 34;
    constexpr int FocusRingOffset = 2;

    inline qreal zoomFactor()
    {
        return Qafl::isActive() ? static_cast<qreal>(Settings::uiZoomPercent()) / 100.0 : 1.0;
    }

    inline Settings::Density density()
    {
        return Qafl::isActive() ? Settings::density() : Settings::Density::Comfortable;
    }

    inline bool isCompact()
    {
        return density() == Settings::Density::Compact;
    }

    inline int s(int px)
    {
        return qRound(static_cast<qreal>(px) * zoomFactor());
    }

    inline qreal sf(qreal px)
    {
        return px * zoomFactor();
    }

    // Three explicit values: comfortable, balanced, compact.
    inline int d(int comfortablePx, int balancedPx, int compactPx)
    {
        switch (density()) {
        case Settings::Density::Compact:
            return s(compactPx);
        case Settings::Density::Balanced:
            return s(balancedPx);
        case Settings::Density::Comfortable:
            break;
        }
        return s(comfortablePx);
    }

    // Two values: Balanced sits a third of the way from comfortable towards compact.
    inline int d(int comfortablePx, int compactPx)
    {
        return d(comfortablePx, comfortablePx - qRound((comfortablePx - compactPx) / 3.0), compactPx);
    }

    inline int sidebarWidth()
    {
        return s(SidebarWidthBase);
    }

    inline int sidebarMinWidth()
    {
        return s(SidebarMinWidthBase);
    }

    inline int sidebarMaxWidth()
    {
        return s(SidebarMaxWidthBase);
    }

    inline int topBarHeight()
    {
        return s(TopBarHeightBase);
    }

    inline int vaultSwitcherHeight()
    {
        return s(VaultSwitcherHeightBase);
    }

    inline int sidebarRowHeight()
    {
        return d(SidebarRowComfortable, SidebarRowBalanced, SidebarRowCompact);
    }

    inline int listRowHeight()
    {
        return d(ListRowComfortable, ListRowBalanced, ListRowCompact);
    }

    inline int listIconTileSize()
    {
        return d(ListIconTileComfortable, ListIconTileBalanced, ListIconTileCompact);
    }

    inline int detailFieldMinHeight()
    {
        return d(DetailFieldMinHeightComfortable, DetailFieldMinHeightBalanced, DetailFieldMinHeightCompact);
    }

    // The line at the top of a group that has a name and buttons of its own.
    inline int groupHeadMinHeight()
    {
        return d(48, 46, 42);
    }

    inline int settingsRowMinHeight()
    {
        return d(SettingsRowMinHeightComfortable, SettingsRowMinHeightBalanced, SettingsRowMinHeightCompact);
    }

    inline int homeMaxColumn()
    {
        return s(HomeMaxColumnBase);
    }

    inline int buttonHeightSmall()
    {
        return s(ButtonHeightSmallBase);
    }

    inline int buttonHeight()
    {
        return s(ButtonHeightBase);
    }

    inline int iconSizeSmall()
    {
        return s(IconSizeSmallBase);
    }

    inline int iconSizeMedium()
    {
        return s(IconSizeMediumBase);
    }

    inline int iconSizeLarge()
    {
        return s(IconSizeLargeBase);
    }

    // Scaled layout margins: margins(horizontal, vertical) mirrors both sides.
    inline QMargins margins(int horizontal, int vertical)
    {
        return QMargins(s(horizontal), s(vertical), s(horizontal), s(vertical));
    }

    inline QMargins margins(int left, int top, int right, int bottom)
    {
        return QMargins(s(left), s(top), s(right), s(bottom));
    }

    inline QMarginsF marginsF(qreal horizontal, qreal vertical)
    {
        return QMarginsF(sf(horizontal), sf(vertical), sf(horizontal), sf(vertical));
    }

    inline QSize size(int width, int height)
    {
        return QSize(s(width), s(height));
    }
} // namespace Qafl::Metrics

#endif // QAFL_METRICS_H
