# Qafl for Android: design

> Status: **v0.2** (2026-12-11). v0.2 rebuilds the screens on the direction of the Qafl 2.0 design canvas (bigger hierarchy, grouped cards, a Codes tab, an autofill sheet) in identity C colours. Android comes first; iOS follows the same design once a Mac build machine is available.
> Mockups: [`mobile-mockups.html`](mobile-mockups.html) (open it in a browser) and [`mobile-mockups.png`](mobile-mockups.png).
> Builds on [`DESIGN.md`](../../DESIGN.md): identity C (§18), tokens (§2), motion (§14), speed (§21). Where this file says nothing, `DESIGN.md` applies.

## 1. What the phone app is for

On a desktop, people manage a vault. On a phone, they mostly **find one item and use it within seconds**: fill a login in an app or browser, copy a code, read a Wi-Fi password to a guest. The design follows from that.

1. **Fill first.** Most phone use happens inside other apps, through Android autofill. The autofill flow gets the most design and testing time, not the app's own screens.
2. **Search first.** Inside the app, the search field is on top of the Vault tab and is never more than one tap away.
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

The phone takes the identity C colours from the desktop and gives them more room: large titles, generous spacing, grouped cards, and the two or three actions people need on each screen as real buttons. The aim is the quality of the best phone apps, made recognisably Qafl by its door: the deep green unlock screen, the big ق with its bolt, the bolt-shaped main button and the cut-corner tiles (`DESIGN.md` §18).

### 3.1 Colours
The identity C tokens from `DESIGN.md` §18, unchanged: **warm sand** (light) and **night teal** (dark), teal accent `#007866` / `#2CC9A0`, brass only for favorite stars, and the danger/warning colours. They are mapped into a Material 3 `ColorScheme` in one file, `QaflTheme.kt`.

| Role | Light | Dark | Used for |
|---|---|---|---|
| Screen | `#F7F4EE` | `#0D1919` | Background |
| Card | `#FFFDF9` | `#122121` | The rows of a group, chips, the quick actions |
| Sheet, bottom bar | `#F7F4EE` | `#0D1919` | The screen's own colour, so groups read the same everywhere |
| Field | `#EFE9DF` | `#1E3333` | Search and quiet buttons |
| Door | `#0A4A40` | `#0B3D35` | Unlock and the top of the first screen; words on it `#FFFFFF`, quieter `#D5F2E7` |
| Bolt / pins | `#5FE0BD` / `#7CF0D0` | same | The mark on the door, and the one bright button on it |
| Hairline | `#E8E1D5` | `#223737` | Edges of sheets, menus and fields only. Groups have no border and no divider |
| Input border | `#857B6C` | `#6F837F` | Text fields you type into (4.1:1, ≥ 3:1 required) |
| Text / secondary | `#1F1B16` / `#5E574D` | `#E6EEEC` / `#9DB1AD` | |
| Accent / on accent | `#007866` / `#FFFFFF` | `#2CC9A0` / `#04261C` | Primary button, Fill, + button, active tab text |
| Tint / tint text | `#DDF1E9` / `#0A5C4E` | `#16382F` / `#A7F0D6` | Active tab pill, best match, reassurance notes, row copy icons |
| Attention / its text | `#FBEFD3` / `#7A4B00` | `#33290F` / `#F2C14E` | "Needs attention" card, a code about to change |
| Toast / its text | `#1F1B16` / `#F7F4EE` | `#E6EEEC` / `#0D1919` | "Code copied" (inverted, so it stands out on any screen) |
| Selected chip | text colour fill, screen-colour label | same | The active filter chip |

- **Theme:** Light / Dark / Match system (default). **Accent:** the six curated desktop accents (§16). No custom accent and **no dynamic colour (Material You)**: wallpaper colours would make Qafl look like every other app, and could produce a red or amber accent that looks like a warning.
- **Measured** (the formula of `contrast_check.py`): every text pair is at least 5.15:1 (attention text on its card, light); white letters on tiles 8.0–9.5:1; the toast 15.6 / 15.2:1, its secondary part 8.6 / 6.6:1; ink on accent 5.4 / 7.7:1; the input border 4.1 / 4.1:1 on its card. `contrast_check.py` gains these pairs and runs in CI.

