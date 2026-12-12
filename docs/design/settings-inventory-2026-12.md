# Settings inventory (December 2026, round 2)

Every control a person can see in Qafl Settings, in the order it appears. Generated from `TestQaflSettingsAudit` on Linux (offscreen) with `QAFL_SETTINGS_AUDIT_OUT` set; Windows adds the Windows Hello switch and the browser list differs slightly.

**Saved as** is what the test saw change in `keepassxc.ini` (`config:`), `qafl.ini` (`qafl:`) or the local settings file (`local:`) after changing the control. **Reopen** and **Restart** say whether the new value was still there after closing Settings and after reading the files again. A dash means the control is an action button or could not be changed in the test machine (noted).

127 controls in total.

## General

### Startup

| Setting | What it does | Saved as | Reopen | Restart |
|---|---|---|---|---|
| Open to | The first screen you see after unlocking a vault. | qafl:Home/OpenTo | yes | yes |
| Start when you sign in | Open Qafl when you sign in to this computer. | the system startup list (not an ini file) | yes | yes |
| Start minimized | Start in the background instead of opening the window. | config:GUI/MinimizeOnStartup | yes | yes |

### Window and tray

| Setting | What it does | Saved as | Reopen | Restart |
|---|---|---|---|---|
| Show in system tray | Keep a Qafl icon by the clock for quick locking and opening. | config:GUI/MinimizeOnClose, config:GUI/ShowTrayIcon | yes | yes |
| Keep running when closed | Browser autofill and cloud sync keep working. Quit from the tray. | config:GUI/MinimizeOnClose | yes | yes |
| Hide to tray when minimized | Minimizing hides the window to the tray instead of the taskbar. | config:GUI/MinimizeToTray | yes | yes |

### Quick Access

| Setting | What it does | Saved as | Reopen | Restart |
|---|---|---|---|---|
| Search from anywhere | Press the shortcut in any app to search your vault and fill or copy. | config:QuickAccess/Enabled | yes | yes |

### Saving

| Setting | What it does | Saved as | Reopen | Restart |
|---|---|---|---|---|
| Save changes automatically | Write every change to the vault file right away. | config:AutoSaveAfterEveryChange | yes | yes |
| Save before locking | Save unsaved changes before a vault locks or closes. | config:AutoSaveOnExit | yes | yes |
| Reload when the file changes on disk | Reload your vault automatically when it changes on disk from another device. | config:AutoReloadOnChange | yes | yes |

### Recent vaults

| Setting | What it does | Saved as | Reopen | Restart |
|---|---|---|---|---|
| Remember recent vaults | List this many recently opened vaults on the start screen. | config:OpenPreviousDatabasesOnStartup, config:RememberLastDatabases, config:RememberLastKeyFiles | yes | yes |
| Remember recent vaults | List this many recently opened vaults on the start screen. | config:NumberOfRememberedLastDatabases | yes | yes |
| Reopen them at startup | Open the vaults you had open last time when Qafl starts. | config:OpenPreviousDatabasesOnStartup | yes | yes |
| Remember key files and hardware keys | Pre-fill the last key file or hardware key used to unlock each vault. | config:RememberLastKeyFiles | yes | yes |

### Items

| Setting | What it does | Saved as | Reopen | Restart |
|---|---|---|---|---|
| Ask before deleting items | Ask first when you move an item to the recycle bin. | config:Security/NoConfirmMoveEntryToRecycleBin | yes | yes |
| Suggest a strong password for new items | Fill in a new random password when you create a login. | config:AutoGeneratePasswordForNewEntries | yes | yes |
| Suggest usernames and websites while typing | Offer usernames and website addresses you have used before. | config:AutocompleteSuggestions | yes | yes |
| Show items that expire soon | After you unlock, list items that expire within this many days. | config:GUI/ShowExpiredEntriesOnDatabaseUnlock | yes | yes |
| Show items that expire soon | After you unlock, list items that expire within this many days. | config:GUI/ShowExpiredEntriesOnDatabaseUnlockOffsetDays | yes | yes |
| Give new items their folder's icon | A new item starts with the icon of the folder it is created in. | config:UseGroupIconOnEntryCreation | yes | yes |

