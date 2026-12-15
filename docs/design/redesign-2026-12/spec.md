# Qafl full redesign spec (Android, Windows, extension)

Companion to `qafl-cloud-brief-2.md`. That brief fixes the bugs (A–E). This spec says what every screen should **become**. The owner approved a full redesign: rebuild a screen from scratch if that gives a better result, but keep every safety rule from Part 0 of the brief.

The bar is simple: a new user should think Qafl is the most polished password manager they have used. Every screen must be calm, fast and obvious, and must work in Arabic RTL as well as English.

---

## 0. How to use this spec

- Read `DESIGN.md` §18 (identity C) first. This spec extends it; it does not replace the tokens. Where this spec needs a new token, add it to the design system in one place and use it everywhere. No new literal sizes or colours in screen code.
- Identity C in one line: calm and minimal, teal accent from the logo tile `#0B7F63`, outline icons, the system font (Segoe UI Variable on Windows, Roboto on Android, the system UI font in the extension), generous spacing, and one strong action per screen.
- The real logo is `docs/design/qafl-logo/qafl-app.svg` (a hand-drawn ق on the teal tile). Use that artwork everywhere a logo appears. Never type the ق glyph in a font.
- 1Password is a **behaviour and layout reference only**. Do not copy its artwork, icons, colours (its blue and purple), wording or code. Every reference below says what we take from it and what we do differently.
- Each screen gets: light, dark and Arabic-RTL screenshots in the PR, plus loading, empty, error, focus and keyboard states where they apply.
- Speed is part of the design. Never block a screen on work it doesn't need yet (see Safety, §1.4).

### References used (Inspicado, inspected)

| Ref | What it is | Link |
|---|---|---|
| R1 | 1Password Android, Home | https://inspicado.com/reference/97bbaeae-c0c6-4411-b88a-e2f8bd55d0ca/6c4eb4ab-5c22-4cc3-b4d2-c9baa30f8330 |
| R2 | 1Password Android, Watchtower calculating | https://inspicado.com/reference/97bbaeae-c0c6-4411-b88a-e2f8bd55d0ca/c7b9ed3c-7be2-48d1-a595-6351f5167add |
| R3 | 1Password Android, Watchtower done | https://inspicado.com/reference/97bbaeae-c0c6-4411-b88a-e2f8bd55d0ca/8b16463c-7677-4c11-bb07-5ad6f651ec81 |
| R4 | 1Password Android, Unlock | https://inspicado.com/reference/97bbaeae-c0c6-4411-b88a-e2f8bd55d0ca/72d7c16b-c230-40df-9f75-f4130808240a |
| R5 | 1Password Android, Settings root | https://inspicado.com/reference/97bbaeae-c0c6-4411-b88a-e2f8bd55d0ca/24ac6809-8e0a-46de-9af3-5c3f91de241c |
| R6 | 1Password Android, Security settings | https://inspicado.com/reference/97bbaeae-c0c6-4411-b88a-e2f8bd55d0ca/1168a2e7-fdaa-488f-b3f2-7c1b1008bff3 |
| R7 | 1Password Android, All Items | https://inspicado.com/reference/97bbaeae-c0c6-4411-b88a-e2f8bd55d0ca/7d94bd18-4099-4ceb-8ce1-18a4b1e6d59e |
| R8 | 1Password Android, Item detail | https://inspicado.com/reference/97bbaeae-c0c6-4411-b88a-e2f8bd55d0ca/48efdc56-de68-478e-a43f-6fe4a4798176 |
| R9 | 1Password iOS, Security settings (unlock method tiles) | https://inspicado.com/reference/8e0d2002-3f45-4b8b-88f2-7157edabe34f/bc9ed919-274c-4923-96f1-b0865e556348 |
| R10 | 1Password web, vault (three panes) | https://inspicado.com/reference/c1198486-09bf-42df-a90c-ac4550bd7ed3/6400f131-3064-4089-9f5d-bd1adeca4d75 |
| R11 | 1Password web, Settings dialog | https://inspicado.com/reference/c1198486-09bf-42df-a90c-ac4550bd7ed3/9809b7e0-c049-4836-b118-2497afaf5bda |