### 3.2 Type
- **Qafl's own font set**, the same as the desktop (`DESIGN.md` §3): Qafl UI and Qafl Arabic for the interface, Qafl Display for titles, Qafl Code for passwords and codes. They are bundled in the app (OFL 1.1), so Qafl looks the same on every phone instead of taking the phone maker's font.
- Secrets and codes: always left-to-right; codes shown as `482 913`; revealed passwords grouped in blocks of 4.
- Sizes follow the user's Android font scale up to 200%. Nothing may clip at 200%: long titles wrap to two lines, then end in an ellipsis.

| Style | Size / line | Weight | Use |
|---|---|---|---|
| Large title | 30 / 40 sp, no tracking | Display SemiBold | Tab titles |
| Hero | 26 / 36 sp, no tracking | Display SemiBold | First screen, Codes, Safety |
| Item title | 23 / 32 sp | Display SemiBold | The item's name |
| Screen title | 20 / 28 sp | Display SemiBold | Vault name in the top bar and on the door |
| Body | 16 / 24 sp | Medium for titles, Regular for values | List rows, fields |
| Label | 13 / 18 sp | SemiBold | Section labels ("Recently used"), field labels (Regular) |
| Caption | 13 / 18 sp | Regular | Usernames in lists, metadata |
| Code | 24–26 sp | Qafl Code Medium | One-time codes |
| Secret | 18 sp, +2.5 tracking | Regular | Hidden password dots |

### 3.3 Shape and spacing
- **Grid:** 4 dp. Spacing: 4, 8, 12, 16, 20, 24, 32. Screen margins 20 dp (24 dp from 600 dp width).
- **Touch targets:** at least 44 × 44 dp drawn, 48 × 48 dp touch area, always.
- **Corners:** group 22 outside and 7 between its rows, sheets 30 (top corners), fields and quiet buttons 16, icon buttons 14.
- **Groups:** rows of one group are cut apart by a 3 dp gap, with no border and no divider. In code: `GroupCard`, or `groupedRow` for a long lazy list. A row hidden by a condition leaves no gap.
- **The main button is a bolt:** 12 dp corners at the start and a full round end, so it mirrors in Arabic. One filled button per screen. In code: `boltShape()`, and `QaflButton` uses it when `primary`.
- **Letter tiles:** an octagon (corners cut at 24 %) in the same soft colours as the desktop: a pale tile with a deep letter in light, a deep tile with a pale letter in dark. The same item has the same hue on every device. In code: `TileShape`.
- **Elevation:** no shadows on groups. Only the + button and the toast have a soft shadow, and sheets sit on a scrim.
- **The crest (the logo):** the real Qafl logo, drawn from the only master, `docs/design/qafl-logo/qafl-app.svg`: the hand-drawn ق on the brand green tile (`#0B7F63`, corner 58 of 256), with two mint pins for its dots. It is artwork, never the letter typed in a font, and it keeps the brand green whatever accent is chosen. 36 dp in the top bar and 42 dp on the sheets; at 24 dp and below the small version (`qafl-app-small.svg`) is used, as in the inline autofill chips. The launcher icon (round and themed) is the same tile and mark. In code: `Crest()` and `R.drawable.qafl_logo`; `LogoGuardTest` fails if the letter is typed as a logo again.
- **The mark on the door:** the ق without its tile, 64 to 200 dp by the room there is: pins free = open, the bolt over one pin = working, the bolt over both = locked. In code: `DoorMark(Bolt.…)`; `LogoGuardTest` compares its numbers with the artwork.
- **The mashrabiya lattice (L1, the turned-wood grid):** on the door at 5 % and behind empty states, faded out downwards. Never behind lists or secrets, and never a star motif (§18).

### 3.4 Motion
The shared rules (`DESIGN.md` §14) apply as they stand: pins, bolt and door, the same times, and controls that react immediately. On the phone the door opens on the unlock screen and folds into the logo beside the vault's name. Also allowed: Android's own screen and sheet transitions (including **predictive back**), the toast fading in and out (120 ms), and the code countdown rings, which move because they carry information. All of it stops when Android's "Remove animations" is on.

### 3.5 Right-to-left
Every screen mirrors in Arabic: the back arrow, chevrons, tiles at the start edge, chip order, the tab order, the + button's side. Emails, usernames, network names, codes, URLs and card numbers stay left-to-right inside the mirrored layout. Every screen gets an Arabic screenshot test (§10).

## 4. Navigation

```
Unlock ──► Vault ─┬─ search page ──► Item ──► Edit
                  ├─ Safety note ──► Safety
                  └─ + ──► type picker ──► new item
Codes   (every one-time code)            Safety (what is open, and closing it)
Settings                                 Vault switcher (tap the vault name)
```

