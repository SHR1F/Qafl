#  Copyright (C) 2026 KeePassXC Team <team@keepassxc.org>
#  Copyright (C) 2010 Felix Geyer <debfx@fobos.de>
#
#  This program is free software: you can redistribute it and/or modify
#  it under the terms of the GNU General Public License as published by
#  the Free Software Foundation, either version 2 or (at your option)
#  version 3 of the License.
#
#  This program is distributed in the hope that it will be useful,
#  but WITHOUT ANY WARRANTY; without even the implied warranty of
#  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
#  GNU General Public License for more details.
#
#  You should have received a copy of the GNU General Public License
#  along with this program.  If not, see <http://www.gnu.org/licenses/>.

include_directories(${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_BINARY_DIR})

set(core_SOURCES
        core/Alloc.cpp
        core/AutoTypeAssociations.cpp
        core/Base32.cpp
        core/Bootstrap.cpp
        core/Clock.cpp
        core/Config.cpp
        core/CustomData.cpp
        core/Database.cpp
        core/DatabaseStats.cpp
        core/Entry.cpp
        core/EntryAttachments.cpp
        core/EntryAttributes.cpp
        core/EntryPlaceholders.cpp
        core/EntrySearcher.cpp
        core/FileWatcher.cpp
        core/Group.cpp
        core/HibpOffline.cpp
        core/InactivityTimer.cpp
        core/Merger.cpp
        core/Metadata.cpp
        core/ModifiableObject.cpp
        core/PasswordGenerator.cpp
        core/PasswordHealth.cpp
        core/PassphraseGenerator.cpp
        core/Resources.cpp
        core/SignalMultiplexer.cpp
        core/TimeDelta.cpp
        core/TimeInfo.cpp
        core/Tools.cpp
        core/Totp.cpp
        core/Translator.cpp
        cli/Utils.cpp
        crypto/Crypto.cpp
        crypto/CryptoHash.cpp
        crypto/Random.cpp
        crypto/SymmetricCipher.cpp
        crypto/kdf/Kdf.cpp
        crypto/kdf/AesKdf.cpp
        crypto/kdf/Argon2Kdf.cpp
        format/BitwardenReader.cpp
        format/CsvExporter.cpp
        format/CsvParser.cpp
        format/HtmlExporter.cpp
        format/KeePass1Reader.cpp
        format/KeePass2.cpp
        format/KeePass2RandomStream.cpp
        format/KdbxReader.cpp
        format/KdbxWriter.cpp
        format/KdbxXmlReader.cpp
        format/KeePass2Reader.cpp
        format/KeePass2Writer.cpp
        format/Kdbx3Reader.cpp
        format/Kdbx3Writer.cpp
        format/Kdbx4Reader.cpp
        format/Kdbx4Writer.cpp
        format/KdbxXmlWriter.cpp
        format/OpData01.cpp
        format/OPUXReader.cpp
        format/OpVaultReader.cpp
        format/OpVaultReaderAttachments.cpp
        format/OpVaultReaderBandEntry.cpp
        format/OpVaultReaderSections.cpp
        format/ProtonPassReader.cpp
        keys/CompositeKey.cpp
        keys/FileKey.cpp
        keys/PasswordKey.cpp
        keys/ChallengeResponseKey.cpp
        keys/drivers/YubiKey.h
        keys/drivers/YubiKey.cpp
        keys/drivers/YubiKeyInterface.cpp
        keys/drivers/YubiKeyInterfaceUSB.cpp
        keys/drivers/YubiKeyInterfacePCSC.cpp
        streams/HashedBlockStream.cpp
        streams/HashingStream.cpp
        streams/HmacBlockStream.cpp
        streams/LayeredStream.cpp
        streams/qtiocompressor.cpp
        streams/StoreDataStream.cpp
        streams/SymmetricCipherStream.cpp)