## Appearance

### Theme

| Setting | What it does | Saved as | Reopen | Restart |
|---|---|---|---|---|
| Light | Use the light appearance. | config:GUI/ApplicationTheme (already selected in the test, so clicking it changed nothing) | yes | yes |
| Dark | Use the dark appearance. | config:GUI/ApplicationTheme | yes | yes |
| System | Follow your system appearance. | config:GUI/ApplicationTheme | yes | yes |
| Theme | Follow your system, or choose light, dark or a high-contrast theme. | config:GUI/ApplicationTheme | yes | yes |
| Accent color | The colour of buttons, links and selected items. | — (already the selected choice in the test) | — | — |
| Accent color | The colour of buttons, links and selected items. | qafl:Appearance/Accent | yes | yes |
| Accent color | The colour of buttons, links and selected items. | qafl:Appearance/Accent | yes | yes |
| Accent color | The colour of buttons, links and selected items. | qafl:Appearance/Accent | yes | yes |
| Surface style | The colour of backgrounds and panels behind your items. | qafl:Appearance/Neutrals | yes | yes |
| Density | How much space rows get. Compact shows more items at once. | qafl:Appearance/Density | yes | yes |
| Density | How much space rows get. Compact shows more items at once. | qafl:Appearance/Density | yes | yes |
| Density | How much space rows get. Compact shows more items at once. | qafl:Appearance/Density | yes | yes |
| Interface zoom | Make everything in Qafl bigger or smaller. | qafl:Appearance/UiZoomPercent | yes | yes |

### Text

| Setting | What it does | Saved as | Reopen | Restart |
|---|---|---|---|---|
| Font family | Use Qafl's bundled font, or your system font. | qafl:Appearance/FontMode | yes | yes |
| Font size | Make all text in Qafl larger or smaller. | local:GUI/FontSizeOffset | yes | yes |
| Colour password characters | Highlight letters, digits and symbols in different colours. | config:GUI/ColorPasswords | yes | yes |
| Monospace notes | Show notes in a fixed-width font. | config:GUI/MonospaceNotes | yes | yes |

### Item list

| Setting | What it does | Saved as | Reopen | Restart |
|---|---|---|---|---|
| List style | Cards with a details panel, or classic columns. | qafl:MainWindow/ListStyle | yes | yes |
| Icon style | Qafl outline icons, or classic coloured icons. | qafl:MainWindow/IconStyle | yes | yes |
| Letter tiles | Show letter tiles for items without a custom icon. | qafl:MainWindow/LetterTiles | yes | yes |
| Show custom folder icons | Use imported folder icons instead of outline folders. | qafl:Appearance/ShowCustomFolderIcons | yes | yes |
| Built-in saved searches | Show built-in saved searches in the sidebar. | qafl:MainWindow/ClassicSidebarSearches | yes | yes |

### Language

| Setting | What it does | Saved as | Reopen | Restart |
|---|---|---|---|---|
| Display language | Restart Qafl to apply a language change. | config:GUI/Language | yes | yes |

### Accessibility

| Setting | What it does | Saved as | Reopen | Restart |
|---|---|---|---|---|
| Reduce motion | Turn off the small fades and slides between screens. | qafl:Accessibility/ReduceMotion | yes | yes |
| Always show focus outlines | Outline the focused control even when you use the mouse. | qafl:Accessibility/AlwaysShowFocusRings | yes | yes |

## Security & privacy

### Unlock

| Setting | What it does | Saved as | Reopen | Restart |
|---|---|---|---|---|
| Unlock policy | Windows Hello is not set up on this PC. Set up a PIN or fingerprint in Windows Settings to use Convenient or Balanced unlock. | — | — | — |
| Unlock policy | Windows Hello is not set up on this PC. Set up a PIN or fingerprint in Windows Settings to use Convenient or Balanced unlock. | — | — | — |
| Unlock policy | Windows Hello is not set up on this PC. Set up a PIN or fingerprint in Windows Settings to use Convenient or Balanced unlock. | — (already the selected choice in the test) | — | — |
| Unlock with Windows Hello | Open a locked vault with your face, fingerprint or PIN. | — | — | — |

