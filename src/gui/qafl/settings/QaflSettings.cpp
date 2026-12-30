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

#include "gui/qafl/settings/QaflSettings.h"

#include "gui/styles/qafl/QaflIcons.h"
#include "gui/styles/qafl/QaflPalette.h"
#include "core/Config.h"
#include "gui/Application.h"
#include "gui/ApplicationSettingsWidget.h"
#include "quickunlock/QuickUnlockInterface.h"
#include "config-keepassx.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFileInfo>
#include <QGridLayout>
#include <QLabel>
#include <QSettings>
#include <QStandardPaths>

#include <algorithm>
#include <memory>

namespace Qafl::Settings
{
    namespace
    {
        constexpr auto ListStyleKey = "MainWindow/ListStyle";
        constexpr auto CardSortKey = "MainWindow/CardSort";
        constexpr auto IconStyleKey = "MainWindow/IconStyle";
        constexpr auto LetterTilesKey = "MainWindow/LetterTiles";
        constexpr auto CardWidthKey = "MainWindow/CardWidth";
        constexpr auto TagsExpandedKey = "MainWindow/TagsExpanded";
        constexpr auto ClassicSidebarSearchesKey = "MainWindow/ClassicSidebarSearches";
        constexpr auto SidebarTagsKey = "MainWindow/SidebarTags";
        constexpr auto CategoriesExpandedKey = "MainWindow/CategoriesExpanded";
        constexpr auto FetchSiteLogosKey = "MainWindow/FetchSiteLogos";
        constexpr auto NeutralsKey = "Appearance/Neutrals";
        constexpr auto FontModeKey = "Appearance/FontMode";
        constexpr auto ThemeOverrideKey = "Appearance/ThemeOverride";
        constexpr auto OpenToKey = "Home/OpenTo";
        constexpr auto HomeUserNameKey = "Home/UserName";
        constexpr auto HomeNameAskedKey = "Home/NameAsked";
        constexpr auto AccentKey = "Appearance/Accent";
        constexpr auto DensityKey = "Appearance/Density";
        // Which set of appearance defaults this settings file was started with (see migrateDefaults).
        constexpr auto DefaultsVersionKey = "Appearance/DefaultsVersion";
        constexpr int CurrentDefaultsVersion = 2;
        constexpr auto UiZoomPercentKey = "Appearance/UiZoomPercent";
        constexpr auto ShowCustomFolderIconsKey = "Appearance/ShowCustomFolderIcons";
        constexpr auto ReduceMotionKey = "Accessibility/ReduceMotion";
        constexpr auto AlwaysShowFocusRingsKey = "Accessibility/AlwaysShowFocusRings";
        constexpr auto PinnedSearchesKey = "Sidebar/PinnedSearches";
        constexpr auto UnlockPresetKey = "Security/UnlockPreset";
        constexpr auto BalancedReauthHoursKey = "Security/BalancedReauthHours";
        constexpr auto BackgroundTrayDefaultAppliedKey = "MainWindow/BackgroundTrayDefaultApplied";
        constexpr auto DoorWrittenKey = "Home/DoorWritten";
        constexpr auto TrayCloseHintShownKey = "MainWindow/TrayCloseHintShown";
        constexpr auto ListStyleControl = "qaflListStyle";
        constexpr auto IconStyleControl = "qaflIconStyle";
        constexpr auto FontModeControl = "qaflFontMode";
        constexpr auto LetterTilesControl = "qaflLetterTiles";
        constexpr auto OpenToControl = "qaflOpenTo";
        constexpr auto FetchSiteLogosControl = "qaflFetchSiteLogos";