set(gui_SOURCES
        gui/styles/styles.qrc
        gui/styles/StateColorPalette.cpp
        gui/styles/base/phantomcolor.cpp
        gui/styles/base/BaseStyle.cpp
        gui/styles/dark/DarkStyle.cpp
        gui/styles/light/LightStyle.cpp
        gui/styles/qafl/QaflType.cpp
        gui/styles/qafl/QaflPalette.cpp # QAFL-HOOK: Qafl styling
        gui/styles/qafl/QaflPainter.cpp # QAFL-HOOK: Qafl styling
        gui/styles/qafl/QaflMotion.cpp # QAFL-HOOK: Qafl motion
        gui/styles/qafl/QaflIcons.cpp # QAFL-HOOK: Qafl icon theme
        gui/styles/qafl/QaflMark.cpp # QAFL-HOOK: the live logo
        gui/styles/qafl/QaflDoor.cpp # QAFL-HOOK: the door and how it opens
        gui/styles/qafl/QaflRows.cpp # QAFL-HOOK: groups of rows
        gui/styles/qafl/QaflFieldRow.cpp # QAFL-HOOK: a saved value whose row copies it
        gui/styles/qafl/QaflCode.cpp # QAFL-HOOK: the one-time code and the time it has left
        gui/styles/qafl/QaflDateBox.cpp # QAFL-HOOK: one date and time box
        gui/styles/qafl/QaflSheet.cpp # QAFL-HOOK: the one shape of small windows
        gui/styles/qafl/QaflSmallWindow.cpp # QAFL-HOOK: the one shape of small windows
        gui/styles/qafl/QaflEmptyPlace.cpp # QAFL-HOOK: a page with nothing on it
        gui/qafl/safety/QaflCodes.cpp # QAFL-HOOK: every one-time code on one page
        gui/styles/qafl/QaflNote.cpp # QAFL-HOOK: a tinted note with a sentence and a button
        gui/qafl/shell/QaflLayout.cpp # QAFL-HOOK: Qafl layout
        gui/qafl/shell/QaflDetailSheet.cpp # QAFL-HOOK: the item page's sheet and its joined row
        gui/qafl/shell/QaflLayoutPreviewCard.cpp # QAFL-HOOK: Qafl entry preview card construction
        gui/qafl/shell/QaflLayoutPreviewCardRefresh.cpp # QAFL-HOOK: Qafl entry preview card refresh
        gui/qafl/shell/QaflLayoutPreviewCardSections.cpp # QAFL-HOOK: Qafl entry preview card sections
        gui/qafl/shell/QaflLayoutPreviewCardDetails.cpp # QAFL-HOOK: Qafl entry preview card details
        gui/qafl/shell/QaflLayoutSearch.cpp # QAFL-HOOK: Qafl sidebar search and favorites
        gui/qafl/shell/QaflLayoutPreview.cpp # QAFL-HOOK: Qafl entry preview polish
        gui/qafl/shell/QaflCockpit.cpp # QAFL-HOOK: Qafl credential cockpit
        gui/qafl/shell/QaflLargeType.cpp # QAFL-HOOK: a secret one character at a time
        gui/qafl/entry/QaflEdit.cpp # QAFL-HOOK: Qafl in-place editor
        gui/qafl/entry/QaflEditCard.cpp # QAFL-HOOK: Qafl in-place editor card
        gui/qafl/entry/QaflEditCardRare.cpp # QAFL-HOOK: Qafl in-place editor card, the rows under the form
        gui/qafl/entry/QaflEditCardSections.cpp # QAFL-HOOK: Qafl in-place editor card sections
        gui/qafl/entry/QaflEditCardSave.cpp # QAFL-HOOK: Qafl in-place editor card saving
        gui/qafl/shell/QaflShell.cpp # QAFL-HOOK: Qafl main window shell
        gui/qafl/shell/QaflIsland.cpp # QAFL-HOOK: the live mark and its messages
        gui/qafl/shell/QaflShellSidebar.cpp # QAFL-HOOK: Qafl main window sidebar construction
        gui/qafl/shell/QaflShellSidebarPages.cpp # QAFL-HOOK: Qafl main window sidebar pages
        gui/qafl/shell/QaflShellSidebarEvents.cpp # QAFL-HOOK: Qafl main window sidebar events and refresh
        gui/qafl/shell/QaflShellVaultSwitcher.cpp # QAFL-HOOK: Qafl vault switcher menu
        gui/qafl/shell/QaflShellSearch.cpp # QAFL-HOOK: Qafl toolbar search hint
        gui/qafl/shell/QaflShellCommands.cpp # QAFL-HOOK: commands only Qafl has, and the button that lists all of them
        gui/qafl/home/QaflHome.cpp # QAFL-HOOK: Qafl Home view
        gui/qafl/home/QaflHomeWidget.cpp # QAFL-HOOK: Qafl Home view
        gui/styles/qafl/QaflMenus.cpp # QAFL-HOOK: Qafl menus
        gui/qafl/settings/QaflSettings.cpp # QAFL-HOOK: Qafl appearance settings
        gui/qafl/shell/QaflLanguage.cpp # QAFL-HOOK: UI layout direction
        gui/qafl/vault/QaflSettingsImport.cpp # QAFL-HOOK: first-run settings import
        gui/qafl/entry/QaflQrScanner.cpp # QAFL-HOOK: offline QR code scanner
        gui/styles/qafl/QaflCards.cpp # QAFL-HOOK: Qafl card list
        gui/qafl/entry/QaflTypeCards.cpp # QAFL-HOOK: what each kind of item saves and how it reads
        gui/qafl/shell/QaflCommandPalette.cpp # QAFL-HOOK: Qafl quick search
        gui/qafl/shell/QaflCommandPaletteLifecycle.cpp # QAFL-HOOK: Qafl quick search lifecycle
        gui/qafl/shell/QaflCommandPaletteCommands.cpp # QAFL-HOOK: every command, for the search
        gui/qafl/shell/QaflKeyboardLayout.cpp # QAFL-HOOK: the same keys on the other keyboard
        gui/qafl/shell/QaflSearchRow.cpp # QAFL-HOOK: a row of results, for both searches
        gui/qafl/quick/QaflQuickAccess.cpp # QAFL-HOOK: Ctrl+Shift+Space quick access panel
        gui/qafl/quick/QaflQuickParts.cpp # QAFL-HOOK: what the quick access panel is made of
        gui/qafl/shell/QaflShortcuts.cpp # QAFL-HOOK: Qafl keyboard shortcuts overlay
        gui/qafl/shell/QaflTray.cpp # QAFL-HOOK: the tray menu
        gui/qafl/shell/QaflUndo.cpp # QAFL-HOOK: undo after a delete
        gui/qafl/home/QaflNewItem.cpp # QAFL-HOOK: Qafl styling
        gui/qafl/home/QaflNewItemPicker.cpp # QAFL-HOOK: the window under New
        gui/qafl/home/QaflPaste.cpp # QAFL-HOOK: a pasted message sorted into fields
        gui/qafl/onboarding/QaflOnboarding.cpp # QAFL-HOOK: Qafl welcome, unlock card, and empty state
        gui/qafl/onboarding/QaflOnboardingWelcome.cpp # QAFL-HOOK: Qafl welcome, unlock card, and empty state
        gui/qafl/onboarding/QaflDoorTrouble.cpp # QAFL-HOOK: a vault whose file is away or damaged
        gui/qafl/onboarding/QaflOnboardingUnlock.cpp # QAFL-HOOK: Qafl welcome, unlock card, and empty state
        gui/qafl/onboarding/QaflVaultSign.cpp # QAFL-HOOK: the color and icon of a vault on its door
        gui/qafl/onboarding/QaflOnboardingEmptyState.cpp # QAFL-HOOK: Qafl welcome, unlock card, and empty state
        gui/qafl/vault/QaflNewVault.cpp # QAFL-HOOK: Qafl new-vault steps and automatic backups
        gui/qafl/vault/QaflBackups.cpp # QAFL-HOOK: finding and trying the backups of a vault
        gui/qafl/vault/QaflNewVaultPlace.cpp # QAFL-HOOK: where a new vault is kept
        gui/qafl/vault/QaflNewPassword.cpp # QAFL-HOOK: a new master password, typed twice
        gui/qafl/vault/QaflVaultReady.cpp # QAFL-HOOK: what is worth doing with a new vault
        gui/qafl/vault/QaflWizardParts.cpp # QAFL-HOOK: what the windows with steps have in common
        gui/qafl/entry/QaflEmergencySheet.cpp # QAFL-HOOK: Qafl emergency sheet
        gui/qafl/entry/QaflFolder.cpp # QAFL-HOOK: a folder in one small window
        gui/qafl/safety/QaflWatchtower.cpp # QAFL-HOOK: Qafl Watchtower page
        gui/qafl/safety/QaflWatchtowerAnalysis.cpp # QAFL-HOOK: Qafl Watchtower analysis
        gui/qafl/safety/QaflSafetyLeaks.cpp # QAFL-HOOK: the leak check of the Safety page
        gui/qafl/safety/QaflSafetyList.cpp # QAFL-HOOK: the items of one Safety check
        gui/qafl/safety/QaflSafetyPins.cpp # QAFL-HOOK: the Safety checks as pins
        gui/qafl/windows/QaflWindows.cpp # QAFL-HOOK: the content of the small windows
        gui/qafl/windows/QaflWindowsAnswers.cpp # QAFL-HOOK: the content of the small windows
        gui/qafl/windows/QaflWindowsParts.cpp # QAFL-HOOK: the content of the small windows
        gui/qafl/windows/QaflWindowsItem.cpp # QAFL-HOOK: the content of the small windows
        gui/qafl/windows/QaflWindowsBrowser.cpp # QAFL-HOOK: the content of the small windows
        gui/qafl/safety/QaflChange.cpp # QAFL-HOOK: the guided change of a password
        gui/qafl/safety/QaflSafetySummary.cpp # QAFL-HOOK: Qafl account safety summary
        gui/styles/qafl/QaflDialogs.cpp # QAFL-HOOK: Qafl generator and application settings
        gui/qafl/settings/QaflSentence.cpp # QAFL-HOOK: a setting said as a sentence
        gui/qafl/settings/QaflSettingsPicks.cpp # QAFL-HOOK: choices that stand for upstream settings controls
        gui/qafl/settings/QaflSettingsSearch.cpp # QAFL-HOOK: the search in Settings
        gui/qafl/settings/QaflSettingsPages.cpp # QAFL-HOOK: Qafl application settings pages
        gui/qafl/settings/QaflSettingsController.cpp # QAFL-HOOK: Qafl application settings controller
        gui/qafl/settings/QaflSettingsGeneralPage.cpp # QAFL-HOOK: Qafl application settings general page
        gui/qafl/settings/QaflSettingsAppearancePage.cpp # QAFL-HOOK: Qafl application settings appearance page
        gui/qafl/settings/QaflSettingsSecurityPage.cpp # QAFL-HOOK: Qafl application settings security page
        gui/qafl/settings/QaflSettingsSiteLogosPage.cpp # QAFL-HOOK: Qafl application settings site logos page
        gui/qafl/settings/QaflSettingsBrowserPage.cpp # QAFL-HOOK: Qafl application settings browser page
        gui/qafl/settings/QaflSettingsBackupsPage.cpp # QAFL-HOOK: Qafl application settings backups page
        gui/qafl/settings/QaflSyncPanel.cpp # QAFL-HOOK: Qafl application settings, where a vault is kept
        gui/qafl/settings/QaflSettingsExtraPages.cpp # QAFL-HOOK: Qafl rows for the SSH agent and sharing pages
        gui/qafl/settings/QaflSettingsImportExportPage.cpp # QAFL-HOOK: Qafl application settings import and export page
        gui/qafl/settings/QaflSettingsLanguagePage.cpp # QAFL-HOOK: Qafl application settings language page
        gui/qafl/settings/QaflSettingsAccessibilityPage.cpp # QAFL-HOOK: Qafl application settings accessibility page
        gui/qafl/settings/QaflSettingsAboutPage.cpp # QAFL-HOOK: Qafl application settings about page
        gui/qafl/settings/QaflSettingsAdvancedPage.cpp # QAFL-HOOK: Qafl application settings advanced page
        gui/qafl/settings/QaflSettingsMoreRows.cpp # QAFL-HOOK: Qafl settings rows for the old KeePassXC tabs
        gui/qafl/vault/QaflVaultSettings.cpp # QAFL-HOOK: Qafl calm vault settings
        gui/qafl/vault/QaflVaultSettingsMore.cpp # QAFL-HOOK: browsers, icons and sharing of one vault
        gui/qafl/vault/QaflVaultSettingsOpening.cpp # QAFL-HOOK: how one vault opens
        gui/qafl/vault/QaflImport.cpp # QAFL-HOOK: Qafl calm import wizard
        gui/AboutDialog.cpp
        gui/ActionCollection.cpp
        gui/Application.cpp
        gui/CategoryListWidget.cpp
        gui/Clipboard.cpp
        gui/CloneDialog.cpp
        gui/DatabaseIcons.cpp
        gui/DatabaseOpenWidget.cpp
        gui/DatabaseTabWidget.cpp
        gui/DatabaseWidget.cpp
        gui/DatabaseWidgetStateSync.cpp
        gui/EntryPreviewWidget.cpp
        gui/DialogyWidget.cpp
        gui/EditWidget.cpp
        gui/EditWidgetIcons.cpp
        gui/EditWidgetProperties.cpp
        gui/FileDialog.cpp
        gui/Font.cpp
        gui/GuiTools.cpp
        gui/HtmlGuiExporter.cpp
        gui/IconModels.cpp
        gui/KMessageWidget.cpp
        gui/MainWindow.cpp
        gui/MergeDialog.cpp
        gui/MessageBox.cpp
        gui/MessageWidget.cpp
        gui/PasswordWidget.cpp
        gui/PasswordGeneratorWidget.cpp
        gui/ApplicationSettingsWidget.cpp
        gui/Icons.cpp
        gui/SearchWidget.cpp
        gui/SettingsWidget.cpp
        gui/SortFilterHideProxyModel.cpp
        gui/SquareSvgWidget.cpp
        gui/ShortcutSettingsPage.cpp
        gui/TotpSetupDialog.cpp
        gui/TotpDialog.cpp
        gui/TotpExportSettingsDialog.cpp
        gui/DatabaseOpenDialog.cpp
        gui/URLEdit.cpp
        gui/UrlTools.cpp
        gui/WelcomeWidget.cpp
        gui/csvImport/CsvImportWidget.cpp
        gui/csvImport/CsvParserModel.cpp
        gui/entry/AutoTypeAssociationsModel.cpp
        gui/entry/EditEntryWidget.cpp
        gui/entry/EntryAttachmentsModel.cpp
        gui/entry/EntryAttachmentsWidget.cpp
        gui/entry/EntryAttributesModel.cpp
        gui/entry/EditEntryAttachmentsDialog.cpp
        gui/entry/PreviewEntryAttachmentsDialog.cpp
        gui/entry/attachments/TextAttachmentsWidget.cpp
        gui/entry/attachments/ImageAttachmentsWidget.cpp
        gui/entry/attachments/ImageAttachmentsView.cpp
        gui/entry/attachments/TextAttachmentsPreviewWidget.cpp
        gui/entry/attachments/TextAttachmentsEditWidget.cpp
        gui/entry/attachments/AttachmentWidget.cpp
        gui/entry/EntryHistoryModel.cpp
        gui/entry/EntryModel.cpp
        gui/entry/EntryView.cpp
        gui/export/ExportDialog.cpp
        gui/group/EditGroupWidget.cpp
        gui/group/GroupModel.cpp
        gui/group/GroupView.cpp
        gui/tag/TagModel.cpp
        gui/tag/TagView.cpp
        gui/tag/TagsEdit.cpp
        gui/databasekey/KeyComponentWidget.cpp
        gui/databasekey/PasswordEditWidget.cpp
        gui/databasekey/YubiKeyEditWidget.cpp
        gui/databasekey/KeyFileEditWidget.cpp
        gui/dbsettings/DatabaseSettingsWidget.cpp
        gui/dbsettings/DatabaseSettingsDialog.cpp
        gui/dbsettings/DatabaseSettingsWidgetGeneral.cpp
        gui/dbsettings/DatabaseSettingsWidgetMaintenance.cpp
        gui/dbsettings/DatabaseSettingsWidgetMetaDataSimple.cpp
        gui/dbsettings/DatabaseSettingsWidgetEncryption.cpp
        gui/dbsettings/DatabaseSettingsWidgetDatabaseKey.cpp
        gui/remote/DatabaseSettingsWidgetRemote.cpp
        gui/remote/RemoteHandler.cpp
        gui/remote/RemoteProcess.cpp
        gui/remote/RemoteSettings.cpp
        gui/reports/ReportsWidget.cpp
        gui/reports/ReportsDialog.cpp
        gui/reports/ReportsWidgetHealthcheck.cpp
        gui/reports/ReportsPageHealthcheck.cpp
        gui/reports/ReportsWidgetHibp.cpp
        gui/reports/ReportsPageHibp.cpp
        gui/reports/ReportsWidgetStatistics.cpp
        gui/reports/ReportsPageStatistics.cpp
        gui/osutils/DeviceListener.cpp
        gui/osutils/OSUtilsBase.cpp
        gui/osutils/ScreenLockListener.cpp
        gui/osutils/ScreenLockListenerPrivate.cpp
        gui/widgets/ElidedLabel.cpp
        gui/widgets/KPToolBar.cpp
        gui/widgets/PopupHelpWidget.cpp
        gui/widgets/ShortcutWidget.cpp
        gui/wizard/ImportWizard.cpp
        gui/wizard/ImportWizardPageReview.cpp
        gui/wizard/ImportWizardPageSelect.cpp
        gui/wizard/NewDatabaseWizard.cpp
        gui/wizard/NewDatabaseWizardPage.cpp
        gui/wizard/NewDatabaseWizardPageMetaData.cpp
        gui/wizard/NewDatabaseWizardPageEncryption.cpp
        gui/wizard/NewDatabaseWizardPageDatabaseKey.cpp
        quickunlock/QuickUnlockInterface.cpp
        ../share/icons/icons.qrc
        ../share/icons/qaflicons.qrc # QAFL-HOOK: Qafl icon theme
        ../share/icons/qaflbrand.qrc
        ../share/qafl/qaflbrands.qrc
        ../share/fonts/qaflfonts.qrc # QAFL-HOOK: the Qafl fonts
        ../share/qafl/sites/qaflsites.qrc # QAFL-HOOK: offline Security Radar directory
        ../share/wizard/wizard.qrc)

