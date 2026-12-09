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
    constexpr int SidebarRowComfortable = 34;
    constexpr int SidebarRowCompact = 28;
    constexpr int ListRowComfortable = 58;
    constexpr int ListRowCompact = 42;
    constexpr int ListIconTileComfortable = 34;
    constexpr int ListIconTileCompact = 26;
    constexpr int DetailFieldMinHeightComfortable = 52;
    constexpr int DetailFieldMinHeightCompact = 44;
    constexpr int SettingsRowMinHeightComfortable = 56;
    constexpr int SettingsRowMinHeightCompact = 44;
    constexpr int HomeMaxColumnBase = 1040;
    constexpr int ButtonHeightSmallBase = 28;
    constexpr int ButtonHeightBase = 32;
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
    constexpr int RadiusSmall = 4;
    constexpr int RadiusControl = 6;
    constexpr int RadiusContainer = 8;

    // Repeated component sizes.
    constexpr int CardRowHeightBase = 56;
    constexpr int SectionHeaderHeightBase = 28;
    constexpr int DialogFieldHeightBase = 40;
    constexpr int UnlockFieldHeightBase = 44;
    constexpr int ChipHeightBase = 24;
    constexpr int SearchHeightBase = 34;

    inline qreal zoomFactor()
    {
        return Qafl::isActive() ? static_cast<qreal>(Settings::uiZoomPercent()) / 100.0 : 1.0;
    }

    inline bool isCompact()
    {
        return Qafl::isActive() && Settings::density() == Settings::Density::Compact;
    }

    inline int s(int px)
    {
        return qRound(static_cast<qreal>(px) * zoomFactor());
    }

    inline qreal sf(qreal px)
    {
        return px * zoomFactor();
    }

    inline int d(int comfortablePx, int compactPx)
    {
        return s(isCompact() ? compactPx : comfortablePx);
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
        return d(SidebarRowComfortable, SidebarRowCompact);
    }

    inline int listRowHeight()
    {
        return d(ListRowComfortable, ListRowCompact);
    }

    inline int listIconTileSize()
    {
        return d(ListIconTileComfortable, ListIconTileCompact);
    }

    inline int detailFieldMinHeight()
    {
        return d(DetailFieldMinHeightComfortable, DetailFieldMinHeightCompact);
    }

    inline int settingsRowMinHeight()
    {
        return d(SettingsRowMinHeightComfortable, SettingsRowMinHeightCompact);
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