Android references are from the 2023-05 capture. The web ones are from 2025-04. Screenshots show layout only: they don't prove motion, timing, fonts or exact sizes. The catalog has **no browser-extension screens** for any password manager, so the extension section (§3) is based on 1Password's published behaviour and our own audit, not on inspected images.

---

## 1. Android app (Compose)

### 1.1 Navigation shell (owner decision: keep Qafl's own tabs)
- Four bottom tabs, in this order: **Vault · Codes · Safety · Settings**. Codes stays its own tab, next to Vault. Do not switch to a Home/Items/Search layout: 1Password is a reference, not a template.
- Active tab: a teal-tinted pill behind the icon and a teal label.
- A "+ New item" extended FAB on Vault only; it shrinks to an icon while the list scrolls.
- Tabs keep their scroll position and state when you switch.

### 1.2 Unlock (R4)
- **What we take:** a single field, the keyboard opens immediately, and the submit button sits inside the field.
- **Our version:**
  - The real logo at 72 dp, centred in the top third, with the vault name under it in secondary text.
  - One password field with an inline teal arrow button at the end. In RTL it sits at the start and the arrow is mirrored.
  - When biometrics are enrolled, the fingerprint prompt opens on its own. A quiet "Use fingerprint" text button stays visible after the prompt is dismissed.
  - On a wrong password, the field shakes once and shows "Wrong password" under it. Never clear what the user typed.
  - While the KDF runs, the arrow turns into a small spinner inside the field. The rest of the screen stays still. No full-screen loader.
- **Speed:** the vault list must appear as soon as decryption finishes. Safety runs after that (§1.4). See A2 in the brief for the KDF work.

### 1.3 Vault tab: top sections (R1 idea, our layout)
- **What we take:** collapsible section cards you can customise. They sit at the top of the Vault tab, above the full list (1.5), not on a separate Home tab.
- **Our version, in this order:**
  1. The search field (filters the list in place).
  2. A **Suggested** card when the app was opened from autofill or a link: the logins for that site.
  3. **Favourites**.
  4. **Recently used**, showing 5 items with "Show all".
  5. A Safety summary chip, for example "3 items need attention", that opens Safety.
- Each section card can be collapsed. A "Customise Home" outline button at the bottom lets the user turn sections on or off and reorder them, and the choice is saved.
- **Empty vault:** one friendly card that says "Add your first login" plus "Import from another app", both as buttons. No empty sections.

### 1.4 Safety (R2, R3): fixes the crash and the slow unlock together
- **What we take:** the dashboard appears straight away while the score is still being calculated, and each issue is a card with a large count, a title, one sentence and a "Show items" link at the bottom.
- **Our version:**
  - At the top, a **score ring** in teal with the number in the middle. While Safety runs it says "Checking…" and the ring has an indeterminate sweep. Never block the tab on the calculation.
  - A one-line explanation under it: "Based on reused, weak and old passwords in this vault. Nothing leaves your phone."
  - Issue cards in a vertical list: **Reused**, **Weak**, **Old** (not changed in over a year), **Missing two-step** (only if we have offline data for it; otherwise leave the card out). Each card shows:
    - a large count (32 sp, semibold)
    - a title
    - one plain sentence
    - a divider, then a "Show items" text link
    - a count of 0 shows a teal check and "All good" instead of the link
  - "Show items" opens a **LazyColumn** with stable, unique keys (the entry UUID). Never build a Column with verticalScroll. This list must handle about 360 flagged items out of 640 without jank. See A1 in the brief for the crash test.
  - Safety is computed in the background after unlock, cached per vault revision, and only recomputed when entries change.

### 1.5 Vault tab: the full list (R7)
- **What we take:** a category dropdown, a sort button, section headers and large site icons.
- **Our version:**
  - Top bar: title, a category dropdown ("All items ▾" / Logins / Cards / Notes / …) and a sort button (Name A–Z, Recently used, Recently changed).
  - Section headers follow the sort: letters for A–Z (Arabic letters in Arabic order), months for date sorts.
  - Rows are 64 dp: a 40 dp site icon (cached and offline, with a letter tile fallback in a tint picked from the title), the title, and the username in secondary text. A tap opens the item. A long press opens a sheet with Copy username, Copy password, Copy code and Favourite.
  - If the vault has fewer than 5 items, show a "Have passwords somewhere else? Import them" card at the bottom.