if(APPLE)
    list(APPEND gui_SOURCES
            gui/osutils/macutils/DeviceListenerMac.cpp
            gui/osutils/macutils/MacPasteboard.cpp
            gui/osutils/macutils/MacUtils.cpp
            gui/osutils/macutils/ScreenLockListenerMac.cpp
            gui/osutils/macutils/AppKitImpl.mm
            gui/osutils/macutils/AppKit.h
            quickunlock/TouchID.mm)

    # TODO: Remove -Wno-error once deprecation warnings have been resolved.
    set_source_files_properties(quickunlock/TouchID.mm PROPERTY COMPILE_FLAGS "-Wno-old-style-cast")
endif()

if(UNIX AND NOT APPLE)
    list(APPEND gui_SOURCES
            gui/osutils/nixutils/DesktopPortal.cpp
            gui/osutils/nixutils/DeviceListenerLibUsb.cpp
            gui/osutils/nixutils/GlobalShortcutsPortal.cpp
            gui/osutils/nixutils/NixUtils.cpp
            gui/osutils/nixutils/RemoteDesktopPortal.cpp
            gui/osutils/nixutils/ScreenLockListenerDBus.cpp
    )
    if("${CMAKE_SYSTEM}" MATCHES "Linux")
        list(APPEND core_SOURCES
                quickunlock/Polkit.cpp
                quickunlock/PolkitDbusTypes.cpp)
    endif()
    if(WITH_X11)
        list(APPEND gui_SOURCES
            gui/osutils/nixutils/X11Funcs.cpp)
    endif()
    qt6_add_dbus_adaptor(gui_SOURCES
            gui/org.keepassxc.KeePassXC.MainWindow.xml
            gui/MainWindow.h
            MainWindow)

    set_source_files_properties(
        quickunlock/dbus/org.freedesktop.PolicyKit1.Authority.xml
        PROPERTIES
        INCLUDE "quickunlock/PolkitDbusTypes.h"
        )
    qt6_add_dbus_interface(core_SOURCES
        quickunlock/dbus/org.freedesktop.PolicyKit1.Authority.xml
        polkit_dbus
    )
    qt6_add_dbus_interface(core_SOURCES
        gui/osutils/nixutils/dbus/org.freedesktop.portal.Request.xml
        xdp_request
    )
    qt6_add_dbus_interface(core_SOURCES
        gui/osutils/nixutils/dbus/org.freedesktop.portal.Session.xml
        xdp_session
    )
    qt6_add_dbus_interface(core_SOURCES
        gui/osutils/nixutils/dbus/org.freedesktop.portal.GlobalShortcuts.xml
        xdp_globalshortcuts
    )
    qt6_add_dbus_interface(core_SOURCES
        gui/osutils/nixutils/dbus/org.freedesktop.portal.RemoteDesktop.xml
        xdp_remotedesktop
    )
    qt6_add_dbus_interface(core_SOURCES
        gui/osutils/nixutils/dbus/org.freedesktop.portal.Clipboard.xml
        xdp_clipboard
    )