- **Bottom bar with four tabs: Vault, Codes, Safety, Settings.** The active tab has a tint pill behind its icon and its name in the text colour.
- **Codes is a tab of its own** because on a phone, copying a 2FA code is as common as filling a password. It lets Qafl replace a separate authenticator app.
- **The header** of the Vault tab holds the logo, which locks, and the vault's name (tap: the vaults sheet, which can lock too).
- **The tabs keep their place:** coming back from an item, a page or search shows the list where it was, until the vault locks. The Safety tab carries an amber count of the items that need a new password.
- **New item:** the + button on Vault opens the type picker sheet.
- **Back** always goes one layer out, and the back gesture always works. Leaving the app does not lock it; the auto-lock timer does.
- **Tablets and foldables (600 dp and wider):** list and item side by side (Compose adaptive list-detail); the bottom bar becomes a navigation rail.

## 5. Screens

### 5.1 Unlock
- The whole screen is **the door**: deep green in both themes, the lattice at 5 %.
- **Top:** the vault's name (tap: another vault) and its state, "Updated 2 min ago · Google Drive".
- **Middle:** the big ق, its bolt closed. It shrinks to give the keyboard room and never leaves.
- **Bottom:** one cream **master password field** shaped like the bolt, with a round arrow button inside its end (Enter works too). The keyboard opens at once. Under it one line that never changes height: what to know, "Opening…", or the error. Then **Fingerprint** and **Key file**.
- The system fingerprint prompt also opens on its own when the screen appears.
- While the key is worked out the bolt is half drawn and breathes, the arrow becomes a spinner and the field is disabled. This is the user's KDF setting and the only wait in the app.
- A wrong password shakes the field and shows "That password doesn't open this vault."

### 5.2 Vault (the main tab)
From the top:
1. **Header:** the logo, which is the **lock button** (DESIGN.md §23), the vault's name with a chevron (the vaults sheet), and **Show and sort**. What Qafl has to say (copied, saved, merged, deleted) slides out of the logo; saving makes its two pins hop. An error or a long sentence, and every message at 150% text or more, stays in the pill at the bottom.
2. **Notes**, only when there is something: the copy on this phone is shown, changes wait here, or one Safety finding (expired first, then shared passwords, then weak ones; the rest waits in Safety). A new password that waits for an answer comes before it.
3. **Favorites** and **Recently used** (four, without the favorites that stand above). A tap on the title folds a block. *Sections on top* in the Show sheet hides, shows and orders them.
4. **Everything**, in one block by name, or by month for the two date orders.
5. **At the bottom, under the thumb:** search ("Search 214 items") and the **+** button, the one filled green of the screen.
- **A row** is tile, title, the type's main field, and a quiet **copy button** for the password (or the type's main secret). A tap opens the item, a long press the quick sheet: copy password, username, code, open site, favorite.
- **Show and sort** is one sheet: what the list holds (everything, favorites, each kind the vault has, passkeys, one folder), its order and the sections on top. While something is left out, the button has a tint and the list starts with "Cards · 6" and the way back to everything.
- **Search is a page of its own:** the field and the keyboard at once, the last used items before the first letter, then the results. It matches titles, usernames, URLs, tags and notes, case- and accent-insensitive, with Arabic normalised (alef forms, taa marbuta, tashkeel). A secret field is never searched. When nothing matches, the same keys in the other language are tried ("معة" is "lum") and the page says so; when that finds nothing either, *Add it* starts a login with those words as its title. The setting *Open the keyboard at start* opens this page when the vault opens.
- **An empty vault** shows the lock on its lattice and the two ways to fill it.

