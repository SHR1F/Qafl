# Qafl roadmap (approved by the owner 2026-11-30)

**Positioning:** the most beautiful, easiest and smartest password manager that is free, open-source, offline-first, needs no account, and is great in Arabic. Vaults stay KeePassXC-compatible (`.kdbx`, open in KeePassXC, KeePassDX, Strongbox).

## Rules for all new code
- **Core locked, rest free.** `src/crypto`, `src/format`, `src/keys`, the `.kdbx` format and browser-integration security stay KeePassXC's code. Everything above is ours to design and build. New data (item types, favorites…) is stored as normal entry fields/attributes so files stay compatible. A core change is only ever an explicit owner exception.
- **Secrets:** anything that shows, copies, exports or sends a secret gets extra review and its own tests. Secrets are never logged.
- **Offline:** smart features work offline. **No new network calls** without the owner's OK.
- Every batch: all tests green, screenshots in light, dark and Arabic; Codex codes, Claude designs, reviews and commits.

## FROZEN: public 0.1 beta scope (owner approved 2026-12-01)
Only what is listed here ships in 0.1. Everything else in this file waits until after the beta. Changing this list needs the owner's OK.

**Already built (kept, restyled to identity C):** cards list + details (8, 8b), Arabic RTL (9), outline icons (10), rebrand + side-by-side with KeePassXC (11), letter tiles + favorites (12), welcome / unlock / new vault + backups / emergency sheet (17a–c), Safety check (19), safety summary + restyled generator and settings (22a, 22b).

**To build, in this order:**
1. **R7a** identity C colours, Neutrals setting, octagon tiles, selected-row bar.
2. **R1** design tokens. **Font for the beta: system font (Segoe UI).** No bundled font; Plex vs Readex is decided after the beta.
3. **R2 + R10 + I3** new shell, menu redesign, Smart More menu (one unit).
4. **R3** one-letter Arabic tiles, "Safety check" everywhere.
5. **R4** details pane states.
6. **R5** unlock screen.
7. **R8** Fill button + "Locks in 4 min".
8. **Home** (greeting, safety score, recents, favorites) + setting "Open to: Home / All items".
9. **I1** command palette hub (Arabic-normalized matching inside the palette only).
10. **I2** quick-action bar with keys 1–4 (behavior in section 2d).
11. **Batch 18** upstream security sync.
12. **Batch 25, short version:** "How Qafl keeps you safe" page in the app and README.
13. **Release basics:** CI builds, unsigned installer + portable zip with SHA-256 checksums, release notes, KeePassXC credit, README note on the Windows "unknown publisher" warning, feedback channels (below).

**Feedback:** GitHub Issues for bugs (one simple bug template in Arabic + English: what happened, what you expected, steps, Qafl version, Windows version; never paste passwords or vault files) and GitHub Discussions for ideas and questions.

**Release checks (all must pass before the beta goes out):**
- All tests green; `contrast_check.py` ALL PASS.
- Light, dark and Arabic screenshots of every beta screen, approved by the owner.
- A vault saved by Qafl opens in KeePassXC (automated round-trip test).
- **Clipboard clearing and auto-lock behave exactly as upstream** (automated tests: same clear timeout, clear only if the clipboard still holds our value, lock on idle / screen lock / minimize per the same settings).
- **Visible beta notice** in the app (welcome screen and About): "Beta: keep a backup of your vault. Your vault still opens in KeePassXC." In Arabic and English.
- Classic theme unchanged; no new network calls; no new `src/core` changes (see the allowlist review).
- Extra secrets review of I1 and I2.
- Latest upstream security fixes merged.
- A native Arabic reader checks the strings on the beta screens.

**After the beta (not in 0.1):** item types (13), New Item flow (15), sign in with another item (16), guided imports (21), smart features S1–S9, I4–I7, full Appearance page (R6), Arabic numbers (R9), bundled font choice (Plex vs Readex), motion polish (23), full Arabic review (24), extra themes, code signing for v1.0, Linux/macOS builds.

