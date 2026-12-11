# Qafl for Android: design

> Status: **v0.1** (2026-12-11), the first full design. Android comes first; iOS follows the same design once a Mac build machine is available.
> Mockups: [`mobile-mockups.html`](mobile-mockups.html) (open it in a browser) and [`mobile-mockups.png`](mobile-mockups.png).
> Builds on [`DESIGN.md`](../../DESIGN.md): identity C (§18), tokens (§2), motion (§14), speed (§21). Where this file says nothing, `DESIGN.md` applies.

## 1. What the phone app is for

On a desktop, people manage a vault. On a phone, they mostly **find one item and use it within seconds**: fill a login in an app or browser, copy a code, read a Wi-Fi password to a guest. The design follows from that.

1. **Fill first.** Most phone use happens inside other apps, through Android autofill. The autofill flow gets the most design and testing time, not the app's own screens.
2. **Search first.** Inside the app, the search field is on top of Home and is never more than one tap away.
3. **One vault file, everywhere.** The phone opens the same KDBX file as Qafl desktop, KeePassXC, KeePassDX and Strongbox. There is no Qafl server and no Qafl account. Nothing the phone saves may lose data that another app wrote.
4. **Same Qafl, phone-shaped.** The same colours, tiles, lattice, words and item types as the desktop, with phone sizes and Android behaviour (back gesture, sheets, system autofill). It must not look like a desktop app squeezed onto a phone, and it must not look like a generic Material app.
5. **Calm and fast.** Immediate feedback, no decorative motion, nothing that hides or delays a secret.

## 2. Architecture

| Layer | Choice | Why |
|---|---|---|
| Vault format, crypto, merge, search, TOTP, generator | **Rust, `mobile/qafl-core`** (exists: KDBX 4.0/4.1 read and write, byte-compatible, tested against KeePassXC fixtures) | One implementation for Android and iOS. No `unsafe`, secrets zeroized, every length checked. |
| Bindings | **UniFFI**, in a new thin crate `mobile/qafl-ffi` | Generates Kotlin (and later Swift) bindings. The core stays free of FFI code. |
| App | **Kotlin + Jetpack Compose**, Material 3 components restyled with Qafl tokens, in `mobile/android` | Native feel and native system integration (autofill, biometrics, Credential Manager, predictive back). |
| Native libraries | `cargo-ndk` builds for `arm64-v8a` and `x86_64` (emulators). No 32-bit builds. | Every phone sold since 2019 is 64-bit. |

- **Package name:** `app.qafl` (the same domain as the Firefox add-on ID `browser@qafl.app`).
- **Android versions:** minimum **Android 9 (API 28)**, the first with `BiometricPrompt`. Inline autofill suggestions need Android 11, and passkeys need Android 14. On older versions those features are hidden, not broken.
- **The secret boundary.** The decrypted vault lives only in Rust memory. Kotlin receives display data (titles, usernames, URLs, folder names, tile letters) for lists. A password, card number or code is fetched from Rust only for one action (copy, reveal, fill) and the byte array is wiped right after. A revealed secret becomes a JVM `String` only while it is on screen, because Compose text needs one. Locking clears the Rust vault and drops every screen that held a secret.
- **No network code in MVP.** The app reads and writes through Android's file picker (the Storage Access Framework). The Google Drive, Dropbox and OneDrive apps provide those files, so no Qafl network code is needed. Direct cloud APIs come later (§9).

## 3. Look and feel

### 3.1 Colours
The identity C tokens from `DESIGN.md` §18, unchanged: **warm sand** (light) and **night teal** (dark), teal accent `#007866` / `#2CC9A0`, brass only for favorite stars, the coloured letter-tile palette, and the danger/warning colours. They are mapped into a Material 3 `ColorScheme`: `surface` = `bg.surface`, `background` = `bg.window`, `primary` = accent, `secondaryContainer` = `accent.subtle`, and so on. The mapping lives in one file, `QaflTheme.kt`.

- **Theme:** Light / Dark / Match system (default).
- **Accent:** the same six curated accents as desktop §16. No custom accent on phone.
- **No dynamic colour (Material You).** Wallpaper colours would make Qafl look like every other app and could produce a red or amber accent that looks like a warning. That breaks the desktop rule that an accent never looks like a status.
- **Snackbar** (the only new surface): `#2E2A24` with `#F7F4EE` text in light, `#E6EEEC` with `#0D1919` text in dark. Its secondary part ("· clears in 30 s") is the text colour at 75%. Measured: 13.0 / 15.2:1, secondary 8.0 / 7.3:1. The other phone pairs reuse verified desktop pairs: the nav label (7.0 / 7.4:1), the search placeholder on `bg.control` (6.1 / 6.3:1) and the one-time code in accent (5.3:1).
- `docs/design/contrast_check.py` gains these phone pairs and runs in CI as it does for desktop.