### Locking

| Setting | What it does | Saved as | Reopen | Restart |
|---|---|---|---|---|
| Lock after inactivity | Lock your vaults when you have not used your computer for this long. | config:Security/LockDatabaseIdle | yes | yes |
| Lock after inactivity | Lock your vaults when you have not used your computer for this long. | config:Security/LockDatabaseIdleSeconds | yes | yes |
| Lock when the computer locks | Lock your vaults when the screen locks or the computer goes to sleep. | config:Security/LockDatabaseScreenLock | yes | yes |
| Lock when minimized | Lock open vaults whenever you minimize Qafl. | config:Security/LockDatabaseMinimize | yes | yes |

### Clipboard

| Setting | What it does | Saved as | Reopen | Restart |
|---|---|---|---|---|
| Clear clipboard after | Remove a copied password or code from the clipboard after this many seconds. | config:Security/ClearClipboard | yes | yes |
| Clear clipboard after | Remove a copied password or code from the clipboard after this many seconds. | config:Security/ClearClipboardTimeout | yes | yes |

### Showing secrets

| Setting | What it does | Saved as | Reopen | Restart |
|---|---|---|---|---|
| Mask passwords while editing | Keep passwords masked by default while creating or editing an item. | config:Security/PasswordsHidden | yes | yes |
| Hide passwords in item details | Hide passwords in the details card until you reveal them. | config:Security/HidePasswordPreviewPanel | yes | yes |
| Hide one-time codes in item details | Hide one-time verification codes in the details card until you reveal them. | config:Security/HideTotpPreviewPanel | yes | yes |
| Hide notes in item details | Hide item notes in the details card until you choose to view them. | config:Security/Security_HideNotes | yes | yes |

### Site logos

| Setting | What it does | Saved as | Reopen | Restart |
|---|---|---|---|---|
| Fetch site logos | Off by default. When enabled, Qafl can ask the website for a logo after you save an item. Built-in logos work offline. Requests omit vault credentials and the saved URL's path and query. | qafl:MainWindow/FetchSiteLogos | yes | yes |
| Download missing logos | Fetch logos for items in the active vault that have no built-in match. | action | — | — |
| Cached website logos | Fetched logos are stored locally for 30 days, then checked again. | action | — | — |
| Try a website address | Test field that shows which logo Qafl would fetch; nothing is saved. | not saved, by design | — | — |

## Browser & passkeys

### Browser filling

| Setting | What it does | Saved as | Reopen | Restart |
|---|---|---|---|---|
| Fill logins in your browser | Lets the Qafl browser extension find, fill and save your logins. | config:Browser/Enabled | yes | yes |

### Browsers

| Setting | What it does | Saved as | Reopen | Restart |
|---|---|---|---|---|
| Google Chrome | Lets Google Chrome talk to Qafl. | the browser's connection file (not an ini file) | yes | yes |
| Microsoft Edge | Lets Microsoft Edge talk to Qafl. | the browser's connection file (not an ini file) | yes | yes |
| Firefox | Lets Firefox talk to Qafl. | the browser's connection file (not an ini file) | yes | yes |
| Brave | Lets Brave talk to Qafl. | the browser's connection file (not an ini file) | yes | yes |
| Vivaldi | Lets Vivaldi talk to Qafl. | the browser's connection file (not an ini file) | yes | yes |
| Tor Browser | Lets Tor Browser talk to Qafl. | the browser's connection file (not an ini file) | yes | yes |
| Chromium | Lets Chromium talk to Qafl. | the browser's connection file (not an ini file) | yes | yes |

### When a browser asks for a login