endif()

if(WIN32)
    list(APPEND gui_SOURCES
            gui/osutils/winutils/DeviceListenerWin.cpp
            gui/osutils/winutils/ScreenLockListenerWin.cpp
            gui/osutils/winutils/WinUtils.cpp
            quickunlock/WindowsHello.cpp) # QAFL-HOOK: cross-compiler Windows Hello (DPAPI + WinRT C-ABI)
endif()

add_subdirectory(browser)
add_subdirectory(proxy)
if(KPXC_FEATURE_BROWSER)
    set(browser_LIB browser)
    list(APPEND gui_SOURCES
            gui/qafl/entry/QaflEnrollTotp.cpp # QAFL-HOOK: browser TOTP enrollment dialog
            gui/qafl/entry/QaflPasskeys.cpp # QAFL-HOOK: the passkeys of the open vault
            gui/dbsettings/DatabaseSettingsWidgetBrowser.cpp
            gui/entry/EntryURLModel.cpp
            gui/reports/ReportsPageBrowserStatistics.cpp
            gui/reports/ReportsPagePasskeys.cpp
            gui/reports/ReportsWidgetBrowserStatistics.cpp
            gui/reports/ReportsWidgetPasskeys.cpp
            gui/passkeys/PasskeyExporter.cpp
            gui/passkeys/PasskeyExportDialog.cpp
            gui/passkeys/PasskeyImporter.cpp
            gui/passkeys/PasskeyImportDialog.cpp)
endif()

if(KPXC_FEATURE_NETWORK)
    list(APPEND gui_SOURCES
            networking/HibpDownloader.cpp
            networking/NetworkManager.cpp
            networking/UpdateChecker.cpp
            gui/UpdateCheckDialog.cpp
            gui/IconDownloader.cpp
            gui/IconDownloaderDialog.cpp
            gui/qafl/vault/QaflCloudAccount.cpp # QAFL-HOOK: whose cloud a vault is in
        gui/qafl/vault/QaflKeyRows.cpp # QAFL-HOOK: what opens a vault, a row for each
        gui/qafl/vault/QaflOpenFromCloud.cpp # QAFL-HOOK: open existing vault from cloud
            gui/qafl/entry/QaflSiteLogos.cpp # QAFL-HOOK: Qafl automatic site logos
            gui/qafl/updater/QaflUpdater.cpp          # QAFL-HOOK: SHA-256 verified in-app auto-updater
            gui/qafl/updater/QaflUpdaterManager.cpp   # QAFL-HOOK: SHA-256 verified in-app auto-updater
            gui/qafl/updater/QaflUpdaterDialog.cpp    # QAFL-HOOK: SHA-256 verified in-app auto-updater
            gui/qafl/updater/QaflReleaseSignature.cpp) # QAFL-HOOK: Ed25519 release signature verification
endif()

add_subdirectory(cli)
add_subdirectory(thirdparty)

add_subdirectory(autotype)
set(autotype_LIB autotype)

# TODO: Refactor to gui sources
add_subdirectory(qrcode)
set(qrcode_LIB qrcode)