        // Defaults version 2 changed the default density from Comfortable to Balanced. That is a default for new
        // installs only: someone who already used Qafl keeps the size they are used to, and anything
        // they saved themselves is never touched.
        void migrateDefaults(QSettings& settings, bool fileExisted)
        {
            if (settings.value(QLatin1String(DefaultsVersionKey)).toInt() >= CurrentDefaultsVersion) {
                return;
            }
            const bool hadQaflSettings = fileExisted && !settings.allKeys().isEmpty();
            const bool openedVaultsBefore = !config()->get(Config::LastDatabases).toStringList().isEmpty()
                                            || !config()->get(Config::LastOpenedDatabases).toStringList().isEmpty();
            if ((hadQaflSettings || openedVaultsBefore) && !settings.contains(QLatin1String(DensityKey))) {
                settings.setValue(QLatin1String(DensityKey), QStringLiteral("comfortable"));
            }
            settings.setValue(QLatin1String(DefaultsVersionKey), CurrentDefaultsVersion);
            settings.sync(); // Write it now, so a later vault can never make this look like an old install.
        }

        QSettings& store()
        {
            static std::unique_ptr<QSettings> settings;
            const auto fileName = QFileInfo(config()->getFileName()).absoluteDir().filePath(QStringLiteral("qafl.ini"));
            if (!settings || settings->fileName() != fileName) {
                const bool existed = QFileInfo::exists(fileName);
                settings = std::make_unique<QSettings>(fileName, QSettings::IniFormat);
                migrateDefaults(*settings, existed);
            }
            return *settings;
        }

        void addChoice(QGridLayout* layout, const char* name, const QString& title, const QStringList& choices)
        {
            auto combo = new QComboBox(layout->parentWidget());
            combo->setObjectName(QLatin1String(name));
            for (const auto& choice : choices) {
                combo->addItem(choice, combo->count());
            }

            auto label = new QLabel(title, combo->parentWidget());
            label->setObjectName(combo->objectName() + QStringLiteral("Label"));
            label->setBuddy(combo);
            label->setAlignment(Qt::AlignTrailing | Qt::AlignVCenter);
            const int row = layout->rowCount();
            layout->addWidget(label, row, 0);
            layout->addWidget(combo, row, 1);
        }

        QWidget* settingsRoot(QGridLayout* layout)
        {
            QWidget* root = layout ? layout->parentWidget() : nullptr;
            while (root && !qobject_cast<ApplicationSettingsWidget*>(root) && root->parentWidget()) {
                root = root->parentWidget();
            }
            return root;
        }

        void loadChoice(QWidget* parent, const char* name, int value)
        {
            if (auto combo = parent->findChild<QComboBox*>(QLatin1String(name))) {
                combo->setCurrentIndex(combo->findData(value));
                combo->setVisible(isActive());
                combo->setEnabled(isActive());
                if (auto label = parent->findChild<QLabel*>(combo->objectName() + QStringLiteral("Label"))) {
                    label->setVisible(isActive());
                }
            }
        }
    } // namespace

    ListStyle listStyle()
    {
        return store().value(QLatin1String(ListStyleKey)).toString() == QLatin1String("columns")
                   ? ListStyle::Columns
                   : ListStyle::Cards;
    }

    void setListStyle(ListStyle style)
    {
        const auto previous = listStyle();
        auto& settings = store();
        settings.setValue(QLatin1String(ListStyleKey),
                          style == ListStyle::Cards ? QStringLiteral("cards") : QStringLiteral("columns"));
        if (previous != style) {
            emit changes().listStyleChanged();
        }
    }

    CardSort cardSort()
    {
        const auto value = store().value(QLatin1String(CardSortKey)).toString();
        if (value == QLatin1String("modified")) {
            return CardSort::Modified;
        }
        if (value == QLatin1String("created")) {
            return CardSort::Created;
        }
        if (value == QLatin1String("used")) {
            return CardSort::Used;
        }
        return CardSort::Title;
    }

    void setCardSort(CardSort sort)
    {
        const auto previous = cardSort();
        const auto value = sort == CardSort::Modified  ? "modified"
                           : sort == CardSort::Created ? "created"
                           : sort == CardSort::Used    ? "used"
                                                       : "title";
        store().setValue(QLatin1String(CardSortKey), QLatin1String(value));
        if (previous != sort) {
            emit changes().cardSortChanged();
        }
    }

    IconStyle iconStyle()
    {
        return store().value(QLatin1String(IconStyleKey)).toString() == QLatin1String("classic")
                   ? IconStyle::Classic
                   : IconStyle::Outline;
    }