| Setting | What it does | Saved as | Reopen | Restart |
|---|---|---|---|---|
| Ask to unlock | Bring up the unlock screen when the vault is locked. | config:Browser/UnlockDatabase | yes | yes |
| Offer only the best matches | Leave out logins whose website matches less closely. | config:Browser/BestMatchOnly | yes | yes |
| Keep http and https apart | A login saved for an https:// address is offered only on https:// pages. | config:Browser/MatchUrlScheme | yes | yes |
| Offer expired logins | Include logins whose expiry date has passed. | config:Browser/AllowExpiredCredentials | yes | yes |
| Search every open vault | Look in all unlocked vaults, not only the one in front. | config:Browser/SearchInAllDatabases | yes | yes |

### Permissions

| Setting | What it does | Saved as | Reopen | Restart |
|---|---|---|---|---|
| Never ask before giving a login | Skip the confirmation when a browser asks for a login. Less safe. | config:Browser/AlwaysAllowAccess | yes | yes |
| Never ask before updating a login | Save a changed password from the browser without asking. Less safe. | config:Browser/AlwaysAllowUpdate | yes | yes |
| Fill sign-in pop-ups without asking | For the browser's own sign-in boxes (HTTP Basic Auth). | config:Browser/HttpAuthPermission | yes | yes |
| Let a browser list all items | A connected browser can read item titles and websites, never passwords. | config:Browser/AllowGetDatabaseEntriesRequest | yes | yes |
| Allow passkeys on localhost | For web developers testing passkeys on their own computer. | config:Browser/Browser_AllowLocalhostWithPasskeys | yes | yes |
| Send fields named KPH: | Also fill custom fields whose names start with KPH:. | config:Browser/SupportKphFields | yes | yes |

### Custom setup

| Setting | What it does | Saved as | Reopen | Restart |
|---|---|---|---|---|
| Repair browser connections at startup | Rewrite the files that link your browsers to Qafl each time it starts. | config:Browser/UpdateBinaryPath | yes | yes |
| Use a custom proxy program | Only if you moved the keepassxc-proxy program somewhere else. | config:Browser/UseCustomProxy | yes | yes |
| Proxy program location | The keepassxc-proxy file your browsers start. | config:Browser/CustomProxyLocation | yes | yes |
| Proxy program location | The keepassxc-proxy file your browsers start. | action | — | — |
| Use a custom browser profile folder | For a browser installed somewhere its usual folder can't be found. | local:Browser/UseCustomBrowser | yes | yes |
| Browser type | The browser family the custom folder belongs to. | local:Browser/CustomBrowserType | yes | yes |
| Profile folder | Where that browser keeps its native messaging files. | local:Browser/CustomBrowserLocation | yes | yes |

## Backups & sync

### Automatic backups

| Setting | What it does | Saved as | Reopen | Restart |
|---|---|---|---|---|
| Back up before every save | Keep a copy of the previous version each time the vault is saved. | config:BackupBeforeSave | yes | yes |
| Backup location | Use {DB_FILENAME} for the vault name. | config:BackupFilePathPattern | yes | yes |
| Choose folder... | — | action | — | — |

### Recent backups

| Setting | What it does | Saved as | Reopen | Restart |
|---|---|---|---|---|
| Non-destructive restore | Opens a copy; your current vault is untouched. | action | — | — |

### Cloud sync and synced folders

| Setting | What it does | Saved as | Reopen | Restart |
|---|---|---|---|---|
| Local only | Your vault stays on this PC. | — (already the selected choice in the test) | — | — |
| Cloud + Local | Recommended. Works offline and syncs automatically. | cloud sync state (outside the ini files) | yes | yes |
| Cloud only | Kept in your cloud; the local cache is wiped on lock. | cloud sync state (outside the ini files) | yes | yes |
| Sync provider | Signs in through your default browser using OAuth 2.0 + PKCE. Tokens are stored encrypted with your OS keychain (Windows DPAPI). | not saved: it picks which provider to set up next | — | — |
| Synced folder (OneDrive, Dropbox, Google Drive) | Only your encrypted vault file is uploaded. | — (already the selected choice in the test) | — | — |
| Use synced folder | Only your encrypted vault file is uploaded. | action | — | — |
| Open an existing cloud vault | Download and open an encrypted .kdbx vault already stored in your cloud provider. | action | — | — |