## 0. Finish current follow-ups (now)
| Batch | What |
|---|---|
| 8b | Card fixes: one copy icon (username/password/URL), × close, collapsible "Searches and Tags", plain password row, "Auto-Type". |
| 9 | Arabic auto-mirroring: RTL layout when the UI language is RTL (small, upstreamable). |
| 10 | Legacy icons: outline versions (approved map) + "Classic" switch. |
| 11 | **Rebrand to Qafl + coexistence** (approved logo; own config folder with one-time import from KeePassXC, own installer UpgradeCode, `Qafl.kdbx` ProgId, own single-instance lock). From here on everything says Qafl and runs next to KeePassXC. |

## 1. Premium feel
| Batch | What |
|---|---|
| 12 | **Letter tiles** (rule approved 2026-11-30): shown for entries using the default icon #0 with no custom/website icon; setting "Letter tiles: Default-icon entries / Always / Never"; custom icons always win; groups never. Always 2 letters: one word = first two letters ("GitHub" → "Gi"), two+ words = initials ("Cedar Health" → "CH"); Arabic titles get one letter (changed in R3); empty title keeps the key icon; stable soft color per name (8 colors, contrast-checked); date section headers as an optional sort; favorites (stored as a tag). |
| 13 | **Item types:** Login, Card, Identity, Secure Note, API key, Wi-Fi, SSH key. Type-specific fields and icons, stored as attributes. **Sensitive fields** (card number, CVV, PIN, API secret, Wi-Fi password, …) are **protected, masked attributes**, exactly like passwords. **Recovery codes** as a first-class Login field: each code is a protected attribute with a "used" checkbox, used codes are crossed out, a "6 of 10 left" counter, and a warning when 2 or fewer are left. |
| 14 | **Quick search palette (Ctrl+K, in-app only, no global system hotkey):** fuzzy search across items and actions, copy from the keyboard. |
| 15 | **New Item flow:** pick a type, then a clean form with live strength; replaces the old entry dialog in the Qafl theme. **"Add more" field menu:** text, URL, email, date, phone, one-time password (KeePassXC's existing TOTP setup), security questions, section, attach file (existing attachments). **Security questions:** the question is plain text; the answer is generated randomly (existing generator) and stored as a protected, masked attribute. |
| 16 | **"Sign in with <other item>":** link a login to e.g. the Google item using KeePassXC's existing entry references. The card shows the linked item's title and icon; clicking jumps there. Only the title is shown; the linked item's secrets are never shown or copied through the link. |
| 17 | **Onboarding + unlock/welcome:** create a vault in under a minute with the same safe defaults as upstream (existing guardrail test); **set up and explain automatic backups** (KeePassXC's existing backup option); a calm unlock card and recent vaults. **Printable emergency sheet** (print or PDF, offline): where the vault is, where the backups are, whether a key file is used, and what to do if the PC is lost. **No secrets are ever printed** (a test proves it). |
| 18 | **Fast upstream security sync** (before any public build): weekly merges from KeePassXC and an automatic alert within 6 hours of an upstream security release, so no beta user ever runs a version missing an upstream security fix. |

**→ Public 0.1 beta:** see the frozen scope at the top of this file. The beta also builds the release history that code signing needs.

## 2. Smart (all offline)
| Batch | What |
|---|---|
| 19 | **Safety check page** (built as "Watchtower"; renamed in R3): weak, reused, old and expiring passwords, entries without 2FA, logins with few recovery codes left. Built on KeePassXC's existing health checks; the existing breach check stays opt-in as today. |
| 20 | *(Replaced by S3.)* **2FA hints:** a bundled offline list of sites that support 2FA (source and license checked first); "This site supports 2FA" hint in the card and in Safety check. The list updates only with app releases. |
| 21 | **Guided imports** from 1Password, Bitwarden and Chrome (KeePassXC's importers underneath), plus a cleanup step: duplicates, weak and reused passwords, empty entries. **After import:** warn that the export file contains plaintext passwords and help the user delete it (they confirm; the file goes to the Recycle Bin). |
| 22 | **Account safety summary in the card:** password strength, 2FA saved, recovery codes saved, password age. Plus polished dialogs: generator, settings, reports and entry editor. |

## 2b. Main window redesign (mockups first, then build to match)
Owner asked 2026-12-01 for a redesign that beats every other password manager. Claude designs every screen as a mockup on the design canvas; the owner approves; Codex builds to match. Canvas: "Qafl main window redesign" (pages: Main window, Fonts, Where features live, Details/unlock/Appearance).

| Batch | What | Replaces or merges |
|---|---|---|
| R1 | **Design tokens + Qafl font.** One token set (the `contrast_check.py` colors), one type scale. Bundled font picked by the owner from the mockups: IBM Plex (Sans + Sans Arabic + Mono, ~1.3 MB) or Readex Pro + Plex Mono (~0.55 MB), Noto as fallback for other scripts. OFL 1.1, fonts shipped unmodified (Plex has a Reserved Font Name). Setting "Font: Qafl font / System font". Also fixes the too-bold text in offscreen test screenshots. | Font part of batch 24 |
| R2 | **Main window shell.** Toolbar keeps 4 things: vault switcher, search (Ctrl K), + New item, lock, plus a ⋯ More menu. Sidebar: All items, Favorites, Safety check, Folders, Recycle bin. Card list + details pane. **Every KeePassXC action stays reachable** (feature map on the canvas): More menu, item ⋯ / right-click, folder right-click, Ctrl K, all shortcuts unchanged, Alt shows the classic menu bar. | Batch 8b card fixes, batch 12 favorites UI, batch 14 palette (kept, now the main way in) |
| R3 | **Letter tiles v2 + rename.** Arabic titles get **one** letter (two joined Arabic letters can spell a real word: "شبكة المنزل" → "شم"). Latin keeps 2 letters. "Watchtower" becomes **"Safety check" / "فحص الأمان"** everywhere (code from batch 19, strings, tests). | Batch 12 Arabic rule, batch 19 name |
| R4 | **Details pane states.** Strength shown once (badge on the password row). One-time code follows KeePassXC's existing hide-TOTP setting, like passwords: hidden = no digits and no ring, Show and Copy still work. "Needs attention": the most urgent problem is a banner, the rest are chips. | Batch 22a safety summary (restyled) |
| R5 | **Unlock screen** to match the mockup (light, dark, Arabic). | Batch 17a unlock card |
| R6 | **Settings › Appearance** (curated, not endless): Theme (Light / Dark / Match Windows), Accent (6 tested presets: teal, blue, indigo, violet, berry, graphite + custom with automatic contrast correction), Density (Compact / Balanced / Comfortable), Font + text size, Icons (Outline / Classic), Item list (Cards / Columns), Corners (Sharp / Medium / Round), sidebar sections on/off, live preview. **Rules:** a test checks every combination against `contrast_check.py`; warning colors (weak, breached, expired) never change and no accent preset is red, orange, amber or green. | View › Compact mode (now Density), batch 10 Classic icons switch, Settings group of batch 22b |
| R7 | **Own identity** (owner feedback 2026-12-01: "too close to 1Password"): ق mark in the vault switcher and title bar; more confident teal (#007866 light, 5.4:1 on white; #2CC9A0 dark); teal start bar on the selected row; a subtle khatam (8-point star) pattern on the unlock screen and empty states only. | Accent token (all tokens re-checked in `contrast_check.py`), batch 17a empty states |
| R8 | **Fill + lock countdown.** Primary "Fill" button in the details header = KeePassXC's existing Auto-Type (Ctrl+Shift+V), so + New item becomes a soft button. "Locks in 4 min" next to the lock button, shown only when auto-lock is on, read from KeePassXC's existing lock timer (display only). | |
| R9 | **Arabic numbers.** Setting "Numbers in Arabic: ١٢٣ / 123" (default ١٢٣ when the UI language is Arabic). Counts, dates, timers and units are localized ("18s" → "١٨ ث"). Secrets, one-time codes, shortcuts and URLs always stay Western digits and LTR. | Part of batch 24 |
| R10 | **Menus redesign** (DESIGN.md §19): icon column, muted end-aligned shortcuts, section headers, Delete last in danger colour, inset pill, Windows 11 rounded corners + native shadow, 100 ms fade, info line on item menus, type-to-filter on long menus, RTL + focus-visible ring. | Qafl style + runtime re-ordering from src/gui/styles/qafl/; no .ui edits. Ships with R2. |
| Later | Pure-black dark theme, high-contrast theme. | |

## 2c. Smart features (all offline)
Rules for this whole section: **no network calls**. Site data is bundled with the app and updated only with app releases, by a build script that pins the source commit. Every source's license is checked from its LICENSE file at that commit before first use, and attributions go in an "Acknowledgements" page and `NOTICE`. A data file is never executed.

| Batch | What | Data source and license |
|---|---|---|
| S1 | **Site data pack.** One build script makes `share/qafl/sites/*.json` from pinned sources, plus the attributions page. Nothing user-facing yet. | See the rows below. |
| S2 | **Brand logos.** If an item's website matches a known domain, show the brand logo (monochrome, in the tile) instead of letters. Custom icons still win; KeePassXC's favicon download stays opt-in and unchanged. | Simple Icons: CC0 1.0 for the files. CC0 does **not** license trademarks: we show a logo only to identify the user's own account, never as endorsement, follow the Simple Icons legal disclaimer, and remove any logo on request. |
| S3 | **Smart New Item** (merges into batch 15): typing a service name suggests it; picking it fills website, logo and type, and shows "Supports 2FA" / "Supports passkeys" with a link to set it up. | 2FA Directory (2factorauth/twofactorauth): code is MIT; **the data license must be confirmed** before we bundle it, attribution required. Passkeys Directory (2factorauth/passkeys): CC BY 4.0, attribution required; its `icons/` folder is excluded and not used. Replaces batch 20's 2FA hints. |
| S4 | **Site-aware password generator.** When the item's website has known password rules (length, required or forbidden characters), the generator follows them and says so ("Fits Example Bank's rules"). The user can still change everything. | apple/password-manager-resources `password-rules.json`, MIT (confirm at the pinned commit). |
| S5 | **One-click "Change password"** in the details pane and on every weak / reused / old item in Safety check. Opens the site's change-password page in the user's browser; Qafl itself makes no request. | Apple's `change-password-URLs.json` (MIT), else the W3C standard address `https://<site>/.well-known/change-password`. |
| S6 | **Shared-sign-in sites.** Sites that share one account (e.g. a company's several domains) don't count as "reused password" in Safety check and the safety summary. | Apple's `shared-credentials.json` (MIT). |
| S7 | **Smart paste + secrets in notes.** Paste text like "user: … / password: …", a 2FA setup key, or a list of recovery codes: Qafl puts each part in the right protected field and shows what it did before saving. A local scan finds passwords, keys and codes typed into Notes and suggests moving them to protected fields (one click, undo). **Secrets:** extra review and own tests; nothing is logged; the paste buffer is wiped after use; only the user's click moves anything. | none (local rules) |
| S8 | **Scan a 2FA QR code** from the screen (user drags a box) or from a clipboard image, offline, then the existing TOTP setup. | Needs a QR **decoder** library (KeePassXC only encodes). Candidate: ZXing-C++, Apache-2.0: owner OK needed for a new dependency. Screen pixels are read only after the user starts a scan and are never saved. |
| S9 | **Arabic-normalized search:** أ/إ/آ = ا, ة = ه, ى = ي, diacritics and tatweel ignored. Matches are highlighted in the original text. | none. **Note:** search lives in `src/core/EntrySearcher.cpp` (locked core). Plan: do the matching in a Qafl filter in `src/gui/styles/qafl/` on top of upstream results, with one hook. If that is not enough, it needs an owner exception. |

Order: R batches first (they define the look), then S1 → S2 → S3 (with batch 15) → S5 → S6 → S4 → S9 → S7 → S8.

Batch 15 (New Item flow) and the batch 22b dialogs follow the redesign look once R1–R2 land.

## 2d. Interaction (Qafl's own way of working)
Mockups: "Interaction concepts" page on the design canvas (identity C, light, dark, Arabic).
Rules for every batch here: secrets stay **masked by default** (palette, peek, tray, menus); copying uses the **existing clipboard and its clear timer**, nothing new; everything works **by keyboard** with visible shortcuts; motion respects "animations off"; existing KeePassXC shortcuts are not changed.

| Batch | What | Notes |
|---|---|---|
| **I1 (build 1st)** | **Command palette as the hub (Ctrl K):** items and actions in one list ("lock", "new card", "generate password", "github copy code"), each with its shortcut, Arabic-normalized matching (shares S9's Qafl filter). | Extends batch 14. Item + action phrases run the same actions as the menus. No secret is ever shown in results. |
| **I2 (build 2nd)** | **Quick-action bar** on the selected item: 1 Fill · 2 Copy password · 3 Copy code · 4 Open website. Toast shows the existing clear timer. | Bare keys 1–4 (and number pad) only while the entry list or details has focus, never in a text field (Ctrl+1–9 stays "switch vault tab"). **Type-to-select wins while typing:** a digit within the Windows type-ahead delay after a letter continues the title search ("win10"); titles that start with a digit are found with search or Ctrl K. **Fill (1) safety:** whenever KeePassXC's own Auto-Type confirmation would not be shown ("Always ask before Auto-Type" off, or "skip confirmation from the main window" on), the first press only shows "Press 1 again to fill" and a second press within 2 s fills. Buttons and keys do nothing when the item has no password / code / URL. |
| **I3 (build 3rd)** | **Smart More menu:** grouped panel (Vault, Item, Tools, View, Help, App) with its own search and "Recently used" on top; every KeePassXC menu action reachable, shortcuts shown. | Needed by R2 (the slimmer toolbar). Recent list is stored in qafl.ini, action names only. A test checks every upstream menu action appears in the panel. |
| I4 | **Space Peek:** read-only card over the list; arrows move to the next item while open; Enter opens, Space/Esc closes. | Password and code masked; "Show" follows the existing hide settings. |
| I5 | **Context menu with info:** header line with password age + strength, code seconds left, last used; then actions with shortcuts; "Change password…" (S5). | Uses existing entry data only. |
| I6 | **Icon rail + focus mode:** sidebar collapses to a 56px rail (button, Ctrl Shift \\); focus mode (Ctrl Shift F) shows only search + details. Remembered in qafl.ini. | Ctrl B stays "Copy username". |
| I7 | **Tray mini window:** click the tray padlock → small search-and-copy window. No global system hotkey. Locked vault asks for the password first; closes on focus loss. | Tray code is in upstream MainWindow.cpp: needs one `QAFL-HOOK`, listed in upstream-touchpoints.md. |

Why these three first: the palette makes every feature one keystroke away, the quick bar makes the most common jobs one keypress, and the More menu is required before R2 can slim the toolbar without losing KeePassXC features.

Order with the rest: I1–I3 right after R2 (they share the new shell), then I4 → I5 → I6 → I7 alongside the S batches.

**→ Motion polish pass (batch 23)** once the main screens are built: one pass over all transitions, tested by the owner in daily use. All motion code stays in `src/gui/styles/qafl/` and respects Windows "animations off".

## 3. Trust
| Batch | What |
|---|---|
| 24 | **Perfect Arabic + English:** full string review by a native reader, RTL audit of every screen, Arabic-friendly fonts and numerals. |
| 25 | **"How Qafl keeps you safe" page** in the app and README: offline, no account, KeePassXC crypto, what is and isn't sent anywhere. (Upstream security sync moved to batch 18.) |

## 4. Ship v1.0
Windows installer and portable zip, **code-signed through SignPath Foundation's free OSS signing**. Its requirements: automated CI builds, MFA on the accounts, and a prior public release, which the 0.x beta provides. Also release notes, a website/README with screenshots, and a feedback channel.

## 5. Later
Mobile story: start by documenting the KeePassDX (Android) and Strongbox (iOS) workflows with the same vault. macOS and Linux builds. Browser extension polish (KeePassXC-Browser stays compatible).