    void setIconStyle(IconStyle style)
    {
        const auto previous = iconStyle();
        store().setValue(QLatin1String(IconStyleKey),
                         style == IconStyle::Classic ? QStringLiteral("classic") : QStringLiteral("outline"));
        if (isActive() && previous != style) {
            emit changes().databaseIconsChanged();
        }
    }

    LetterTiles letterTiles()
    {
        const auto value = store().value(QLatin1String(LetterTilesKey)).toString();
        if (value == QLatin1String("always")) {
            return LetterTiles::Always;
        }
        if (value == QLatin1String("never")) {
            return LetterTiles::Never;
        }
        return LetterTiles::Default;
    }

    void setLetterTiles(LetterTiles mode)
    {
        const auto previous = letterTiles();
        const auto value = mode == LetterTiles::Always ? "always" : mode == LetterTiles::Never ? "never" : "default";
        store().setValue(QLatin1String(LetterTilesKey), QLatin1String(value));
        if (isActive() && previous != mode) {
            emit changes().letterTilesChanged();
        }
    }

    Neutrals neutrals()
    {
        return store().value(QLatin1String(NeutralsKey)).toString() == QLatin1String("cool") ? Neutrals::Cool
                                                                                         : Neutrals::Warm;
    }

    void setNeutrals(Neutrals value)
    {
        const auto previous = neutrals();
        store().setValue(QLatin1String(NeutralsKey),
                         value == Neutrals::Cool ? QStringLiteral("cool") : QStringLiteral("warm"));
        if (isActive() && previous != value) {
            if (auto app = kpxcApp) {
                app->applyTheme();
            } else {
                setTheme(true, isDark());
            }
        }
    }

    FontMode fontMode()
    {
        // The Qafl font is part of the look, so it is on until someone picks the system font.
        return store().value(QLatin1String(FontModeKey)).toString() == QLatin1String("system") ? FontMode::System
                                                                                               : FontMode::Qafl;
    }

    void setFontMode(FontMode mode)
    {
        if (fontMode() == mode) {
            return;
        }
        store().setValue(QLatin1String(FontModeKey),
                         mode == FontMode::System ? QStringLiteral("system") : QStringLiteral("qafl"));
        if (isActive()) {
            if (auto* app = kpxcApp) {
                app->applyFontSize();
            }
            IconTheme::clearLetterTiles();
            emit changes().letterTilesChanged();
            emit changes().fontModeChanged();
        }
    }

    ThemeOverride themeOverride()
    {
        const auto value = store().value(QLatin1String(ThemeOverrideKey)).toString();
        if (value == QLatin1String("high-contrast-light")) {
            return ThemeOverride::HighContrastLight;
        }
        if (value == QLatin1String("high-contrast-dark")) {
            return ThemeOverride::HighContrastDark;
        }
        return ThemeOverride::None;
    }

    void setThemeOverride(ThemeOverride value)
    {
        if (themeOverride() == value) {
            return;
        }
        if (value == ThemeOverride::None) {
            store().remove(QLatin1String(ThemeOverrideKey));
        } else {
            store().setValue(QLatin1String(ThemeOverrideKey),
                             value == ThemeOverride::HighContrastLight ? QStringLiteral("high-contrast-light")
                                                                       : QStringLiteral("high-contrast-dark"));
        }
        emit changes().themeOverrideChanged();
    }

    Changes& changes()
    {
        static Changes notifier;
        return notifier;
    }

    QLocale uiLocale()
    {
        const auto language = config()->get(Config::GUI_Language).toString();
        const auto locale = language.isEmpty() || language == QLatin1String("system") ? QLocale() : QLocale(language);
        // The Emirates' Arabic has the month names everybody knows and the 0-9 of every other number in Qafl.
        return locale.language() == QLocale::Arabic ? QLocale(QLocale::Arabic, QLocale::UnitedArabEmirates) : locale;
    }

    int cardWidth(int fallbackWidth)
    {
        bool ok;
        const int width = store().value(QLatin1String(CardWidthKey)).toInt(&ok);
        return qMax(MinimumCardWidth, ok ? width : fallbackWidth);
    }

