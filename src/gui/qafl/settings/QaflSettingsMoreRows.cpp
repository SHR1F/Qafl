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

// Settings rows for the options that used to live only in the old KeePassXC tabs behind
// Advanced: item defaults on General, and the rarely needed options on Advanced. Every row has
// a title in plain words and one sentence that says what it does. The config keys and the
// upstream controls that load and save them are unchanged.

#include "gui/qafl/settings/QaflSettingsPages.h"

#include "gui/qafl/settings/QaflSettingsPicks.h"

#include "core/Config.h"
#include "gui/styles/qafl/QaflMetrics.h"
#include "gui/styles/qafl/QaflType.h"

#include <QCheckBox>
#include <QCoreApplication>
#include <QComboBox>
#include <QLabel>
#include <QRadioButton>
#include <QSpinBox>

#include "gui/qafl/settings/QaflSettingsPages_p.h"

namespace Qafl::SettingsPages
{
    namespace
    {
        struct Text
        {
            Q_DECLARE_TR_FUNCTIONS(Qafl::SettingsPages)
        };
    } // namespace
} // namespace Qafl::SettingsPages

namespace Qafl::SettingsPages::detail
{
    void SettingsController::buildItemsSection(CalmPage& page, QWidget* generalWidget, QWidget* generalContents)
    {
        const auto check = [=](const char* name) { return findWidget<QCheckBox>(generalContents, name, generalWidget); };
        auto items = addSection(page, Text::tr("Items"), "qaflSectionItems");
        addSwitch(page,
                  items,
                  check("ConfirmMoveEntryToRecycleBinCheckBox"),
                  Text::tr("Ask before deleting"),
                  Text::tr("You can always put a deleted item back."));
        addSwitch(page,
                  items,
                  check("autoGeneratePasswordForNewEntriesCheckBox"),
                  Text::tr("Suggest a strong password"),
                  Text::tr("For every new login."));
        addSwitch(page,
                  items,
                  check("autocompleteSuggestionsCheckBox"),
                  Text::tr("Suggest usernames as I type"),
                  Text::tr("The ones you have used before, and websites too."));
        if (auto* expiring = check("showExpiredEntriesOnDatabaseUnlockCheckBox")) {
            auto* days =
                findWidget<QSpinBox>(generalContents, "showExpiredEntriesOnDatabaseUnlockOffsetSpinBox", generalWidget);
            Picks::follow(addChoice(page,
                                    items,
                                    "qaflExpiringPick",
                                    Text::tr("Tell me before items expire"),
                                    Text::tr("A list of them right after you unlock.")),
                          expiring,
                          days,
                          {{0, 3, 7, 14, 30},
                           [](int number) {
                               return number > 0 ? Text::tr("%n day(s) before", nullptr, number)
                                                 : Text::tr("Once they expired");
                           },
                           Text::tr("Don't tell me"),
                           {},
                           Text::tr("Another number…"),
                           {{Text::tr("days"), 1}}});
        }
        finalizeSection(items);
    }

