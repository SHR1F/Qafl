# De-KeePassXC audit (2026-12-01)

Audit only: nothing changed yet. Batch 11 already did a lot (marked **done**). The grep found ~2,100 "keepassxc" hits; most are file names, include paths, class names, comments and docs, which users never see. Below is what users can see.

## A) Must change (user-visible)

| # | What | Where | Today | Plan |
|---|---|---|---|---|
| A1 | App / window / taskbar icon | `docs/design/qafl-logo/qafl.ico`, `share/windows/icon.rc` (IDI_ICON1) | **done** (Qafl ق) | Keep; optionally take the 9-size .ico layout from the ChatGPT pack (16→256) |
| A2 | Tray icons | `qafl-tray-*.svg` | Qafl padlock (not the ق) | New ق tray set (board §2): locked = solid tile, unlocked = outline tile; light + dark taskbar; optional colour |
| A3 | About logo + text | `src/gui/AboutDialog.ui` | Qafl artwork wired; text still "KeePassXC is distributed under…", "Special thanks from the KeePassXC team…" | New About tab (board §4); keep the credit and licence (see B) |
| A4 | Welcome / unlock logo | Qafl onboarding (R5) | **done** | — |
| A5 | .kdbx file-type icon | `share/windows/keepassxc-kdbx.ico` (IDI_KDBX, ProgId `Qafl.kdbx`) | **KeePassXC icon** | New document icon with ق (board §1) |
| A6 | Installer images (WiX) | `share/windows/qafl-installer-banner.png`, `qafl-installer-wizard.png` | Placeholder art in the wrong layout for WiX (WiX needs a 493×58 banner + 493×312 dialog, BMP) | New banner + dialog (board §3) |
| A7 | Installer text / links | `src/CMakeLists.txt` `CPACK_WIX_PROPERTY_ARPURLINFOABOUT`, `CPACK_NSIS_URL_INFO_ABOUT` | `https://keepassxc.org` | Qafl GitHub page |
| A8 | Exe version resource | `src/CMakeLists.txt` generate_product_version | **done** (Name "Qafl", company "KeePassXC Team (upstream) and Qafl contributors") | Check FileDescription in the installer test |
| A9 | Help ▸ Donate | `MainWindow::openDonateUrl` → keepassxc.org/donate | KeePassXC | Relabel "Support KeePassXC (upstream)" (keep link) |
| A10 | Help ▸ Report a bug | `openBugReportUrl` → keepassxc issues | **Wrong place** for Qafl bugs | Qafl GitHub Issues (bilingual template, already planned) |
| A11 | Help ▸ Getting started / User guide / Keyboard shortcuts | local `docs/KeePassXC_*.html` | KeePassXC manuals with KeePassXC screenshots | Relabel "KeePassXC user guide (upstream)" for the beta; Qafl docs later |
| A12 | Help ▸ Online help | keepassxc.org/docs | KeePassXC | Relabel "KeePassXC documentation (upstream)" |
| A13 | Update checker | `src/networking/UpdateChecker.cpp` → keepassxreboot/keepassxc releases | Would tell Qafl users "KeePassXC x.y is available" (wrong product) | **Disable for the beta** (hide the menu item + setting in Qafl). Pointing it at Qafl releases is a new network call → needs your OK later |
| A14 | UI strings still saying KeePassXC (English source) | 20 `tr()` strings + 13 `.ui` titles; list below | Mixed | Qafl-owned files: change text. Locked folders (`src/browser`, `src/fdosecrets`) and upstream files: **don't touch the code**; change only the `<translation>` in the .ts catalogs and ship an English catalog that maps them (same trick batch 11 used) |
| A15 | Translations (48 catalogs) | `share/translations/*.ts` | **done** for batch-11 contexts (`rebrand_translations.py --check` clean) | Extend the script's contexts for A14 |
| A16 | Emergency sheet / Open-vault hint | QaflEmergencySheet, QaflOnboarding | Mention KeePassXC on purpose ("open it in KeePassXC, KeePassDX…") | Keep: it's a compatibility promise |