    void setCardWidth(int width)
    {
        store().setValue(QLatin1String(CardWidthKey), qMax(MinimumCardWidth, width));
    }

    bool tagsExpanded()
    {
        return store().value(QLatin1String(TagsExpandedKey), true).toBool();
    }

    void setTagsExpanded(bool expanded)
    {
        if (tagsExpanded() != expanded) {
            store().setValue(QLatin1String(TagsExpandedKey), expanded);
            emit changes().tagsExpandedChanged(expanded);
        }
    }

    bool classicSidebarSearches()
    {
        return store().value(QLatin1String(ClassicSidebarSearchesKey), false).toBool();
    }

    void setClassicSidebarSearches(bool enabled)
    {
        if (enabled != classicSidebarSearches()) {
            store().setValue(QLatin1String(ClassicSidebarSearchesKey), enabled);
            emit changes().classicSidebarSearchesChanged(enabled);
        }
    }

    bool sidebarTags()
    {
        return store().value(QLatin1String(SidebarTagsKey), false).toBool();
    }

    void setSidebarTags(bool shown)
    {
        if (sidebarTags() != shown) {
            store().setValue(QLatin1String(SidebarTagsKey), shown);
            emit changes().sidebarTagsChanged(shown);
        }
    }

    bool categoriesExpanded()
    {
        return store().value(QLatin1String(CategoriesExpandedKey), true).toBool();
    }

    void setCategoriesExpanded(bool expanded)
    {
        if (categoriesExpanded() != expanded) {
            store().setValue(QLatin1String(CategoriesExpandedKey), expanded);
            emit changes().categoriesExpandedChanged(expanded);
        }
    }

    bool fetchSiteLogos()
    {
        return store().value(QLatin1String(FetchSiteLogosKey), false).toBool();
    }

    void setFetchSiteLogos(bool enabled)
    {
        if (fetchSiteLogos() != enabled) {
            store().setValue(QLatin1String(FetchSiteLogosKey), enabled);
            emit changes().fetchSiteLogosChanged(enabled);
        }
    }

    QString fetchSiteLogosTitle()
    {
        return ApplicationSettingsWidget::tr("Fetch site logos");
    }

    QString fetchSiteLogosDescription()
    {
        return ApplicationSettingsWidget::tr(
            "Off by default. When enabled, Qafl can ask the website for a logo after you save an item. "
            "Built-in logos work offline. Requests omit vault credentials and the saved URL's path and query.");
    }

    OpenTo openTo()
    {
        return store().value(QLatin1String(OpenToKey)).toString() == QLatin1String("all")
                   ? OpenTo::AllItems
                   : OpenTo::Home;
    }

    void setOpenTo(OpenTo value)
    {
        const auto previous = openTo();
        auto& settings = store();
        settings.setValue(QLatin1String(OpenToKey),
                          value == OpenTo::AllItems ? QStringLiteral("all") : QStringLiteral("home"));
        settings.sync();
        if (previous != value) {
            emit changes().openToChanged();
        }
    }

    QString homeUserName()
    {
        return store().value(QLatin1String(HomeUserNameKey)).toString().trimmed();
    }

    void setHomeUserName(const QString& name)
    {
        const auto trimmed = name.trimmed();
        const auto previous = homeUserName();
        auto& settings = store();
        if (trimmed.isEmpty()) {
            settings.remove(QLatin1String(HomeUserNameKey));
        } else {
            settings.setValue(QLatin1String(HomeUserNameKey), trimmed);
        }
        settings.sync();
        if (previous != trimmed) {
            emit changes().homeNameChanged();
        }
    }

    bool homeNameAsked()
    {
        return store().value(QLatin1String(HomeNameAskedKey), false).toBool();
    }

    void setHomeNameAsked(bool asked)
    {
        const bool previous = homeNameAsked();
        auto& settings = store();
        settings.setValue(QLatin1String(HomeNameAskedKey), asked);
        settings.sync();
        if (previous != asked) {
            emit changes().homeNameChanged();
        }
    }