# TODO: Move to gui sources on refactor
add_subdirectory(keeshare)
set(keeshare_LIB keeshare)

add_subdirectory(sshagent)
if(KPXC_FEATURE_SSHAGENT)
    set(sshagent_LIB sshagent)
endif()

add_subdirectory(fdosecrets)
if(KPXC_FEATURE_FDOSECRETS)
    set(fdosecrets_LIB fdosecrets)
endif()

configure_file(config-keepassx.h.in ${CMAKE_CURRENT_BINARY_DIR}/config-keepassx.h)
configure_file(git-info.h.in ${CMAKE_CURRENT_BINARY_DIR}/git-info.h)

# SVG Widgets
find_package(Qt6 REQUIRED COMPONENTS SvgWidgets)

# Core Library Definition
add_library(keepassxc_core STATIC ${core_SOURCES})
target_compile_definitions(keepassxc_core PRIVATE KPXC_BUILDING_CORE)
target_link_libraries(keepassxc_core 
        ${qrcode_LIB}
        Qt6::Core
        Qt6::Concurrent
        ${BOTAN_LIBRARIES}
        ${PCSC_LIBRARIES}
        ${ZXCVBN_LIBRARIES}
        ${ZLIB_LIBRARIES}
        ${MINIZIP_LIBRARIES}
        ${thirdparty_LIBRARIES})

if(KPXC_FEATURE_NETWORK)
    add_subdirectory(cloud)
    set(cloud_LIB qafl_cloud)
endif()

# GUI Library Definition
set_source_files_properties(gui/qafl/shell/QaflLayout.cpp PROPERTIES SKIP_AUTOUIC ON) # QAFL-HOOK: reuse the generated entry preview header
set_source_files_properties(gui/qafl/shell/QaflLayoutPreviewCard.cpp gui/qafl/shell/QaflLayoutPreviewCardRefresh.cpp gui/qafl/shell/QaflLayoutPreviewCardSections.cpp gui/qafl/shell/QaflLayoutPreviewCardDetails.cpp gui/qafl/shell/QaflLayoutSearch.cpp gui/qafl/shell/QaflLayoutPreview.cpp PROPERTIES SKIP_AUTOUIC ON) # QAFL-HOOK: reuse the generated entry preview header
set_source_files_properties(gui/qafl/onboarding/QaflOnboarding.cpp PROPERTIES SKIP_AUTOUIC ON) # QAFL-HOOK: reuse the generated unlock UI header
set_source_files_properties(gui/qafl/onboarding/QaflOnboardingWelcome.cpp PROPERTIES SKIP_AUTOUIC ON) # QAFL-HOOK: reuse the generated unlock UI header
set_source_files_properties(gui/qafl/onboarding/QaflOnboardingUnlock.cpp PROPERTIES SKIP_AUTOUIC ON) # QAFL-HOOK: reuse the generated unlock UI header
set_source_files_properties(gui/qafl/onboarding/QaflOnboardingEmptyState.cpp PROPERTIES SKIP_AUTOUIC ON) # QAFL-HOOK: reuse the generated unlock UI header
add_library(keepassxc_gui STATIC ${gui_SOURCES})
target_compile_definitions(keepassxc_gui PRIVATE KPXC_BUILDING_CORE)
target_link_libraries(keepassxc_gui
        keepassxc_core
        Qt6::Network
        Qt6::SvgWidgets
        Qt6::Widgets
        ${autotype_LIB}
        ${browser_LIB}
        ${cloud_LIB}
        ${fdosecrets_LIB}
        ${keeshare_LIB}
        ${sshagent_LIB})

find_package(ZXing QUIET)
if(ZXing_FOUND)
    target_compile_definitions(keepassxc_gui PUBLIC QAFL_HAVE_ZXING=1)
    target_link_libraries(keepassxc_gui ZXing::ZXing)
endif()

if(APPLE)
    target_link_libraries(keepassxc_gui "-framework Foundation -framework AppKit -framework Carbon -framework Security -framework LocalAuthentication -framework ScreenCaptureKit")
    if(Qt6MacExtras_FOUND)
        target_link_libraries(keepassxc_gui Qt6::MacExtras)
    endif()
endif()
if(HAIKU)
    target_link_libraries(keepassxc_gui network)
endif()
if(UNIX AND NOT APPLE)
    target_link_libraries(keepassxc_core Qt6::DBus ${LIBUSB_LIBRARIES})
    if("${CMAKE_SYSTEM}" MATCHES "Linux")
        target_link_libraries(keepassxc_core ${KEYUTILS_LIBRARIES})
    endif()
    if(WITH_X11)
        target_link_libraries(keepassxc_gui X11)
    endif()
endif()
if(WIN32)
    target_link_libraries(keepassxc_gui
            Wtsapi32
            Ws2_32
            Crypt32
            Secur32
            Advapi32
            Ole32
            RuntimeObject)
endif()

# Main Executable Definition
unset(_restore_vcpkg_applocal_deps)
if(WIN32 AND WITH_BUILD_QT AND VCPKG_APPLOCAL_DEPS)
    set(VCPKG_APPLOCAL_DEPS OFF)
    set(_restore_vcpkg_applocal_deps ON)
endif()
add_executable(${PROGNAME} main.cpp)
if(_restore_vcpkg_applocal_deps)
    set(VCPKG_APPLOCAL_DEPS ON)
    unset(_restore_vcpkg_applocal_deps)
endif()
target_link_libraries(${PROGNAME} keepassxc_gui)
set_target_properties(${PROGNAME} PROPERTIES ENABLE_EXPORTS ON)