## Import & export

### Vault data

| Setting | What it does | Saved as | Reopen | Restart |
|---|---|---|---|---|
| Import from another app | From 1Password, Bitwarden, Proton Pass, browsers or KeePass. | action | — | — |
| Encrypted vault copy (.kdbx) | Save a full encrypted .kdbx copy of your open vault. | action | — | — |
| Unencrypted CSV export | CSV files are not encrypted. Delete the file as soon as you finish using it. | action | — | — |

### Application settings

| Setting | What it does | Saved as | Reopen | Restart |
|---|---|---|---|---|
| Import settings | Restore preferences from a saved .ini file. | action | — | — |
| Export settings | Save your application preferences to an .ini file. | action | — | — |
| Reset all settings | Restore defaults. Your vaults are untouched. | action | — | — |

## Advanced

### Clicks and copying

| Setting | What it does | Saved as | Reopen | Restart |
|---|---|---|---|---|
| Copy a field by double-clicking it | In the columns list, double-click a username or password to copy it. | config:Security/EnableCopyOnDoubleClick | yes | yes |
| Double-clicking a website | Choose whether a double-click opens the website or copies its address. | config:URLDoubleClickAction | yes | yes |
| Minimize when opening a website | Get Qafl out of the way when it opens a website in your browser. | config:MinimizeOnOpenUrl | yes | yes |
| Hide Qafl after copying | Step out of the way after you copy a username or password. | config:HideWindowOnCopy | yes | yes |
| Minimize the window | — | — | — | — |
| Move it behind other windows | — | — | — | — |
| Minimize after unlocking | Useful when you unlock only so browser filling can work. | config:MinimizeAfterUnlock | yes | yes |

### Files and startup

| Setting | What it does | Saved as | Reopen | Restart |
|---|---|---|---|---|
| Use the alternative saving method | Try this only if saving fails on a network drive or a synced folder. | config:UseAtomicSaves | yes | yes |
| Saving method | How Qafl writes the file when the alternative method is on. | local:UseDirectWriteSaves | yes | yes |
| Save view changes when locking | Keep things like expanded folders even when no item changed. | config:AutoSaveNonDataChanges | yes | yes |
| Run only one copy of Qafl | Opening Qafl again brings the running window to the front. | config:SingleInstance | yes | yes |

### Menus and toolbar

| Setting | What it does | Saved as | Reopen | Restart |
|---|---|---|---|---|
| Show the menu bar | Show the classic File, Edit and View menus at the top of the window. | config:GUI/HideMenubar | yes | yes |
| Tray icon colour | Pick the icon that is easiest to see on your panel. | config:GUI/TrayIconAppearance | yes | yes |

### Search and icons

| Setting | What it does | Saved as | Reopen | Restart |
|---|---|---|---|---|
| Clear the search after | Empty the search box after it has not been used for a while. | config:Security/ClearSearch | yes | yes |
| Clear the search after | Empty the search box after it has not been used for a while. | config:Security/ClearSearchTimeout | yes | yes |
| Show dots for empty passwords | Hide whether an item has a password in the columns list. | config:Security/PasswordEmptyPlaceholder | yes | yes |
| Ask DuckDuckGo for icons Qafl can't find | Only when you download an icon yourself. It tells DuckDuckGo the website's name. | config:Security/IconDownloadFallback | yes | yes |
| Icon download time limit | Give up on a website's icon after this many seconds. | config:FaviconDownloadTimeout | yes | yes |

### (top of page)

| Setting | What it does | Saved as | Reopen | Restart |
|---|---|---|---|---|
| Vault settings encryption | — | action | — | — |
| Shortcuts, SSH Agent KeeShare | — | action | — | — |
| About Qafl credits | — | action | — | — |