    Accent accent()
    {
        const auto value = store().value(QLatin1String(AccentKey)).toString();
        if (value == QLatin1String("blue")) {
            return Accent::Blue;
        }
        if (value == QLatin1String("indigo")) {
            return Accent::Indigo;
        }
        if (value == QLatin1String("slate")) {
            return Accent::Slate;
        }
        return Accent::Teal;
    }

    void setAccent(Accent value)
    {
        const auto previous = accent();
        const char* raw = "teal";
        switch (value) {
        case Accent::Blue: raw = "blue"; break;
        case Accent::Indigo: raw = "indigo"; break;
        case Accent::Slate: raw = "slate"; break;
        case Accent::Teal: break;
        }
        store().setValue(QLatin1String(AccentKey), QLatin1String(raw));
        if (previous != value) {
            if (isActive()) {
                if (auto* app = kpxcApp) {
                    app->applyTheme();
                } else {
                    setTheme(true, isDark(), isHighContrast());
                }
            }
            emit changes().accentChanged();
        }
    }

    Density density()
    {
        const auto stored = store().value(QLatin1String(DensityKey)).toString();
        if (stored == QLatin1String("compact")) {
            return Density::Compact;
        }
        if (stored == QLatin1String("comfortable")) {
            return Density::Comfortable;
        }
        return Density::Balanced;
    }

    void setDensity(Density value)
    {
        const auto previous = density();
        store().setValue(QLatin1String(DensityKey),
                         value == Density::Compact       ? QStringLiteral("compact")
                         : value == Density::Comfortable ? QStringLiteral("comfortable")
                                                         : QStringLiteral("balanced"));
        if (previous != value) {
            emit changes().densityChanged();
        }
    }

    int uiZoomPercent()
    {
        bool ok = false;
        const int stored = store().value(QLatin1String(UiZoomPercentKey), DefaultUiZoomPercent).toInt(&ok);
        return ok ? std::clamp(stored, MinUiZoomPercent, MaxUiZoomPercent) : DefaultUiZoomPercent;
    }

    void setUiZoomPercent(int percent)
    {
        const int clamped = std::clamp(percent, MinUiZoomPercent, MaxUiZoomPercent);
        const int previous = uiZoomPercent();
        store().setValue(QLatin1String(UiZoomPercentKey), clamped);
        if (previous != clamped) {
            if (isActive()) {
                if (auto* app = kpxcApp) {
                    app->applyFontSize();
                }
                IconTheme::clearLetterTiles();
                emit changes().letterTilesChanged();
            }
            emit changes().uiZoomChanged(clamped);
        }
    }

    bool hasReduceMotionOverride()
    {
        return store().contains(QLatin1String(ReduceMotionKey));
    }

    bool reduceMotion()
    {
        return store().value(QLatin1String(ReduceMotionKey), false).toBool();
    }

    void setReduceMotion(bool reduce)
    {
        const bool hadOverride = hasReduceMotionOverride();
        const bool previous = reduceMotion();
        store().setValue(QLatin1String(ReduceMotionKey), reduce);
        if (!hadOverride || previous != reduce) {
            emit changes().reduceMotionChanged();
            emit changes().accessibilityChanged();
        }
    }

    void clearReduceMotionOverride()
    {
        if (hasReduceMotionOverride()) {
            store().remove(QLatin1String(ReduceMotionKey));
            emit changes().reduceMotionChanged();
            emit changes().accessibilityChanged();
        }
    }

    bool alwaysShowFocusRings()
    {
        return store().value(QLatin1String(AlwaysShowFocusRingsKey), false).toBool();
    }

    void setAlwaysShowFocusRings(bool enabled)
    {
        const bool previous = alwaysShowFocusRings();
        store().setValue(QLatin1String(AlwaysShowFocusRingsKey), enabled);
        if (previous != enabled) {
            emit changes().accessibilityChanged();
        }
    }

    bool showCustomFolderIcons()
    {
        return store().value(QLatin1String(ShowCustomFolderIconsKey), false).toBool();
    }