if(WIN32)
    set_target_properties(${PROGNAME} PROPERTIES WIN32_EXECUTABLE ON)
    include(GenerateProductVersion)
    generate_product_version(
            WIN32_ResourceFiles
            NAME "Qafl"
            ORIGINAL_FILENAME "${PROGNAME}.exe"
            COMPANY_NAME "KeePassXC Team (upstream) and Qafl contributors"
            COMPANY_COPYRIGHT "Copyright (C) KeePassXC Team and Qafl contributors"
            VERSION_MAJOR ${KEEPASSXC_VERSION_MAJOR}
            VERSION_MINOR ${KEEPASSXC_VERSION_MINOR}
            VERSION_PATCH ${KEEPASSXC_VERSION_PATCH}
    )
    list(APPEND WIN32_ResourceFiles "${CMAKE_SOURCE_DIR}/share/windows/icon.rc")
    set_property(SOURCE "${CMAKE_SOURCE_DIR}/share/windows/icon.rc" APPEND PROPERTY OBJECT_DEPENDS
                 "${CMAKE_SOURCE_DIR}/docs/design/qafl-logo/qafl.ico"
                 "${CMAKE_SOURCE_DIR}/docs/design/qafl-logo/qafl-kdbx.ico")
    target_sources(${PROGNAME} PUBLIC ${WIN32_ResourceFiles})

    # Deploy non-system runtime DLLs (e.g. libZXing.dll + transitive deps like libzint.dll)
    # and keepassxc-proxy.exe next to Qafl.exe so launching Qafl.exe directly from Windows
    # Explorer and connecting browser extensions work without MSYS2/vcpkg on PATH.
    get_filename_component(_compiler_bin_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
    set(_runtime_search_dirs "${_compiler_bin_dir}")
    set(_extra_runtime_libs "")
    set(_extra_runtime_exes "")
    if(KPXC_FEATURE_BROWSER)
        add_dependencies(${PROGNAME} keepassxc-proxy)
        add_custom_command(TARGET ${PROGNAME} POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_if_different
                "$<TARGET_FILE:keepassxc-proxy>"
                "$<TARGET_FILE_DIR:${PROGNAME}>/keepassxc-proxy.exe"
            COMMENT "Copying keepassxc-proxy.exe next to ${PROGNAME}")
        list(APPEND _extra_runtime_exes "$<TARGET_FILE:keepassxc-proxy>")
    endif()
    if(ZXing_FOUND)
        get_target_property(_zxing_type ZXing::ZXing TYPE)
        if(_zxing_type STREQUAL "SHARED_LIBRARY")
            list(APPEND _extra_runtime_libs "$<TARGET_FILE:ZXing::ZXing>")
            list(APPEND _runtime_search_dirs "$<TARGET_FILE_DIR:ZXing::ZXing>")
            install(FILES "$<TARGET_FILE:ZXing::ZXing>" DESTINATION "." COMPONENT Runtime)
        endif()
    endif()
    if(MINGW)
        find_program(_qafl_objdump_exe NAMES objdump HINTS "${_compiler_bin_dir}")
        set(_qafl_dep_tool "objdump")
        set(_qafl_dep_cmd "${_qafl_objdump_exe}")
    else()
        set(_qafl_dep_tool "dumpbin")
        set(_qafl_dep_cmd "")
    endif()
    set(_deploy_deps_script "${CMAKE_CURRENT_BINARY_DIR}/deploy_win_runtime_deps.cmake")
    file(WRITE "${_deploy_deps_script}" [=[
if(POLICY CMP0207)
    cmake_policy(SET CMP0207 NEW)
endif()
set(CMAKE_GET_RUNTIME_DEPENDENCIES_PLATFORM "windows+pe")
set(CMAKE_GET_RUNTIME_DEPENDENCIES_TOOL "${DEP_TOOL}")
if(DEP_CMD)
    set(CMAKE_GET_RUNTIME_DEPENDENCIES_COMMAND "${DEP_CMD}")
endif()
set(_dirs ${SEARCH_DIRS})
list(REMOVE_DUPLICATES _dirs)
set(_libs ${EXTRA_LIBS})
set(_exes "${TARGET_EXE}")
if(EXTRA_EXES)
    list(APPEND _exes ${EXTRA_EXES})
endif()
file(GET_RUNTIME_DEPENDENCIES
    EXECUTABLES ${_exes}
    LIBRARIES ${_libs}
    DIRECTORIES ${_dirs}
    RESOLVED_DEPENDENCIES_VAR _resolved
    UNRESOLVED_DEPENDENCIES_VAR _unresolved
    CONFLICTING_DEPENDENCIES_PREFIX _conf
    PRE_EXCLUDE_REGEXES "^[Aa][Pp][Ii]-[Mm][Ss]-.*" "^[Ee][Xx][Tt]-[Mm][Ss]-.*"
    POST_EXCLUDE_REGEXES ".*[Ww][Ii][Nn][Dd][Oo][Ww][Ss].[Ss][Yy][Ss]([Tt][Ee][Mm]32|[Ww][Oo][Ww]64).*" ".*[Ww][Ii][Nn][Ss][Xx][Ss].*"
)
file(TO_CMAKE_PATH "${TARGET_DIR}" _norm_target)
string(TOLOWER "${_norm_target}" _norm_target_lower)
set(_to_copy ${_resolved} ${_libs})
foreach(_fname IN LISTS _conf_FILENAMES)
    foreach(_cand IN LISTS _conf_${_fname})
        get_filename_component(_cand_dir "${_cand}" DIRECTORY)
        file(TO_CMAKE_PATH "${_cand_dir}" _norm_cand_dir)
        string(TOLOWER "${_norm_cand_dir}" _norm_cand_dir_lower)
        if(NOT _norm_cand_dir_lower STREQUAL _norm_target_lower)
            list(APPEND _to_copy "${_cand}")
            break()
        endif()
    endforeach()
endforeach()
foreach(_dep IN LISTS _to_copy)
    if(NOT EXISTS "${_dep}")
        continue()
    endif()
    get_filename_component(_dep_dir "${_dep}" DIRECTORY)
    file(TO_CMAKE_PATH "${_dep_dir}" _norm_dep_dir)
    string(TOLOWER "${_norm_dep_dir}" _norm_dep_dir_lower)
    if(NOT _norm_dep_dir_lower STREQUAL _norm_target_lower)
        execute_process(COMMAND "${CMAKE_COMMAND}" -E copy_if_different "${_dep}" "${TARGET_DIR}")
    endif()
endforeach()
]=])
    add_custom_command(TARGET ${PROGNAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND}
            "-DTARGET_EXE=$<TARGET_FILE:${PROGNAME}>"
            "-DTARGET_DIR=$<TARGET_FILE_DIR:${PROGNAME}>"
            "-DEXTRA_EXES=${_extra_runtime_exes}"
            "-DEXTRA_LIBS=${_extra_runtime_libs}"
            "-DSEARCH_DIRS=${_runtime_search_dirs}"
            "-DDEP_TOOL=${_qafl_dep_tool}"
            "-DDEP_CMD=${_qafl_dep_cmd}"
            -P "${_deploy_deps_script}"
        COMMENT "Deploying transitive Windows runtime DLLs next to ${PROGNAME}")

elseif(APPLE AND WITH_APP_BUNDLE)
    set(MACOSX_BUNDLE_IDENTIFIER org.keepassxc.keepassxc)
    set(MACOSX_BUNDLE_ICON_NAME keepassxc)
    set(MACOSX_BUNDLE_APPLE_ENTITLEMENTS "${CMAKE_SOURCE_DIR}/share/macosx/keepassxc.entitlements")
    configure_file("${CMAKE_SOURCE_DIR}/share/macosx/Info.plist.in" ${CMAKE_CURRENT_BINARY_DIR}/Info.plist)
    install(FILES "${CMAKE_SOURCE_DIR}/share/macosx/embedded.provisionprofile" DESTINATION ${BUNDLE_INSTALL_DIR})
    set(MACOSX_BUNDLE_RESOURCE_FILES
            "${CMAKE_SOURCE_DIR}/share/macosx/Assets.car"
            "${CMAKE_SOURCE_DIR}/share/macosx/keepassxc.icns"
    )
    set_target_properties(${PROGNAME} PROPERTIES
            MACOSX_BUNDLE ON
            MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_BINARY_DIR}/Info.plist"
            CPACK_BUNDLE_APPLE_ENTITLEMENTS "${MACOSX_BUNDLE_APPLE_ENTITLEMENTS}"
            RESOURCE "${MACOSX_BUNDLE_RESOURCE_FILES}"
    )
    target_sources(${PROGNAME} PUBLIC ${MACOSX_BUNDLE_RESOURCE_FILES})

    if(QT_MAC_USE_COCOA AND EXISTS "${QT_LIBRARY_DIR}/Resources/qt_menu.nib")
        install(DIRECTORY "${QT_LIBRARY_DIR}/Resources/qt_menu.nib"
                DESTINATION "${DATA_INSTALL_DIR}")
    endif()

    # Sign binaries
    if(WITH_XC_CODESIGN_IDENTITY)
        configure_file("${CMAKE_SOURCE_DIR}/cmake/MacOSCodesign.cmake.in" "${CMAKE_BINARY_DIR}/MacOSCodesign.cmake" @ONLY)
        set(CPACK_PRE_BUILD_SCRIPTS "${CMAKE_BINARY_DIR}/MacOSCodesign.cmake")
        if(WITH_XC_NOTARY_KEYCHAIN_PROFILE)
            configure_file("${CMAKE_SOURCE_DIR}/cmake/MacOSCodesign.cmake.in" "${CMAKE_BINARY_DIR}/MacOSCodesign.cmake" @ONLY)
            set(CPACK_POST_BUILD_SCRIPTS "${CMAKE_BINARY_DIR}/MacOSCodesign.cmake")
        else()
            message(INFO "Do not forget to notarize DMG package before distribution!")
        endif()
    endif()

    set(CPACK_GENERATOR "DragNDrop")
    set(CPACK_DMG_FORMAT "UDBZ")
    set(CPACK_DMG_DS_STORE "${CMAKE_SOURCE_DIR}/share/macosx/DS_Store.in")
    set(CPACK_DMG_BACKGROUND_IMAGE "${CMAKE_SOURCE_DIR}/share/macosx/background.tiff")
    set(CPACK_DMG_VOLUME_NAME "${PROGNAME}")
    set(CPACK_SYSTEM_NAME "OSX")
    set(CPACK_STRIP_FILES ON)
    set(CPACK_PACKAGE_FILE_NAME "${PROGNAME}-${KEEPASSXC_VERSION}")
    include(CPack)