### 1.6 Item detail (R8)
- **What we take:** a big header with the icon, and fields grouped in a bordered card, each with a label above the value and an overflow menu.
- **Our version:**
  - Header: a 64 dp icon and the title at 24 sp. The Edit button sits top-right as a teal filled pill. Never use 1Password's blue.
  - Field card: username, password (masked, with a strength word and a small ring, for example "Strong"), and the one-time code (6 digits in two groups of three with a countdown ring).
  - Tapping a field copies it and shows a toast at the bottom: "Password copied · clears in 30 s". A long press, or the ⋮ menu, gives Reveal, Large type, and Copy.
  - Below the card: Website (opens in the browser), Notes, Tags as chips, then "Last changed …" in secondary text.
  - The two-step section folds away when it is empty. Do not use a coloured banner the way R8 does: keep it calm.

### 1.7 Settings (R5, R6, R9)
- **What we take:** a root list of grouped categories with round tinted icons, a few options per sub-page, a value shown on the right of a row, and one line of explanation under each switch.
- **Root, in groups divided by space rather than lines:**
  1. Security
  2. Autofill & keyboard
  3. Appearance (theme, language)
  4. Vaults & sync
  5. Backup & export
  6. About, Help
- **Security page:**
  - Unlock method as **three tiles** (R9 pattern): Password, Fingerprint, Device PIN if supported, with a radio under each.
  - Rows with the value on the right: "Require password · Every 2 weeks", "Auto-lock · 2 minutes", "Clear clipboard · 30 seconds".
  - Switches each with one line below, for example "Show passwords by default".
- Icons are outline, 20 dp, on a 32 dp circle tinted at 12% of the teal accent. All icons use the same tint; don't use rainbow colours the way R5 does.

### 1.8 Autofill and keyboard suggestions (see E2 in the brief)
- Inline suggestion chips (Android 11+ inline autofill): the logo plus the item title, then the username. A final chip is **"Open Qafl"** with the logo.
- On older Android versions, use the dropdown dataset with the same content.
- When there are several matches, list up to 3, ranked by last used for this site, then the "Open Qafl" chip. Never show a single "Choose…" placeholder when we already know the matches.

### 1.9 Motion (Android)
- Screen transitions use a shared-axis slide at 250 ms. Cards expand with a 200 ms fade and size change. Copy feedback is a toast only, with no haptics beyond the system default.
- Respect "Remove animations": everything becomes instant.

---

## 2. Windows desktop app (Qt)

### 2.1 Window layout (R10)
- **What we take:** three panes. A sidebar, a list with category and sort controls above it and section headers, and a detail pane that shows a calm illustration when nothing is selected. One wide search field across the top and a single "+ New item" primary button at the top right.
- **Our version:**
  - **Sidebar (240 px):**
    - Vault switcher at the top, with the real logo at 24 px.
    - All items, Favourites, Safety.
    - "Categories" and "Tags" sections, each collapsible.
    - At the bottom: Archive and Recently deleted.
    - Settings sits as a gear at the bottom-left, not in a menu bar.
  - **List (320–400 px, resizable):**
    - Category dropdown and sort button at the top.
    - Rows are 56 px with a 32 px icon, title and username.
    - Item count in secondary text at the bottom of the list.
  - **Detail:** the same structure as Android §1.6, adapted to a wider pane. Fields have Copy buttons that appear on hover and on focus. When nothing is selected, show the logo mark large at 8% opacity plus "Select an item or press Ctrl+N".
  - **Top bar:**
    - Search "Search in [vault]" across the full width. Focus it with Ctrl+F or `/`.
    - "+ New item" as a teal button.
    - A help icon.
- Window minimum size is 900×600. Below 1100 px wide the sidebar collapses to icons.

### 2.2 Keyboard-first
- Command palette on Ctrl+K: every action, with its shortcut shown.
- ↑/↓ move through the list. Enter opens the item, Ctrl+C copies the password, Ctrl+B copies the username, Ctrl+T copies the code.
- Focus rings are a 2 px teal outline with a 2 px offset, on every focusable element.
- Quick access (global hotkey) uses the same row design and the real logo.