### 5.3 Item
- **Header:** back, star, edit, ⋯. A message ("Username copied") slides out of the logo, which comes for it and leaves with it, over the star and edit.
- **Face:** the 68 dp tile in the middle, the name (25 sp) and the site, which opens it. An item without a site shows its type there.
- **Three tiles** for a login, a server and an API key: **Password** (the screen's one filled green, shaped like the bolt), **Username**, **Open site**. Each copies or opens at once. Cards, networks, notes and people have no tiles: their rows are enough.
- **One amber note**, only when something is wrong: also used elsewhere, easy to guess, or expired, with **Change it**.
- **Fields:** one group. **A row is the button:** a tap copies it, the row takes the tint and says "Copied" for a moment. The password's label carries its strength ("Strong, used only here"). A hidden secret is five pairs of dots, whatever its length; the eye shows it with digits and signs in their own colours. **A long press on a secret** opens Large type (TalkBack offers it as an action).
- **The code** is 32 sp with a line under it that runs down. A new one falls into place digit by digit from the right (DESIGN.md §14.2). In the last five seconds the line turns amber, the label says "New in 4 s", and a copy gives the next code.
- **After the fields:** the note, then one quiet group: attached files (they open in Qafl on the computer), folder and tags, earlier passwords, last used and dates. Wi-Fi has **Let a guest join**, a QR code made on the phone. No type offers Share: a secret never goes to the share sheet.
- **⋯:** Large type, Duplicate, Move to a folder, Copy website, and Delete alone in red.
- **Delete** happens at once when it can be taken back: the item goes to the recycle bin and the message says "Deleted · Undo" for six seconds. When the vault keeps no deleted items, or the item's folder can't be told apart from another of the same name, it asks first.

### 5.4 Codes
- **Header:** the name of the page, "New in 12 s" and the QR button; under them one thin line of time for all codes. In the last five seconds both turn amber, and a copy gives the next code. A message takes the place of the first two, with the logo.
- **One list:** tile, name and account, and the code at 30 sp ("482 913"). **A row is the button** that copies the code; it takes the tint and says "Copied". All codes change at once, without motion. A code whose period is not the usual one (some sites use 60 seconds) has its own small line and count.
- **Search** is there from eight codes on. Steam codes (5 characters) show as they are.
- **Scan a QR code:** the camera between four mint corners, and under it the two other ways: a picture, or typing the key (which opens the editor at that field). Before Android asks for the camera, the page says what it is for. When the camera was refused for good, the button opens Android's settings, and coming back starts the camera.
- **Found codes** come in a sheet: each code with "Add to Lumen Bank" when an item of that name has none, or "New item". Nothing is saved until **Add**. A Google Authenticator export brings all of its codes at once.
- **No codes yet:** two lines and **Scan a QR code**.

### 5.5 Safety
- **The vault as a lock** (DESIGN.md §14 and §23): a deep green head with five pins over a bolt: Reused, Weak, Old, No code, Expiring. A pin that is level with the bolt is home; a raised one found something, up to three steps high, with its number over it. The first two and Expiring are amber, because something is open; Old and No code are mint, because they are worth a look.
- **The sentence first:** "4 places to close", "Nothing urgent", "Closed tight". It counts the items that need a new password (shared, weak, expired or expiring), each once, and so does the count on the tab. The desktop counts the same way.
- **A tap on a pin** shows its items under the lock. A row opens the item, a long press its actions, and its button closes the hole: *Change it*, or *Add a code* (the editor with the camera over it). The most pressing check is open from the start; the vault's note opens the one it speaks of.
- While the passwords are checked the pins take turns moving. A pin sinks when its last item is fixed, and when all five are home the bolt slides over them. With reduced motion they are simply where they belong.
- From 150% text on, the pins are five lines with their numbers.
- A note at the bottom: "Checked on this phone. Nothing leaves it." **Breach checks are not on the phone**: they need the network.

**The guided change** (also under ⋯ on a login) is one sheet with three steps:
1. **Open the site and sign in.** The new password is saved with the item first, beside the old one, and only then the old one is copied and the browser opens. From here on nothing can lose it: not the auto-lock, not Android closing the app.
2. **Set this as the new one there.** Copy, or the dice for another kind of password.
3. **Come back and confirm.** *It worked, save it* makes it the item's password (the old one goes to earlier passwords, and an end date moves on by as long as it was set for). *It didn't, drop it* forgets it.

Coming back after a lock opens the sheet at the same step. Put away, the change waits as a note in the vault, in Safety and on the item: "Did the new password for GitHub work?" The waiting password is the protected attribute `Qafl new password`. The phone keeps it out of its own lists; the desktop and other KeePass apps show it as an extra field until it is confirmed or dropped.

### 5.6 Edit and new item
- **What are you adding?** Four tiles (login, card, secure note, Wi-Fi), then identity, API key and bank account as lines, and "More types" (passport, server, software licence). These are the same types as desktop.
- The editor is one scrolling page with the same fields as the item page: the name of a field above its box. **✕, the name and Save stay on the screen**; Save is the bolt and wakes up with the first change. A new item starts in its name with the keyboard up. A one-time code is one quiet line ("Scan a QR code or paste a key") until it is asked for.
- Leaving with changes asks in a sheet: **Keep editing** is the main button, *Drop them* the other. What was typed is held by the app's controller, never by the saved state of the screen, so turning the phone keeps it and nothing secret is written to disk.
- **A new password** (the dice): the password with its strength in words, characters or words, the length, the kinds of characters, and **Use it**. Opened from the launcher shortcut it says **Copy it**.
- An item created from autofill gets its `androidapp://` link automatically (§6.3).

### 5.7 Settings tab
- **One sentence first:** "Opens with *your fingerprint* and locks *2 min after you leave*. Fills in *apps and browsers*." It says how Qafl behaves now, and the marked words are buttons that change it. An update, when there is one, comes under it.
- **Five pages**, each with its present state under its name. Every line is the control itself: a switch, a value that opens its choices, or a way to a page.
  1. **Unlock and privacy:** fingerprint or face; the master password every 7 / **14** / 30 days; lock when the phone locks (on) and after leaving for 1 / **2** / 5 / 15 minutes; clear what is copied after 10 / **30** / 60 / 90 s; allow screenshots (off).
  2. **Filling and passkeys:** what Android has to allow, with a tick when it is on and *Turn on* when it is not (filling, passkeys on Android 14+), and Chrome's own switch, which Qafl can open but not read. Then: fill in browsers, logins above the keyboard, copy the one-time code too, offer to save (all on).
  3. **Look and language:** light, dark or like the phone, as three small pictures; six accents; the language (Android 13+); start with search (off).
  4. **Vaults and backup:** the vaults with their lock open or closed, open another, create one; an encrypted copy; how to bring a vault here; lock now.
  5. **About and updates:** the version, check for updates, verify the release, licences.
- With large text a value stands under its name and the three pictures under each other.

### 5.8 First run
The top half is the door with the closed ق and the title; under it one group of three choices:
- **Open my vault**, which opens the Android file picker.
- **Create a new vault.** This asks for a name, a place and a master password with a strength meter, like desktop §15. It uses Argon2id with a 64 MiB memory cost, iterations measured on the phone for about one second, and ChaCha20, which KeePassXC opens without change.
- **How do I get my vault onto this phone?** This explains putting the vault in Google Drive, Dropbox or OneDrive from Qafl desktop, then choosing it here.

## 6. Autofill (the most important flow)

### 6.1 Service
Qafl registers an Android `AutofillService`. During setup, a card explains it and has a button that opens the system "Autofill service" setting.

### 6.2 What the user sees
Android lets an autofill service show suggestions, and lets a suggestion open the service's own screen over the app. Qafl uses both:
- **Suggestion:** the keyboard's inline suggestions (Android 11+) show a chip with the tile and the account ("Lumen Bank · sara.khalid"); older Android shows the same in a dropdown under the field. One tap fills when the vault is unlocked and there is one clear match.
- **The Qafl sheet** opens over the app whenever more is needed: the vault is locked, or there are several accounts. Saving a login and passkeys use the same sheet. From the top:
  1. **The logo as the lock stands now**, what is asked ("Sign in to Lumen Bank") and who asks: the website, or the app's package name and whether it is linked. When the vault opens, the lock opens in front of you: the two pins rise and the bolt slides out (DESIGN.md §14, the opening in small). A wrong password makes the pins try and fall back.
  2. **Locked:** the master password and one button. It is "Touch to unlock" while nothing is typed and a fingerprint is set up, and "Unlock" as soon as something is.
  3. **Open:** the accounts in one group, the best match first with the green **Fill**; a tap anywhere on a row fills. "Search all items" is the group's last line. When nothing is saved for the place, the sheet says so and starts with the search.
  - An account of another website is asked about in amber, because a look-alike site is what this check is for.
  - Everything that is asked has a way out in words beside the green button: *Just this time*, *Not now*, *Close*. The user never leaves the app they were in.
- **The keyboard's list** (Android 11+, or the dropdown on older Android) shows up to five accounts for the app or site. The order: logins whose saved address is exactly this host, then the ones used most recently, then favourites. The last entry always opens Qafl: "Open Qafl" when there are matches, "Other accounts" when the list is cut down to one person (see below), "No saved password for lumenbank.example" when nothing matches. When the vault is locked, the only entry is "Unlock Qafl to fill", and after the fingerprint the clear match is filled with no further tap.
- **Two-step sign-in:** when the user picks an account on a username page, Qafl remembers that choice for five minutes. On the next page (the password field, or a one-time code field) the list shows only that account, plus "Other accounts". Typing a username by hand does the same for an account with that username. Locking forgets it.
- **One-time code fields** offer the code of the account just used. On a sign-up form (a new-password field and no current one), the list offers "Strong password", a fresh 20-character password.
- **Code after fill:** when a login has a one-time code, filling it also copies the code (marked sensitive, cleared like any copy), so the next page can take it with a paste. Settings has a switch for this; it is on by default.
- **No match:** after the user picks an item in the sheet, Qafl asks once, **"Use this login for Lumen Bank app from now on?"** (for a website, "Fill this login on lumenbank.example?"), which adds the link (§6.3). A website link is saved as `https://<host>` in a free `KP2A_URL` field.
- **After a login is submitted** with a new or changed password, Android's own Save prompt offers "Save to Qafl", which opens the sheet. If an item with the same username already exists, the sheet offers to update it; when the password is the same as the saved one, Qafl does not ask at all.
- **Shortcuts:** a long press on the launcher icon offers Search, New item and Generator, and a Quick Settings tile opens Qafl's generator from anywhere.
- No Accessibility service and no "draw over other apps" permission: everything goes through Android's Autofill and Credential Manager.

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
| **M2 · Read and copy** | First run, open from file picker, unlock (password, key file, biometric), Vault tab with search and chips, item page, Codes tab, copy with toast, Large type, Wi-Fi QR, auto-lock, Settings, light/dark/Arabic, bundled fonts. | All screens match the mockups. Screenshot tests pass in light, dark and Arabic. Speed budgets (§10) are met. |
| **M3 · Autofill** | The autofill service, inline suggestions, the Qafl sheet (locked, several accounts, search), app linking with Digital Asset Links, the save prompt. | The fill test matrix passes: the top 20 apps from a fixed list, Chrome, Firefox and Samsung Internet, on Android 9, 11, 14 and the newest. |
| **M4 · Edit and sync** | Edit, new item, all item types, the generator, the save pipeline with merge, the offline copy. | Merge corpus equals KeePassXC. A conflict test (desktop and phone edit the same vault) loses nothing. |
| **M5 · Release 1.0** | Safety tab, QR scanning for new codes, a passkey provider (Android 14+, KeePassXC's `KPEX_PASSKEY_*` format, so passkeys work on desktop too), polish, store listing. | Signed release on GitHub (with the Ed25519 `SHA256SUMS`) and Google Play internal testing. |
| Later | Direct Google Drive, Dropbox, OneDrive and WebDAV APIs with revision-based conflict detection (as on desktop); breach checks; F-Droid; iOS. | |

The owner must create the Android **app signing key** (an upload keystore) before M5, in the same way as the desktop release key. Its private part never enters the repository or any log.

## 10. Quality gates

- **Speed budgets** (mid-range phone, Pixel 6a class; Macrobenchmark tests in CI on an emulator with a 2× allowance, like desktop):

  | Moment | Budget |
  |---|---|
  | Cold start to the unlock screen | under 500 ms |
  | Unlock, after key derivation, to a drawn Vault tab (10,000 items) | under 100 ms |
  | One search keystroke (10,000 items) | p95 under 16 ms, one frame |
  | Autofill response, unlocked | under 100 ms |
  | Scrolling | no frame over 16 ms |
- **Screenshot tests** (Compose Preview screenshot testing) for every screen in light, dark and Arabic, at font scale 1.0 and 2.0.
- **Accessibility:** TalkBack labels on everything. A hidden password reads as "Password, hidden. Double-tap to copy". Contrast is checked by the script. Every target is at least 48 dp.
- **Compatibility:** every vault the phone saves opens in Qafl desktop and KeePassXC with nothing lost (CI round-trip using the desktop test fixtures).
- **Security tests:** `FLAG_SECURE` on every vault screen, sensitive clipboard flag, lock wipes state, biometric key invalidation, autofill never fills an unverified app automatically, the save pipeline never overwrites a changed file.

## 11. Decisions made here (owner can overrule)

1. Android first, minimum Android 9. iOS later with the same design.
2. Four tabs: Vault, Codes, Safety, Settings. Codes is a tab so Qafl can replace an authenticator app.
3. Identity C colours only: no dynamic colour. Qafl's own fonts bundled for every language, so Qafl looks the same on every phone.
4. Solid letter tiles from the desktop palette; no site logos, breach checks or direct cloud APIs in 1.0, so 1.0 makes **no network calls at all**.
5. Autofill opens a Qafl sheet over the app whenever a single tap isn't enough.
6. Screenshots are off by default. Biometric unlock asks for the master password every 14 days by default.
7. Autofill lists at most five accounts and always ends with a way into Qafl. A choice made on a username page carries to the next page for five minutes.