endif()

install(TARGETS ${PROGNAME}
        BUNDLE DESTINATION . COMPONENT Runtime
        RUNTIME DESTINATION ${BIN_INSTALL_DIR} COMPONENT Runtime)

# Windows Installer Definition
if(WIN32)
    # Deploy used libraries into build directory for debugging
    add_custom_command(TARGET ${PROGNAME} POST_BUILD
        COMMAND ${DEPLOYQT_EXE}
            --dir $<TARGET_FILE_DIR:${PROGNAME}>
            $<IF:$<CONFIG:Debug>,--debug,--release>
            $<TARGET_FILE:${PROGNAME}>)

    # We have to copy the license file in the configuration phase.
    # CMake checks that CPACK_RESOURCE_FILE_LICENSE actually exists and
    # we have to copy it because WiX needs it to have a .txt extension.
    execute_process(COMMAND ${CMAKE_COMMAND} -E copy
            "${CMAKE_SOURCE_DIR}/LICENSE.GPL-2"
            "${CMAKE_CURRENT_BINARY_DIR}/INSTALLER_LICENSE.txt")

    # Prepare post-install script and set to run prior to building cpack installers
    configure_file("${CMAKE_SOURCE_DIR}/cmake/WindowsCodesign.cmake.in" "${CMAKE_BINARY_DIR}/WindowsCodesign.cmake" @ONLY)
    set(CPACK_PRE_BUILD_SCRIPTS "${CMAKE_BINARY_DIR}/WindowsCodesign.cmake")
    set(CPACK_POST_BUILD_SCRIPTS "${CMAKE_BINARY_DIR}/WindowsCodesign.cmake")

    string(REGEX REPLACE "-.*$" "" KEEPASSXC_VERSION_CLEAN ${KEEPASSXC_VERSION})

    set(CPACK_GENERATOR "ZIP;WIX")
    if(NOT CPACK_PROJECT_CONFIG_FILE)
        set(CPACK_PROJECT_CONFIG_FILE "${CMAKE_SOURCE_DIR}/share/windows/qafl-cpack.cmake")
    endif()
    set(CPACK_COMPONENTS_ALL "")
    set(CPACK_STRIP_FILES OFF)
    set(CPACK_PACKAGE_NAME "Qafl")
    set(CPACK_PACKAGE_DESCRIPTION_SUMMARY "Qafl password manager")
    set(CPACK_PACKAGE_FILE_NAME "Qafl-${KEEPASSXC_VERSION}-${CMAKE_CXX_COMPILER_ARCHITECTURE_ID}")
    set(CPACK_PACKAGE_INSTALL_DIRECTORY "Qafl")
    set(CPACK_PACKAGE_VERSION ${KEEPASSXC_VERSION_CLEAN})
    set(CPACK_PACKAGE_VENDOR "Qafl")
    set(CPACK_RESOURCE_FILE_LICENSE "${CMAKE_CURRENT_BINARY_DIR}/INSTALLER_LICENSE.txt")
    set(CPACK_NSIS_ENABLE_UNINSTALL_BEFORE_INSTALL ON)
    set(CPACK_NSIS_MUI_ICON "${CMAKE_SOURCE_DIR}/docs/design/qafl-logo/qafl.ico")
    set(CPACK_NSIS_MUI_UNIICON "${CPACK_NSIS_MUI_ICON}")
    set(CPACK_NSIS_INSTALLED_ICON_NAME "\\\\${PROGNAME}.exe")
    set(CPACK_NSIS_MUI_WELCOMEFINISHPAGE_BITMAP "${CMAKE_SOURCE_DIR}/share/windows/qafl-nsis-wizard.bmp") # QAFL-HOOK: Qafl NSIS installer artwork
    set(CPACK_NSIS_MUI_UNWELCOMEFINISHPAGE_BITMAP "${CMAKE_SOURCE_DIR}/share/windows/qafl-nsis-wizard.bmp") # QAFL-HOOK: Qafl NSIS uninstaller artwork
    set(CPACK_NSIS_CREATE_ICONS_EXTRA "CreateShortCut '$SMPROGRAMS\\\\$STARTMENU_FOLDER\\\\Qafl.lnk' '$INSTDIR\\\\${PROGNAME}.exe'")
    set(CPACK_NSIS_DELETE_ICONS_EXTRA "Delete '$SMPROGRAMS\\\\$START_MENU\\\\Qafl.lnk'")
    # Close a running Qafl.exe only; never KeePassXC.exe or keepassxc-proxy.exe (side-by-side installs)
    set(CPACK_NSIS_EXTRA_PREINSTALL_COMMANDS "ExecWait 'Taskkill /IM ${PROGNAME}.exe'")
    set(CPACK_NSIS_EXTRA_UNINSTALL_COMMANDS "ExecWait 'Taskkill /IM ${PROGNAME}.exe'")
    set(CPACK_NSIS_URL_INFO_ABOUT "https://github.com/SHR1F/Qafl") # QAFL-HOOK: Qafl NSIS About URL
    set(CPACK_NSIS_DISPLAY_NAME "Qafl")
    set(CPACK_NSIS_PACKAGE_NAME "Qafl v${KEEPASSXC_VERSION}")
    set(CPACK_NSIS_MUI_FINISHPAGE_RUN "../${PROGNAME}.exe")
    set(CPACK_WIX_UPGRADE_GUID 2EB941CF-5D4F-4966-BE87-FD9F62CAC85D)
    set(CPACK_WIX_PRODUCT_ICON "${CMAKE_SOURCE_DIR}/docs/design/qafl-logo/qafl.ico")
    set(CPACK_WIX_UI_BANNER "${CMAKE_SOURCE_DIR}/share/windows/qafl-wix-banner.bmp") # QAFL-HOOK: Qafl WiX banner artwork
    set(CPACK_WIX_UI_DIALOG "${CMAKE_SOURCE_DIR}/share/windows/qafl-wix-dialog.bmp") # QAFL-HOOK: Qafl WiX dialog artwork
    set(CPACK_WIX_UI_REF "KPXC_InstallDir")
    set(CPACK_WIX_TEMPLATE "${CMAKE_SOURCE_DIR}/share/windows/wix-template.xml")
    set(CPACK_WIX_PATCH_FILE "${CMAKE_SOURCE_DIR}/share/windows/wix-patch.xml")
    set(CPACK_WIX_EXTRA_SOURCES
            "${CMAKE_SOURCE_DIR}/share/windows/KPXC_InstallDir.wxs"
            "${CMAKE_SOURCE_DIR}/share/windows/KPXC_InstallDirDlg.wxs"
            "${CMAKE_SOURCE_DIR}/share/windows/KPXC_ExitDlg.wxs")
    set(CPACK_WIX_PROPERTY_ARPURLINFOABOUT "https://github.com/SHR1F/Qafl") # QAFL-HOOK: Qafl WiX About URL
    set(CPACK_WIX_EXTENSIONS "WixUtilExtension.dll")
    string(TOLOWER "${CMAKE_CXX_COMPILER_ARCHITECTURE_ID}" _windows_package_arch)
    if(NOT _windows_package_arch)
        string(TOLOWER "${CMAKE_SYSTEM_PROCESSOR}" _windows_package_arch)
    endif()
    if(_windows_package_arch MATCHES "^(arm64|aarch64)$")
        set(CPACK_WIX_ARCHITECTURE arm64)
    elseif(_windows_package_arch MATCHES "^(amd64|x64|x86_64)$")
        set(CPACK_WIX_ARCHITECTURE x64)
    else()
        message(FATAL_ERROR
                "Unsupported Windows package architecture: "
                "${CMAKE_CXX_COMPILER_ARCHITECTURE_ID} (${CMAKE_SYSTEM_PROCESSOR})")
    endif()
    include(CPack)

    # Cross compile builds need to use a special qtpaths script to find the right binaries to install
    find_program(_QTPATHS_BAT host-qtpaths.bat HINTS "${Qt6_PREFIX}/bin" ENV PATH)
    if(_QTPATHS_BAT)
        message(STATUS "Using qtpaths script: ${_QTPATHS_BAT}")
        set(_QTPATHS "--qtpaths \"${_QTPATHS_BAT}\"")
    endif()

    # Use windeployqt.exe to setup Qt dependencies
    install(CODE "
        if(\"\${CMAKE_INSTALL_CONFIG_NAME}\" STREQUAL \"Debug\")
            set(_wdqt_mode --debug)
        else()
            set(_wdqt_mode --release)
        endif()
        execute_process(
            COMMAND ${DEPLOYQT_EXE} \${_wdqt_mode} ${_QTPATHS} ${PROGNAME}.exe
            WORKING_DIRECTORY \${CMAKE_INSTALL_PREFIX}
            OUTPUT_QUIET
            RESULT_VARIABLE _wdqt_result
        )
        if(NOT \${_wdqt_result} EQUAL 0)
            message(FATAL_ERROR \"windeployqt failed with exit code \${_wdqt_result}\")
        endif()"
        COMPONENT Runtime)

    if(WITH_BUILD_QT)
        install(CODE "
            if(\"\${CMAKE_INSTALL_CONFIG_NAME}\" STREQUAL \"Debug\")
                set(_vcpkg_bin_dir \"${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/debug/bin\")
            else()
                set(_vcpkg_bin_dir \"${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}/bin\")
            endif()
            file(GLOB _installed_executables \"\${CMAKE_INSTALL_PREFIX}/*.exe\")
            foreach(_installed_executable IN LISTS _installed_executables)
                execute_process(
                    COMMAND \"${KPXC_VCPKG_EXECUTABLE}\" z-applocal
                            \"--target-binary=\${_installed_executable}\"
                            \"--installed-bin-dir=\${_vcpkg_bin_dir}\"
                    RESULT_VARIABLE _applocal_result
                )
                if(NOT \${_applocal_result} EQUAL 0)
                    message(FATAL_ERROR
                            \"vcpkg app-local failed for \${_installed_executable} with exit code \${_applocal_result}\")
                endif()
            endforeach()"
            COMPONENT Runtime)
    endif()

    if(NOT VCPKG_INSTALLED_DIR)
        install(CODE "set(gp_tool \"objdump\")" COMPONENT Runtime)

        # Deploy all 3rd party library dependencies first
        install(CODE "include(BundleUtilities)
                      fixup_bundle(\"\${CMAKE_INSTALL_PREFIX}/${PROGNAME}.exe\" \"\" \"\")"
                COMPONENT Runtime)

        # install OpenSSL library
        if(KPXC_FEATURE_NETWORK)
            # Qt loads the OpenSSL that MSYS2 currently ships (4 since late 2026, 3 before); prefer the newest.
            find_file(OPENSSL_DLL
                    NAMES libssl-4-x64.dll libssl-4.dll libssl-3-x64.dll libssl-3.dll
                    HINTS "${OPENSSL_ROOT_DIR}/bin"
                    )
            if (NOT OPENSSL_DLL)
                message(FATAL_ERROR "Cannot find libssl dll, ensure openssl is properly installed.")
            endif()

            find_file(CRYPTO_DLL
                    NAMES libcrypto-4-x64.dll libcrypto-4.dll libcrypto-3-x64.dll libcrypto-3.dll
                    HINTS "${OPENSSL_ROOT_DIR}/bin"
                    )
            if (NOT CRYPTO_DLL)
                message(FATAL_ERROR "Cannot find libcrypto dll, ensure openssl is properly installed.")
            endif()

            install(FILES ${OPENSSL_DLL} ${CRYPTO_DLL} DESTINATION ".")
        endif()
    endif()

    # install CA cert chains
    find_file(SSL_CA_BUNDLE ca-bundle.crt PATHS "${Qt6_PREFIX}/ssl/certs")
    if(SSL_CA_BUNDLE)
        install(FILES ${SSL_CA_BUNDLE} DESTINATION "ssl/certs")
    else()
        file(DOWNLOAD "https://curl.se/ca/cacert.pem" "${CMAKE_BINARY_DIR}/ca-bundle.crt" TLS_VERIFY ON)
        install(FILES "${CMAKE_BINARY_DIR}/ca-bundle.crt" DESTINATION "ssl/certs")
    endif()

endif()

# The install commands in this subdirectory will be executed after all the install commands in the
# current scope are ran. It is required for correct functioning of macdeployqt.
add_subdirectory(post_install)