    void setShowCustomFolderIcons(bool enabled)
    {
        const bool previous = showCustomFolderIcons();
        store().setValue(QLatin1String(ShowCustomFolderIconsKey), enabled);
        if (previous != enabled) {
            emit changes().folderIconsChanged();
            if (isActive()) {
                emit changes().databaseIconsChanged();
            }
        }
    }

    QStringList pinnedSearches()
    {
        return store().value(QLatin1String(PinnedSearchesKey)).toStringList();
    }

    void setPinnedSearches(const QStringList& queries)
    {
        const auto previous = pinnedSearches();
        if (queries.isEmpty()) {
            store().remove(QLatin1String(PinnedSearchesKey));
        } else {
            store().setValue(QLatin1String(PinnedSearchesKey), queries);
        }
        if (previous != queries) {
            emit changes().pinnedSearchesChanged();
        }
    }

    UnlockPreset unlockPreset()
    {
        const auto value = store().value(QLatin1String(UnlockPresetKey)).toString().trimmed().toLower();
        if (value == QLatin1String("convenient")) {
            return UnlockPreset::Convenient;
        }
        if (value == QLatin1String("strict")) {
            return UnlockPreset::Strict;
        }
        return UnlockPreset::Balanced;
    }

    void setUnlockPreset(UnlockPreset preset)
    {
        const auto previous = unlockPreset();
        const auto value = preset == UnlockPreset::Convenient ? QLatin1String("convenient")
                           : preset == UnlockPreset::Strict   ? QLatin1String("strict")
                                                              : QLatin1String("balanced");
        store().setValue(QLatin1String(UnlockPresetKey), value);

        if (preset == UnlockPreset::Strict) {
            try {
                getQuickUnlock()->reset();
            } catch (...) {
            }
            if (config() && !config()->isManaged(Config::Security_QuickUnlock)) {
                config()->set(Config::Security_QuickUnlock, false);
            }
        } else if (config() && !config()->isManaged(Config::Security_QuickUnlock)) {
            config()->set(Config::Security_QuickUnlock, true);
        }

        if (previous != preset) {
            emit changes().unlockPresetChanged();
        }
    }

    int balancedReauthHours()
    {
        bool ok = false;
        const int hours = store().value(QLatin1String(BalancedReauthHoursKey), BalancedReauthHours).toInt(&ok);
        return ok && hours >= 1 ? std::clamp(hours, 1, 720) : BalancedReauthHours;
    }

    void setBalancedReauthHours(int hours)
    {
        const int clamped = std::clamp(hours, 1, 720);
        const int previous = balancedReauthHours();
        store().setValue(QLatin1String(BalancedReauthHoursKey), clamped);
        if (previous != clamped) {
            emit changes().unlockPresetChanged();
        }
    }

    void ensureBackgroundTrayDefaults(bool forceForTest)
    {
        if (!forceForTest
            && (!isActive() || QStandardPaths::isTestModeEnabled() || qEnvironmentVariableIsSet("KPXC_CONFIG")
                || qEnvironmentVariableIsSet("KPXC_CONFIG_LOCAL"))) {
            return;
        }
        if (!config()) {
            return;
        }
        auto& settings = store();
        if (settings.value(QLatin1String(BackgroundTrayDefaultAppliedKey), false).toBool()) {
            return;
        }

        QSettings rawConfig(config()->getFileName(), QSettings::IniFormat);
        if (!config()->isManaged(Config::GUI_ShowTrayIcon)
            && !rawConfig.contains(QStringLiteral("GUI/ShowTrayIcon"))) {
            config()->set(Config::GUI_ShowTrayIcon, true);
        }
        if (!config()->isManaged(Config::GUI_MinimizeOnClose)
            && !rawConfig.contains(QStringLiteral("GUI/MinimizeOnClose"))) {
            config()->set(Config::GUI_MinimizeOnClose, true);
        }
        settings.setValue(QLatin1String(BackgroundTrayDefaultAppliedKey), true);
    }

    bool trayCloseHintShown()
    {
        return store().value(QLatin1String(TrayCloseHintShownKey), false).toBool();
    }

    void setTrayCloseHintShown(bool shown)
    {
        store().setValue(QLatin1String(TrayCloseHintShownKey), shown);
    }

