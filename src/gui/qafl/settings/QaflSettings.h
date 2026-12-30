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

#include <QLocale>
#include <QObject>
#include <QString>
#include <QStringList>

class QGridLayout;

namespace Qafl::Settings
{
    enum class ListStyle { Cards, Columns };
    enum class CardSort { Title, Modified, Created, Used };
    enum class IconStyle { Outline, Classic };
    enum class LetterTiles { Default, Always, Never };
    enum class Neutrals { Warm, Cool };
    enum class FontMode { Qafl, System };
    enum class ThemeOverride { None, HighContrastLight, HighContrastDark };
    enum class OpenTo { Home, AllItems };
    enum class Accent { Teal, Blue, Indigo, Slate };
    // Values are stored as text ("comfortable", "balanced", "compact"); the numbers are only used in the UI.
    enum class Density { Comfortable, Compact, Balanced };
    enum class UnlockPreset { Convenient, Balanced, Strict };

    constexpr int MinUiZoomPercent = 85;
    constexpr int DefaultUiZoomPercent = 100;
    constexpr int MaxUiZoomPercent = 150;
    constexpr int BalancedReauthHours = 24;

    class Changes : public QObject
    {
        Q_OBJECT

    signals:
        void listStyleChanged();
        void cardSortChanged();
        void databaseIconsChanged();
        void letterTilesChanged();
        void fontModeChanged();
        void tagsExpandedChanged(bool expanded);
        void classicSidebarSearchesChanged(bool enabled);
        void categoriesExpandedChanged(bool expanded);
        void sidebarTagsChanged(bool shown);
        void fetchSiteLogosChanged(bool enabled);
        void themeActiveChanged(bool active);
        void themeChanged();
        void themeOverrideChanged();
        void openToChanged();
        void homeNameChanged();
        void accentChanged();
        void densityChanged();
        void uiZoomChanged(int percent);
        void reduceMotionChanged();
        void accessibilityChanged();
        void folderIconsChanged();
        void pinnedSearchesChanged();
        void unlockPresetChanged();
    };

    ListStyle listStyle();
    void setListStyle(ListStyle style);
    CardSort cardSort();
    void setCardSort(CardSort sort);
    IconStyle iconStyle();
    void setIconStyle(IconStyle style);
    LetterTiles letterTiles();
    void setLetterTiles(LetterTiles mode);
    Neutrals neutrals();
    void setNeutrals(Neutrals value);
    FontMode fontMode();
    void setFontMode(FontMode mode);
    ThemeOverride themeOverride();
    void setThemeOverride(ThemeOverride value);
    Changes& changes();
    QLocale uiLocale();

    int cardWidth(int fallbackWidth);
    void setCardWidth(int width);
    constexpr int MinimumCardWidth = 300;

    bool tagsExpanded();
    void setTagsExpanded(bool expanded);

    bool classicSidebarSearches();
    void setClassicSidebarSearches(bool enabled);

    // Tags live behind the list's title; this keeps them in the sidebar too.
    bool sidebarTags();
    void setSidebarTags(bool shown);

    bool categoriesExpanded();
    void setCategoriesExpanded(bool expanded);

    bool fetchSiteLogos();
    void setFetchSiteLogos(bool enabled);
    QString fetchSiteLogosTitle();
    QString fetchSiteLogosDescription();
    OpenTo openTo();
    void setOpenTo(OpenTo value);
    QString homeUserName();
    void setHomeUserName(const QString& name);
    bool homeNameAsked();
    void setHomeNameAsked(bool asked);

    Accent accent();
    void setAccent(Accent value);
    Density density();
    void setDensity(Density value);
    int uiZoomPercent();
    void setUiZoomPercent(int percent);
    bool reduceMotion();
    void setReduceMotion(bool reduce);
    bool hasReduceMotionOverride();
    void clearReduceMotionOverride();
    bool alwaysShowFocusRings();
    void setAlwaysShowFocusRings(bool enabled);
    bool showCustomFolderIcons();
    void setShowCustomFolderIcons(bool enabled);
    QStringList pinnedSearches();
    void setPinnedSearches(const QStringList& queries);

    UnlockPreset unlockPreset();
    void setUnlockPreset(UnlockPreset preset);
    int balancedReauthHours();
    void setBalancedReauthHours(int hours);

    void ensureBackgroundTrayDefaults(bool forceForTest = false);
    bool trayCloseHintShown();
    void setTrayCloseHintShown(bool shown);
    // The letter is written on the door once, the very first time Qafl opens on this computer.
    bool doorWritten();
    void setDoorWritten(bool written);

    void addAppearanceControls(QGridLayout* interfaceLayout);
    void loadAppearanceControls(QGridLayout* interfaceLayout);
    void saveAppearanceControls(QGridLayout* interfaceLayout);
} // namespace Qafl::Settings

#endif // QAFL_SETTINGS_H