Remaining English strings (A14):
AutoType.cpp ×2 ("KeePassXC requires the Accessibility permission…", macOS only), BrowserService.cpp ×7 dialog titles ("KeePassXC - New key association request", …), BrowserMessageBuilder.cpp, BrowserSettingsWidget.cpp, Application.cpp ("Import settings from KeePassXC?": keep, it's correct), DatabaseOpenWidget.cpp ("KeePassXC database file selected"), UpdateCheckDialog.cpp (goes with A13), EditGroupWidgetKeeShare.cpp, WindowsHello.cpp ×2 ("Failed to init KeePassXC crypto."), cli/Utils.cpp (CLI, see C).
`.ui` titles: AutoTypeSelectDialog ("Auto-Type - KeePassXC"), PickcharsDialog, BrowserAccessControlDialog, BrowserEntrySaveDialog, BrowserPasskeysConfirmationDialog, fdosecrets AccessControlDialog, DatabaseSettingsWidgetBrowser ("KeePassXC-Browser settings": keep, see B).

## B) Must stay

| What | Why |
|---|---|
| GPL notices, `COPYING`, `LICENSE.*`, file headers | Licence |
| "Based on KeePassXC" credit + link in About, README, COPYING; Contributors tab | Credit (owner rule) |
| "KeePassXC-Browser" (extension name), native-messaging host `org.keepassxc.keepassxc_browser`, socket `org.keepassxc.KeePassXC.BrowserServer` | Browser extension compatibility; `src/browser` locked |
| `keepassxc.ini` file and key names, `HKLM\SOFTWARE\Policies\KeePassXC` | Config compatibility (batch 11 decision) |
| .kdbx format, "KeePassXC" generator field / TOTP issuer in `src/core` | Format + locked folder |
| Everything in `src/core`, `src/crypto`, `src/format`, `src/keys`, `src/browser`, `src/fdosecrets`, `src/sshagent` | Locked |
| Mentions that promise compatibility ("opens in KeePassXC", import from KeePassXC) | They are true and useful |
| Code comments linking to keepassxreboot issues | Not user-visible; helps upstream merges |

## C) Later (after the beta)

| What | Note |
|---|---|
| `keepassxc-cli.exe`, `keepassxc-proxy.exe` names | Browser native messaging points at the proxy; renaming needs the browser coexistence plan |
| Linux: desktop file, AppStream metadata, icons (`share/linux`), snap, man pages | Linux build is after the beta |
| macOS `.icns` / `keepassxc.icon` | macOS later |
| `share/branding/*` and `share/icons/application/*` KeePassXC PNG/SVG files | Unused on Windows once A2/A5 land; delete or keep for Linux later |
| Qafl user guide (replace the KeePassXC manuals) | Docs project |
| Update checker → Qafl releases | Needs your OK for the network call |

## Test coverage: upstream TestGui / TestGuiBrowser vs the Qafl theme

TestGui (35 flows) and TestGuiBrowser (4) now run on **Classic**. The business logic they test (save, merge, entries, Auto-Type…) is theme-independent and still fully tested. What changes in the Qafl theme is the **UI on top**. Honest status:

| Upstream flow | Covered in Qafl theme by | Status |
|---|---|---|
| Add / edit / delete entry | TestQaflShell `testHiddenToolbarActionsStillTrigger` (+ New item, Ctrl+E, More ▸ Delete) | covered |
| Copy password (+ clipboard clear timer) | same test | covered |
| Lock / save | same test + R8 lock countdown tests | covered |
| Tabs (several vaults) | `testVaultSwitcherAndTabBar` | covered |
| Every menu action reachable, shortcuts unchanged | `testMoreMenuCoversAllMenubarActions`, `testShortcutParity`, R10 `TestQaflMenus` (no action lost, states unchanged) | covered |
| Create vault (wizard) | TestQaflNewVault | covered |
| Search / search + edit | TestQaflCommandPalette, TestQaflShell sidebar | partial (search box placement yes; edit-from-search no) |
| TOTP setup + display | TestQaflLayout / R4 tests (display) | partial (setup dialog not in Qafl theme) |
| Clone entry, sort groups, entry placeholders, delete during modal dialog | — | **gap** (logic same, UI path untested in Qafl) |
| Drag and drop entry / group / .kdbx files | — | **gap** (new sidebar!) |
| Save as / save backup / backup path, merge, remote sync ×3, open remote, autoreload, database settings | reachability only | **gap** (flows not run in Qafl) |
| Password generator entropy ×3 | — | theme-independent widget; low risk |
| Auto-Type | R8 Fill button test (triggers the same action) | partial |
| Tray restore/hide, shortcut config, settings tab order | — | **gap** |
| Browser: entry settings, additional URLs, groups, access dialog | — | theme-independent dialogs; low risk |

**Proposal to close the gaps:** run the whole upstream TestGui a second time with the Qafl theme ("testgui-qafl", a second CMake target built from the same file). A test-only switch keeps the upstream toolbar visible in that run, so the upstream clicks still work while every other Qafl hook (sidebar, details card, unlock, wizard, menus) is active. Any failure is then either a real Qafl bug or an intended difference that gets a one-line skip with a reason. Zero changes to TestGui.cpp beyond the existing theme line.