    bool doorWritten()
    {
        return store().value(QLatin1String(DoorWrittenKey), false).toBool();
    }

    void setDoorWritten(bool written)
    {
        store().setValue(QLatin1String(DoorWrittenKey), written);
    }

    void addAppearanceControls(QGridLayout* interfaceLayout)
    {
        if (!isActive()) {
            return;
        }

        addChoice(interfaceLayout,
                  ListStyleControl,
                  ApplicationSettingsWidget::tr("List style:"),
                  {ApplicationSettingsWidget::tr("Cards"), ApplicationSettingsWidget::tr("Columns")});
        addChoice(interfaceLayout,
                  IconStyleControl,
                  ApplicationSettingsWidget::tr("Entry icons:"),
                  {ApplicationSettingsWidget::tr("Outline"), ApplicationSettingsWidget::tr("Classic")});
        addChoice(interfaceLayout,
                  FontModeControl,
                  ApplicationSettingsWidget::tr("Font:"),
                  {ApplicationSettingsWidget::tr("Qafl font"), ApplicationSettingsWidget::tr("System font")});
        addChoice(interfaceLayout,
                  LetterTilesControl,
                  ApplicationSettingsWidget::tr("Letter tiles:"),
                  {ApplicationSettingsWidget::tr("Default-icon entries"),
                   ApplicationSettingsWidget::tr("Always"),
                   ApplicationSettingsWidget::tr("Never")});
        addChoice(interfaceLayout,
                  OpenToControl,
                  ApplicationSettingsWidget::tr("Open Qafl to:"),
                  {ApplicationSettingsWidget::tr("Home"), ApplicationSettingsWidget::tr("All items")});
#ifdef KPXC_FEATURE_NETWORK
        auto* fetchLogos = new QCheckBox(fetchSiteLogosTitle(), interfaceLayout->parentWidget());
        fetchLogos->setObjectName(QLatin1String(FetchSiteLogosControl));
        interfaceLayout->addWidget(fetchLogos, interfaceLayout->rowCount(), 1);
#endif
    }

    void loadAppearanceControls(QGridLayout* interfaceLayout)
    {
        auto root = settingsRoot(interfaceLayout);
        if (!root) {
            return;
        }
        loadChoice(root, ListStyleControl, int(listStyle()));
        loadChoice(root, IconStyleControl, int(iconStyle()));
        loadChoice(root, FontModeControl, int(fontMode()));
        loadChoice(root, LetterTilesControl, int(letterTiles()));
        loadChoice(root, OpenToControl, int(openTo()));
        if (auto check = root->findChild<QCheckBox*>(QLatin1String(FetchSiteLogosControl))) {
            check->setChecked(fetchSiteLogos());
            check->setVisible(isActive());
        }
    }

    void saveAppearanceControls(QGridLayout* interfaceLayout)
    {
        if (!isActive()) {
            return;
        }

        auto root = settingsRoot(interfaceLayout);
        if (!root) {
            return;
        }
        if (auto combo = root->findChild<QComboBox*>(QLatin1String(ListStyleControl))) {
            setListStyle(static_cast<ListStyle>(combo->currentData().toInt()));
        }
        if (auto combo = root->findChild<QComboBox*>(QLatin1String(IconStyleControl))) {
            setIconStyle(static_cast<IconStyle>(combo->currentData().toInt()));
        }
        if (auto combo = root->findChild<QComboBox*>(QLatin1String(FontModeControl))) {
            setFontMode(static_cast<FontMode>(combo->currentData().toInt()));
        }
        if (auto combo = root->findChild<QComboBox*>(QLatin1String(LetterTilesControl))) {
            setLetterTiles(static_cast<LetterTiles>(combo->currentData().toInt()));
        }
        if (auto combo = root->findChild<QComboBox*>(QLatin1String(OpenToControl))) {
            setOpenTo(static_cast<OpenTo>(combo->currentData().toInt()));
        }
        if (auto check = root->findChild<QCheckBox*>(QLatin1String(FetchSiteLogosControl))) {
            setFetchSiteLogos(check->isChecked());
        }
    }
} // namespace Qafl::Settings