### 3.2 Type
- **UI font:** the system font (Roboto, or the phone maker's font). Arabic uses the system Arabic font.
- **Secrets and codes:** the system monospace font, always left-to-right, grouped in blocks of 4 when revealed or shown large (`Xk7q 9Lm2 …`). TOTP codes are shown as `123 456`.
- **Greeting only:** Reem Kufi (Arabic) and IBM Plex Sans SemiBold (English), as on desktop §18. These are the only bundled fonts.
- Sizes follow the user's Android font scale up to 200%. Nothing may clip at 200%: long titles wrap to two lines, then end in an ellipsis.

| Style | Size / line | Weight | Use |
|---|---|---|---|
| Greeting | 28 / 36 sp | SemiBold (display font) | Home greeting, unlock welcome |
| Title | 22 / 28 sp | SemiBold | Screen titles, item title on its page |
| Heading | 16 / 24 sp | SemiBold | Section headings ("Recently used") |
| Body | 16 / 24 sp | Regular | List titles (Medium), field values |
| Label | 14 / 20 sp | Medium | Field labels, buttons |
| Caption | 12 / 16 sp | Regular | Usernames in lists, metadata, timers |
| Secret | 18 / 24 sp | Regular, monospace | Revealed passwords, TOTP codes (TOTP 24 sp) |

### 3.3 Shape and spacing
- **Grid:** 4 dp. Spacing values: 4, 8, 12, 16, 24, 32. Screen side margins: 16 dp (24 dp from 600 dp width).
- **Touch targets:** at least 48 × 48 dp, always, including icon buttons and the eye toggle.
- **Corners:** controls and fields 12 dp, cards 16 dp, bottom sheets 28 dp on the top corners, chips fully round.
- **Letter tiles:** 40 dp in lists, 56 dp on the item page, with the same 24% cut corners as desktop. Site logos are not fetched in MVP: fetching them would be a network call, and a phone keeps no logo cache.
- **Elevation:** none inside a screen. Sheets and dialogs use `bg.elevated` with a scrim.
- **The mashrabiya lattice (L1):** only on the unlock screen, the empty states and onboarding, as on desktop. Never behind lists or secrets.

### 3.4 Motion
The desktop policy (§14) applies: controls react immediately and nothing decorative moves. Allowed motion:
- Android's own screen and sheet transitions, including the **predictive back** preview.
- The unlock error shake (200 ms).
- The TOTP countdown ring, which moves continuously because it carries information.

All of it stops when Android's "Remove animations" is on.

### 3.5 Right-to-left
Every screen mirrors in Arabic: the back arrow, the list leading edge, the tile, swipe directions, the progress ring's direction. Secrets, codes, URLs, emails and card numbers stay left-to-right inside the mirrored layout. Every mockup screen gets an Arabic screenshot test (§10).

## 4. Navigation

```
Unlock ──► Home ─┬─ Search (top of Home) ──► Item ──► Edit
                 ├─ Items (by type, folder, tag) ──► Item
                 └─ Safety ──► issue list ──► Item
Vault switcher (top bar, ق crest) ──► vaults · Settings · Lock
```

- **Bottom bar with three tabs: Home, Items, Safety.** Settings is not a tab. It sits in the vault switcher sheet, because people rarely open it.
- **The top bar** shows the ق crest and the vault name, which opens the vault switcher, and a **lock button**. The lock is always visible on every vault screen.
- **New item** is a floating `+` button on Home and Items. It opens the type picker sheet.
- **Back** always goes one layer out, and the back gesture always works. From Home, back leaves the app without locking it; the auto-lock timer locks it.
- **Tablets and foldables (600 dp and wider):** the list and the item page sit side by side (Compose adaptive list-detail), and the bottom bar becomes a navigation rail.

## 5. Screens

### 5.1 Unlock
- The lattice fades in behind the top third, with the ق crest and "Welcome back" (Arabic: "أهلًا بعودتك" in Reem Kufi).
- The vault name with its location ("Personal · Google Drive").
- **Biometric unlock opens on its own** when it is set up: the system prompt appears as soon as the screen shows. Cancelling it leaves the password field.
- The master password field (monospace, eye toggle) and a full-width **Unlock** button. A key file row appears only if this vault uses one.
- While the key is being derived the button shows "Unlocking…" with a thin progress bar. This is the user's KDF setting and the only wait in the app.
- A wrong password shakes the card and shows "That password doesn't open this vault." Nothing more specific is shown.
- Below the card: "Open another vault".

### 5.2 Home
In order:
1. **Search field**, 56 dp, placeholder "Search Personal". Setting: **Open the keyboard on Home** (default off, because it covers half the screen).
2. **Greeting** with the time of day ("Good evening, Sara"). The name is asked once, as on desktop, and stored in the app's settings, never in the vault.
3. **Safety strip:** one line with the score and the first issue ("2 reused passwords"). Tapping it opens Safety. It is hidden when there is nothing to fix.
4. **Recently used** (up to 5) and **Favorites**, as lists.
- **Search** filters as you type with the same matching as desktop: titles, usernames, URLs, tags and notes; case- and accent-insensitive; Arabic normalised (alef forms, taa marbuta, tashkeel). Results replace the Home sections while the field has text. A secret field is never searched.

### 5.3 Item list rows
- 72 dp: the tile, the title (Body Medium), and the username or the type's main field (Caption, `text.secondary`). There's a trailing star for favorites.
- **Tap** opens the item. **Long-press** opens a quick sheet: Copy username, Copy password, Copy code, Open website, Favorite.
- **Swipe** toward the trailing edge copies the password, with a snackbar "Password copied". It is off by default, because a copy by swipe is easy to trigger by accident. Setting: *Swipe to copy password*.

### 5.4 Item page
- **Header:** the tile (56 dp), the title, the website domain and the folder chip. Actions in the top bar are **Edit**, the **star** and **⋯**.
- **Fields are rows. Tapping a row copies it**, with the snackbar "Username copied". A secret is marked sensitive on the clipboard (§7) and its snackbar adds "· clears in 30 s".
- **Password row:** dots, the eye toggle, and a strength word ("Strong"). **Long-press opens Large type**: the full-screen password in monospace, grouped in 4s, with a character index under each group, for typing it into a TV or another device.
- **One-time code row:** the code in Secret style 24 sp, a countdown ring, and seconds left. Tapping it copies the current code. In the last 5 seconds the ring turns warning-coloured and a copy takes the next code.
- **Passkey row** (when the item has one): "Passkey for github.com", not copyable.
- **Type fields** (card, Wi-Fi, identity and so on) use the desktop names, labels and protected flags. Wi-Fi items get **Show QR code** for guests (the standard `WIFI:` format), built on the phone with no network.
- **Notes**, then **attachments**, which open through Android's share sheet after a warning that the file leaves Qafl. Then created and modified dates.
- **⋯ menu:** Copy ▸, Duplicate, Move to folder, Password history, Delete (last, in danger red). There is no "Share": a secret never goes to the share sheet.

### 5.5 Edit and new item
- **New item** opens the type picker sheet: Login, Secure note, Card, Identity, API key, Wi-Fi, plus "More types" (Bank account, Passport, Server, Software licence). These are the same types and order as desktop.
- The editor is one scrolling page with the same fields as the item page. A Save button sits in the top bar, and Cancel is the back gesture, which asks first if anything changed.
- **Password field:** Generate opens the generator sheet with Length slider, Characters (A-Z / a-z / 0-9 / symbols), and Passphrase; "Use password" fills the field.
- **Login website:** the app link. When the item was created from autofill, its `androidapp://` link is added automatically (§6.3).
- Saving writes through the save pipeline in §8 and shows "Saved" or a plain error. An edit is never dropped silently.

### 5.6 Items
- Segmented control at the top: **Types · Folders · Tags**.
- *Types* lists each item type with a count. *Folders* shows the vault's group tree one level at a time, with breadcrumbs. *Tags* lists tag chips.
- Recycle bin is the last row in Folders. Restore and Delete forever are its actions.

### 5.7 Safety
The desktop Safety check, phone-sized: score ring, then the same sections as desktop (Weak, Reused, Expired, no verification code saved, recovery codes running out). Each section shows a count and opens a list of items. **Breach checks are not on the phone in MVP**: they need the network. The desktop result is not stored in the vault, so the phone shows "Breach check: run it in Qafl desktop".

### 5.8 Vault switcher sheet
The list of opened vaults with their location and a check mark on the current one. Below are **Open a vault**, **Create a vault**, **Settings** and **Lock all**.

### 5.9 Settings
Short, in this order:
- **Unlock:** biometric on/off, "Ask for the master password every 14 days" (7 / 14 / 30), auto-lock (when the phone locks: on; after leaving Qafl: 1 / **2** / 5 / 15 minutes).
- **Autofill:** turn on Qafl autofill (opens the system setting), inline suggestions, autofill in browsers.
- **Clipboard:** clear after 30 s (10 / 30 / 60 / 90 s).
- **Appearance:** theme, accent, Home opens to Home / Items.
- **Security:** allow screenshots (off), swipe to copy (off).
- **About:** version, licences, verify release.

### 5.10 First run
Three choices on a lattice background:
- **Open my vault**, which opens the Android file picker.
- **Create a new vault.**
- **How do I get my vault onto this phone?** This explains putting the vault in Google Drive, Dropbox or OneDrive from Qafl desktop, then choosing it here.

Creating a vault asks for a name, a place and a master password with a strength meter, like desktop §15. It uses Argon2id with a 64 MiB memory cost, iterations measured on the phone for about one second, and ChaCha20. KeePassXC opens that without change.

## 6. Autofill (the most important flow)

### 6.1 Service
Qafl registers an Android `AutofillService`. During setup, a card explains it and has a button that opens the system "Autofill service" setting.

### 6.2 What the user sees
- **Unlocked, with a match:** the keyboard's inline suggestions (Android 11+) show a chip with the tile and title ("GitHub · sara@…"). On older Android, a dropdown under the field shows the same. Tapping it fills username and password, and the code too when the form has a code field.
- **Locked:** one suggestion, "Unlock Qafl to fill". It opens the biometric prompt (or a compact password sheet) **over the other app**, then fills. The user never has to leave the app they were in.
- **No match:** "Search Qafl" opens a compact search sheet over the app. After the user picks an item, Qafl asks once, **"Use this login for Acme Bank app from now on?"**, which adds the link (§6.3).
- **After a login form is submitted** with a new or changed password, Android's own Save prompt offers "Save to Qafl". It opens a sheet showing the item that will be created or updated, prefilled from the form.

### 6.3 Matching apps and websites (anti-phishing)
- **Browsers:** Android gives the web domain. It is matched with the same rules as the browser extension: exact host first, then the registrable domain (eTLD+1) from the public suffix list. Only browsers on a known-browser allowlist are trusted to report the domain; other apps that report one are ignored.
- **Apps:** an app is matched when its package is linked to the item by an `androidapp://<package>` URL. That goes in the main URL field or in a `KP2A_URL` additional URL field, the convention KeePassXC, KeePassDX and Keepass2Android already read.
- **Automatic suggestion for an unlinked app happens only when its Digital Asset Links verify** that the app belongs to the item's website. Otherwise the user must pick the item by search, and confirm the link once. An app named "Bank" can never collect a bank login just by its name.
- Hidden or 1-pixel fields are not filled.

### 6.4 Speed
When the vault is unlocked, the autofill response must be ready in **under 100 ms**. Matching uses an index of the vault's domains and app links, built at unlock in Rust.

## 7. Security behaviour

| Topic | Behaviour |
|---|---|
| Screenshots and the recent-apps preview | Blocked on every vault screen (`FLAG_SECURE`). The setting can allow them; it is off by default. |
| Clipboard | Every secret is marked sensitive (`EXTRA_IS_SENSITIVE`), so Android 13+ hides it in the clipboard preview. Cleared after the chosen time if it still holds Qafl's copy. If Android stopped the app before then, Android's own clipboard expiry is the fallback. |
| Biometric unlock | A Keystore AES-256-GCM key that needs a **strong** (Class 3) biometric for every use, held in StrongBox where the phone has one. It is invalidated when a new fingerprint or face is enrolled. It wraps the vault's composite key (before key derivation), so the key file and KDF still apply. Turning biometrics off deletes the wrapped key. |
| Master password every N days | 14 by default (7, 14 or 30), so the user keeps remembering it. |
| Auto-lock | When the phone locks, and after 2 minutes outside Qafl (setting). Locking wipes the Rust vault and closes every screen that showed a secret. |
| Memory | Secrets cross into Kotlin as byte arrays that are wiped after use. A revealed secret is a string only while it is visible. |
| Backups | The app sets `allowBackup=false` and excludes its files from device-to-device transfer. The vault file is wherever the user keeps it; the offline copy (§8) is not backed up. |
| Logs | No vault data in logs, crash reports or analytics. The app has **no analytics and no crash reporter**. |
| Heavy KDF | Before deriving, the app compares the vault's Argon2 memory cost with what Android allows. If the vault needs more (for example 1 GiB from a desktop), it explains why and how to lower it in Qafl desktop, instead of crashing. |

## 8. Saving and sync (never lose an edit)

The phone writes the same file that a desktop may change at the same time. Every save runs this pipeline:

1. Rust serializes the vault. The bytes go to an **offline copy** in app-private storage first, with an atomic write.
2. Qafl **reads the file at its location again** and compares it with the fingerprint (SHA-256) it recorded when it last read or wrote it.
3. **Unchanged:** the new bytes are written, then read back and checked (this matters because some cloud document providers fail silently). The fingerprint is updated.
4. **Changed elsewhere:** the other version is opened with the same key, merged with KeePassXC's merge rules (newer change wins per item, both histories kept, deletions honoured), and the merged vault is written and checked.
5. **The location can't be reached** (offline, provider error): the edit stays in the offline copy, a banner says "Saved on this phone. Qafl will sync it when it can reach Google Drive", and steps 2–4 run on the next unlock or when the connection returns.

- **Opening** prefers the current file and falls back to the offline copy, with the banner "Showing the copy saved on this phone".
- The **merge** in Rust must match KeePassXC's `Merger` result on a shared test corpus (§10) before editing ships.

## 9. Delivery

| Milestone | Contents | Done when |
|---|---|---|
| **M1 · Core and skeleton** | `qafl-core`: merge, search with Arabic normalisation, TOTP (RFC 6238 and Steam), the password generator, the domain/app index, the Argon2 memory check. `qafl-ffi` with UniFFI. `mobile/android` Gradle project, theme, CI (Rust tests, Kotlin unit tests, a debug APK build). | CI green. An instrumented test opens a KeePassXC fixture through the bindings. |
| **M2 · Read and copy** | First run, open from file picker, unlock (password, key file, biometric), Home, search, Items, item page, copy, TOTP, Large type, Wi-Fi QR, auto-lock, settings, light/dark/Arabic. | All screens match the mockups. Screenshot tests pass in light, dark and Arabic. Speed budgets (§10) are met. |
| **M3 · Autofill** | The autofill service, inline suggestions, locked flow, search-to-fill, app linking with Digital Asset Links, the save prompt. | The fill test matrix passes: the top 20 apps from a fixed list, Chrome, Firefox and Samsung Internet, on Android 9, 11, 14 and the newest. |
| **M4 · Edit and sync** | Edit, new item, all item types, the generator, the save pipeline with merge, the offline copy. | Merge corpus equals KeePassXC. A conflict test (desktop and phone edit the same vault) loses nothing. |
| **M5 · Release 1.0** | Safety, a passkey provider (Android 14+, KeePassXC's `KPEX_PASSKEY_*` format, so passkeys work on desktop too), polish, store listing. | Signed release on GitHub (with the Ed25519 `SHA256SUMS`) and Google Play internal testing. |
| Later | Direct Google Drive, Dropbox, OneDrive and WebDAV APIs with revision-based conflict detection (as on desktop); breach checks; F-Droid; iOS. | |

The owner must create the Android **app signing key** (an upload keystore) before M5, in the same way as the desktop release key. Its private part never enters the repository or any log.

## 10. Quality gates

- **Speed budgets** (mid-range phone, Pixel 6a class; Macrobenchmark tests in CI on an emulator with a 2× allowance, like desktop):

  | Moment | Budget |
  |---|---|
  | Cold start to the unlock screen | under 500 ms |
  | Unlock, after key derivation, to a drawn Home (10,000 items) | under 100 ms |
  | One search keystroke (10,000 items) | p95 under 16 ms, one frame |
  | Autofill response, unlocked | under 100 ms |
  | Scrolling | no frame over 16 ms |
- **Screenshot tests** (Compose Preview screenshot testing) for every screen in light, dark and Arabic, at font scale 1.0 and 2.0.
- **Accessibility:** TalkBack labels on everything. A hidden password reads as "Password, hidden. Double-tap to copy". Contrast is checked by the script. Every target is at least 48 dp.
- **Compatibility:** every vault the phone saves opens in Qafl desktop and KeePassXC with nothing lost (CI round-trip using the desktop test fixtures).
- **Security tests:** `FLAG_SECURE` on every vault screen, sensitive clipboard flag, lock wipes state, biometric key invalidation, autofill never fills an unverified app automatically, the save pipeline never overwrites a changed file.

## 11. Decisions made here (owner can overrule)

1. Android first, minimum Android 9. iOS later with the same design.
2. Three tabs (Home, Items, Safety); Settings lives in the vault switcher.
3. No dynamic colour; the identity C palette only.
4. No site-logo fetching, breach checks or direct cloud APIs in 1.0, so 1.0 makes **no network calls at all**.
5. Swipe-to-copy and screenshots are off by default.
6. Biometric unlock asks for the master password every 14 days by default.