    void SettingsController::buildPowerSections(CalmPage& page,
                                                QWidget* generalWidget,
                                                QWidget* generalContents,
                                                QWidget* securityWidget)
    {
        const auto check = [=](const char* name) { return findWidget<QCheckBox>(generalContents, name, generalWidget); };
        const auto label = [](Section& section, const QString& text) { return new QLabel(text, section.card); };

        auto clicks = addSection(page, Text::tr("Clicks and copying"), "qaflSectionAdvancedClicks");
        addSwitch(page,
                  clicks,
                  check("EnableCopyOnDoubleClickCheckBox"),
                  Text::tr("Copy a field by double-clicking it"),
                  Text::tr("In the columns list, on a username or a password."));
        if (auto* website = findWidget<QComboBox>(generalContents, "urlDoubleClickComboBox", generalWidget)) {
            const QStringList choices = {
                Text::tr("Opens it"), Text::tr("Copies its address"), Text::tr("Edits the item")};
            for (int i = 0; i < website->count() && i < choices.size(); ++i) {
                website->setItemText(i, choices.at(i));
            }
            addLabeledOption(page,
                             clicks,
                             label(clicks, Text::tr("Double-clicking a website")),
                             website,
                             Text::tr("In the columns list."));
        }
        addSwitch(page,
                  clicks,
                  check("minimizeOnOpenUrlCheckBox"),
                  Text::tr("Minimize when opening a website"),
                  Text::tr("So that the browser is in front."));
        if (auto* hide = check("hideWindowOnCopyCheckBox")) {
            auto* minimize = findWidget<QRadioButton>(generalContents, "minimizeOnCopyRadioButton", generalWidget);
            auto* back = findWidget<QRadioButton>(generalContents, "dropToBackgroundOnCopyRadioButton", generalWidget);
            minimize->setText(Text::tr("Minimizes"));
            back->setText(Text::tr("Goes behind other windows"));
            Picks::follow(addChoice(page,
                                    clicks,
                                    "qaflAfterCopyPick",
                                    Text::tr("After copying, Qafl"),
                                    Text::tr("To get back to where you want to paste.")),
                          hide,
                          minimize,
                          back);
        }
        addSwitch(page,
                  clicks,
                  check("minimizeAfterUnlockCheckBox"),
                  Text::tr("Minimize after unlocking"),
                  Text::tr("When you unlock only so that browser filling works."));
        finalizeSection(clicks);

        auto files = addSection(page, Text::tr("Files and updates"), "qaflSectionAdvancedFilesStartup");
        if (auto* alternative = check("useAlternativeSaveCheckBox")) {
            addSwitch(page,
                      files,
                      alternative,
                      Text::tr("Save in another way"),
                      Text::tr("Only if saving fails on a network drive or in a synced folder."));
            if (auto* method = findWidget<QComboBox>(generalContents, "alternativeSaveComboBox", generalWidget)) {
                method->setItemText(0, Text::tr("Through a temporary file"));
                method->setItemText(1, Text::tr("Straight into the vault file"));
                addLabeledOption(page,
                                 files,
                                 label(files, Text::tr("Which way")),
                                 method,
                                 Text::tr("Straight into the file is the riskier one: keep backups on."),
                                 false,
                                 true);
            }
        }
        addSwitch(page,
                  files,
                  check("autoSaveNonDataChangesCheckBox"),
                  Text::tr("Save view changes too"),
                  Text::tr("Open folders and the like, even when no item changed."));
        addSwitch(page,
                  files,
                  check("singleInstanceCheckBox"),
                  Text::tr("Run only one copy of Qafl"),
                  Text::tr("Opening Qafl again brings its window to the front."));
        addSwitch(page,
                  files,
                  check("checkForUpdatesOnStartupCheckBox"),
                  Text::tr("Look for a new version"),
                  Text::tr("Once a day, when Qafl starts."));
        addSwitch(page,
                  files,
                  check("checkForUpdatesIncludeBetasCheckBox"),
                  Text::tr("Test versions too"),
                  Text::tr("Sooner, and with more bugs."),
                  true);
        finalizeSection(files);

        buildDisplaySection(page, generalContents);

        auto window = addSection(page, Text::tr("Window and search"), "qaflSectionAdvancedWindow");
        addSwitch(page,
                  window,
                  check("menubarShowCheckBox"),
                  Text::tr("Show the menu bar"),
                  Text::tr("KeePassXC's menus at the top of the window."));
        // The classic toolbar options (show, movable, button style) only change the Classic theme, which
        // uses the upstream Settings pages; in the Qafl themes the top bar is fixed, so they are not shown here.
#if !defined(Q_OS_WIN) && !defined(Q_OS_MACOS)
        // Windows and macOS pick the tray icon colour from the taskbar themselves.
        if (auto* trayIcon = findWidget<QComboBox>(generalContents, "trayIconAppearance", generalWidget)) {
            addLabeledOption(page,
                             window,
                             label(window, Text::tr("Tray icon color")),
                             trayIcon,
                             Text::tr("Pick the icon that is easiest to see on your panel."));
        }
#endif
        if (auto* clearSearch = findWidget<QCheckBox>(securityWidget, "clearSearchCheckBox")) {
            // This number is in minutes, unlike the two in the locking sentence.
            auto numbers = Picks::times({}, Text::tr("Never"), {});
            numbers.offers = {1, 5, 10, 30};
            numbers.words = [](int minutes) { return Picks::durationWords(minutes * 60); };
            numbers.units = {{Text::tr("minutes"), 1}, {Text::tr("hours"), 60}};
            Picks::follow(addChoice(page,
                                    window,
                                    "qaflClearSearchPick",
                                    Text::tr("Clear the search after"),
                                    Text::tr("When it has not been used for a while.")),
                          clearSearch,
                          findWidget<QSpinBox>(securityWidget, "clearSearchSpinBox"),
                          numbers);
        }
        addSwitch(page,
                  window,
                  findWidget<QCheckBox>(securityWidget, "passwordShowDotsCheckBox"),
                  Text::tr("Show dots for empty passwords"),
                  Text::tr("Nobody can tell from the columns list which items have none."));
#ifdef KPXC_FEATURE_NETWORK
        addSwitch(page,
                  window,
                  findWidget<QCheckBox>(securityWidget, "fallbackToSearch"),
                  Text::tr("Ask DuckDuckGo for icons Qafl can't find"),
                  Text::tr("Only when you download an icon yourself. It tells DuckDuckGo the website's name."));
        if (auto* timeout = findWidget<QSpinBox>(generalContents, "faviconTimeoutSpinBox", generalWidget)) {
            addLabeledOption(page,
                             window,
                             label(window, Text::tr("Icon download time limit")),
                             timeout,
                             Text::tr("Qafl gives up on a website's icon after this long."));
        }
#endif
        finalizeSection(window);
    }

} // namespace Qafl::SettingsPages::detail
