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
    namespace
    {
        // A label for an upstream control that had none, or one whose text ended in a colon.
        QLabel* rowLabel(QWidget* parent, QLabel* upstream, const QString& text)
        {
            auto* label = upstream ? upstream : new QLabel(parent);
            label->setText(text);
            label->setTextFormat(Qt::PlainText);
            return label;
        }
    } // namespace

    void SettingsController::buildItemsSection(CalmPage& page, QWidget* generalWidget, QWidget* generalContents)
    {
        auto items = addSection(page, Text::tr("Items"), "qaflSectionItems");
        if (auto* confirmDelete =
                findWidget<QCheckBox>(generalContents, "ConfirmMoveEntryToRecycleBinCheckBox", generalWidget)) {
            confirmDelete->setText(Text::tr("Ask before deleting items"));
            addCheckOption(page,
                           items,
                           confirmDelete,
                           Text::tr("Ask first when you move an item to the recycle bin."));
        }
        if (auto* generate =
                findWidget<QCheckBox>(generalContents, "autoGeneratePasswordForNewEntriesCheckBox", generalWidget)) {
            generate->setText(Text::tr("Suggest a strong password for new items"));
            addCheckOption(page,
                           items,
                           generate,
                           Text::tr("Fill in a new random password when you create a login."));
        }
        if (auto* autocomplete =
                findWidget<QCheckBox>(generalContents, "autocompleteSuggestionsCheckBox", generalWidget)) {
            autocomplete->setText(Text::tr("Suggest usernames and websites while typing"));
            addCheckOption(page,
                           items,
                           autocomplete,
                           Text::tr("Offer usernames and website addresses you have used before."));
        }
        if (auto* expiring =
                findWidget<QCheckBox>(generalContents, "showExpiredEntriesOnDatabaseUnlockCheckBox", generalWidget)) {
            expiring->setText(Text::tr("Show items that expire soon"));
            auto* days =
                findWidget<QSpinBox>(generalContents, "showExpiredEntriesOnDatabaseUnlockOffsetSpinBox", generalWidget);
            if (days) {
                days->setAccessibleName(Text::tr("Days before expiry"));
            }
            addCheckSpinOption(page,
                               items,
                               expiring,
                               days,
                               Text::tr("After you unlock, list items that expire within this many days."));
        }
        if (auto* folderIcon =
                findWidget<QCheckBox>(generalContents, "useGroupIconOnEntryCreationCheckBox", generalWidget)) {
            folderIcon->setText(Text::tr("Give new items their folder's icon"));
            addCheckOption(page,
                           items,
                           folderIcon,
                           Text::tr("A new item starts with the icon of the folder it is created in."));
        }
        finalizeSection(items);
    }

    void SettingsController::buildPowerSections(CalmPage& page,
                                                QWidget* generalWidget,
                                                QWidget* generalContents,
                                                QWidget* securityWidget)
    {
        auto clicks = addSection(page, Text::tr("Clicks and copying"), "qaflSectionAdvancedClicks");
        if (auto* copyOnDoubleClick =
                findWidget<QCheckBox>(generalContents, "EnableCopyOnDoubleClickCheckBox", generalWidget)) {
            copyOnDoubleClick->setText(Text::tr("Copy a field by double-clicking it"));
            addCheckOption(page,
                           clicks,
                           copyOnDoubleClick,
                           Text::tr("In the columns list, double-click a username or password to copy it."));
        }
        if (auto* urlAction = findWidget<QComboBox>(generalContents, "urlDoubleClickComboBox", generalWidget)) {
            // Same three choices and stored values; plain words instead of "entry URL".
            const QStringList choices = {Text::tr("Open it in your browser"), Text::tr("Copy the address"), Text::tr("Edit the item")};
            for (int i = 0; i < urlAction->count() && i < choices.size(); ++i) {
                urlAction->setItemText(i, choices.at(i));
            }
            auto* label = rowLabel(clicks.card,
                                   findWidget<QLabel>(generalContents, "urlDoubleClickLabel", generalWidget),
                                   Text::tr("Double-clicking a website"));
            addLabeledOption(page,
                             clicks,
                             label,
                             urlAction,
                             Text::tr("Choose whether a double-click opens the website or copies its address."));
        }
        if (auto* minimizeOnUrl = findWidget<QCheckBox>(generalContents, "minimizeOnOpenUrlCheckBox", generalWidget)) {
            minimizeOnUrl->setText(Text::tr("Minimize when opening a website"));
            addCheckOption(page,
                           clicks,
                           minimizeOnUrl,
                           Text::tr("Get Qafl out of the way when it opens a website in your browser."));
        }
        if (auto* hideOnCopy = findWidget<QCheckBox>(generalContents, "hideWindowOnCopyCheckBox", generalWidget)) {
            hideOnCopy->setText(Text::tr("Hide Qafl after copying"));
            addCheckOption(page,
                           clicks,
                           hideOnCopy,
                           Text::tr("Step out of the way after you copy a username or password."));
            if (auto* minimize = findWidget<QRadioButton>(generalContents, "minimizeOnCopyRadioButton", generalWidget)) {
                minimize->setText(Text::tr("Minimize the window"));
                addCheckOption(page, clicks, minimize, QString(), true);
            }
            if (auto* background =
                    findWidget<QRadioButton>(generalContents, "dropToBackgroundOnCopyRadioButton", generalWidget)) {
                background->setText(Text::tr("Move it behind other windows"));
                addCheckOption(page, clicks, background, QString(), true);
            }
        }
        if (auto* minimizeAfterUnlock =
                findWidget<QCheckBox>(generalContents, "minimizeAfterUnlockCheckBox", generalWidget)) {
            minimizeAfterUnlock->setText(Text::tr("Minimize after unlocking"));
            addCheckOption(page,
                           clicks,
                           minimizeAfterUnlock,
                           Text::tr("Useful when you unlock only so browser filling can work."));
        }
        finalizeSection(clicks);

        auto files = addSection(page, Text::tr("Files and startup"), "qaflSectionAdvancedFilesStartup");
        if (auto* alternative = findWidget<QCheckBox>(generalContents, "useAlternativeSaveCheckBox", generalWidget)) {
            alternative->setText(Text::tr("Use the alternative saving method"));
            addCheckOption(page,
                           files,
                           alternative,
                           Text::tr("Try this only if saving fails on a network drive or a synced folder."));
            if (auto* method = findWidget<QComboBox>(generalContents, "alternativeSaveComboBox", generalWidget)) {
                addLabeledOption(page,
                                 files,
                                 rowLabel(files.card, nullptr, Text::tr("Saving method")),
                                 method,
                                 Text::tr("How Qafl writes the file when the alternative method is on."),
                                 false,
                                 true);
            }
        }
        if (auto* nonData = findWidget<QCheckBox>(generalContents, "autoSaveNonDataChangesCheckBox", generalWidget)) {
            nonData->setText(Text::tr("Save view changes when locking"));
            addCheckOption(page,
                           files,
                           nonData,
                           Text::tr("Keep things like expanded folders even when no item changed."));
        }
        if (auto* single = findWidget<QCheckBox>(generalContents, "singleInstanceCheckBox", generalWidget)) {
            single->setText(Text::tr("Run only one copy of Qafl"));
            addCheckOption(page,
                           files,
                           single,
                           Text::tr("Opening Qafl again brings the running window to the front."));
        }
        if (auto* updates = findWidget<QCheckBox>(generalContents, "checkForUpdatesOnStartupCheckBox", generalWidget)) {
            updates->setText(Text::tr("Check for updates"));
            addCheckOption(page,
                           files,
                           updates,
                           Text::tr("Look for a new version once a day when Qafl starts."));
        }
        if (auto* betas = findWidget<QCheckBox>(generalContents, "checkForUpdatesIncludeBetasCheckBox", generalWidget)) {
            betas->setText(Text::tr("Include test versions"));
            addCheckOption(page,
                           files,
                           betas,
                           Text::tr("Also offer pre-release versions. They may have bugs."),
                           true);
        }
        finalizeSection(files);

        auto window = addSection(page, Text::tr("Menus and toolbar"), "qaflSectionAdvancedWindow");
        if (auto* menubar = findWidget<QCheckBox>(generalContents, "menubarShowCheckBox", generalWidget)) {
            menubar->setText(Text::tr("Show the menu bar"));
            addCheckOption(page,
                           window,
                           menubar,
                           Text::tr("Show the classic File, Edit and View menus at the top of the window."));
        }
        // The classic toolbar options (show, movable, button style) only change the Classic theme, which
        // uses the upstream Settings pages; in the Qafl themes the top bar is fixed, so they are not shown here.
#if !defined(Q_OS_WIN) && !defined(Q_OS_MACOS)
        // Windows and macOS pick the tray icon colour from the taskbar themselves.
        if (auto* trayIcon = findWidget<QComboBox>(generalContents, "trayIconAppearance", generalWidget)) {
            addLabeledOption(page,
                             window,
                             rowLabel(window.card,
                                      findWidget<QLabel>(generalContents, "trayIconAppearanceLabel", generalWidget),
                                      Text::tr("Tray icon colour")),
                             trayIcon,
                             Text::tr("Pick the icon that is easiest to see on your panel."));
        }
#endif
        finalizeSection(window);

        auto search = addSection(page, Text::tr("Search and icons"), "qaflSectionAdvancedSearch");
        if (auto* clearSearch = findWidget<QCheckBox>(securityWidget, "clearSearchCheckBox")) {
            clearSearch->setText(Text::tr("Clear the search after"));
            addCheckSpinOption(page,
                               search,
                               clearSearch,
                               findWidget<QSpinBox>(securityWidget, "clearSearchSpinBox"),
                               Text::tr("Empty the search box after it has not been used for a while."));
        }
        if (auto* dots = findWidget<QCheckBox>(securityWidget, "passwordShowDotsCheckBox")) {
            dots->setText(Text::tr("Show dots for empty passwords"));
            addCheckOption(page,
                           search,
                           dots,
                           Text::tr("Hide whether an item has a password in the columns list."));
        }
#ifdef KPXC_FEATURE_NETWORK
        if (auto* fallback = findWidget<QCheckBox>(securityWidget, "fallbackToSearch")) {
            fallback->setText(Text::tr("Ask DuckDuckGo for icons Qafl can't find"));
            addCheckOption(page,
                           search,
                           fallback,
                           Text::tr("Only when you download an icon yourself. It tells DuckDuckGo the website's name."));
        }
        if (auto* timeout = findWidget<QSpinBox>(generalContents, "faviconTimeoutSpinBox", generalWidget)) {
            addLabeledOption(page,
                             search,
                             rowLabel(search.card,
                                      findWidget<QLabel>(generalContents, "faviconTimeoutLabel", generalWidget),
                                      Text::tr("Icon download time limit")),
                             timeout,
                             Text::tr("Give up on a website's icon after this many seconds."),
                             true);
        }
#endif
        finalizeSection(search);
    }

} // namespace Qafl::SettingsPages::detail