### 2.3 Settings (R11, and D in the brief)
- **What we take:** settings grouped under clear section headings, a dropdown for theme, and a one- or two-line explanation under each checkbox, written in plain words, including privacy ("No information about your items leaves your device").
- **Our version:** a dedicated Settings page, not a dialog, with a left list of sections and a search field at the top that filters every option by name and description.
- **Sections, in this order:**
  1. General: language, startup, tray
  2. Security: lock, clipboard, quick unlock
  3. Autofill & browser
  4. Appearance
  5. Sync
  6. Backup
  7. Advanced
  8. About
- Advanced keeps every power-user option, so nothing is lost, but they are hidden from the main sections.
- Every option has a label plus one line of description. Toggles are switches, not checkboxes. A choice between 3–6 values is a dropdown; 2–3 values is a segmented control.
- Keep every existing config key. This is a re-layout, not a migration.

### 2.4 Safety (desktop)
- Same content as Android §1.4: a score ring and issue cards in a grid of 2 columns at ≥1100 px, otherwise 1 column. "Show items" filters the list pane, so it doesn't open a new window.

---

## 3. Browser extension

No Inspicado references exist for this section (see §0). It follows the brief's B1–B5 and 1Password's published behaviour: universal sign-in across multiple steps, and "Sign in automatically after autofill".

### 3.1 Inline menu (in the field)
- A small logo button inside the focused username or password field. Clicking it, or ↓, opens a menu anchored under the field.
- **Menu rows:** site icon, title, username. Best match first, with a "Last used here" tag.
- **Footer row:** "Open Qafl" and "Generate password" (on sign-up or password-change fields).
- Keyboard: ↑/↓, Enter to fill, Esc to close. Width matches the field, with a minimum of 280 px and a maximum of 360 px.
- RTL follows the **extension's** language setting, not the page.
- Security (from the audit, S6): the menu lives in an extension-origin iframe, and a fill only counts if the menu was visible and not covered for at least 300 ms before the click.

### 3.2 Two-step sign-in (Google and others): the "100% right account" rule
- Step 1: the user picks a login. We fill the identifier, record it for this tab and site, and submit when "Sign in automatically" is on.
- Step 2: the password page offers **only that same login** at the top, already chosen. One click or Enter fills it and submits. Never show another account first.
- When nothing was recorded (the user typed their own email), match the typed identifier to a saved login exactly, ignoring case. If there's no match, show the normal list with nothing preselected.

### 3.3 Popup
- Header: the real logo at 20 px, the vault name and a lock button.
- A search field with focus on open, searching the whole vault.
- "Suggestions for [site]", then results. Each row has Fill and Copy actions on hover.
- Footer: "+ New item" and Settings.
- Width is 360 px; height grows with the content up to 560 px.

### 3.4 Options page
- One page with sections, in the same style as desktop Settings (§2.3).
- **Language:** Automatic / English / العربية. Automatic follows the browser UI language, **never** the page language.
- "Sign in automatically after filling" is on, with one line of explanation.
- Site exceptions list: sites where auto-submit is off.
- Clear clipboard after: 30 s.

---

## 4. Copy and tone (all platforms)
- Short, warm and plain. Write "Password copied", not "The password has been copied to the clipboard successfully".
- Buttons are verbs: "Unlock", "Save", "Fill", "Show items".
- Errors say what happened and what to do: "Wrong password. Check Caps Lock and try again."
- Arabic copy is written by a person for Arabic readers, not machine-translated from English. Keep the same tone. Numbers use Western digits unless the system locale says otherwise.

## 5. Acceptance (per platform PR)
- Light, dark and RTL screenshots of every changed screen, at phone size on Android and at 1280×800 and 900×600 on desktop.
- Android: no frame over 16 ms while scrolling a 640-item vault and the 360-item Safety list (Macrobenchmark or a JankStats log).
- Desktop: the full GUI test suite stays green, plus the screenshot tests.
- Extension: the B4 site list hits its targets: 0 wrong accounts, 100% right account in step 2, and at least 95% full two-step sign-in.
- One short note per PR listing the design decisions taken without asking, so the reviewer can check them.
