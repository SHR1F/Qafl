# Qafl Browser 2.0: design spec

This is the source of truth for the extension rebuild. It covers what the extension does, how it looks, and how its parts talk to each other. Workers implement this exactly and do not invent UI.

## Principles
1. **One keystroke to the right password.** The popup opens with the best match selected; Enter fills it. In the page, the menu opens on the field and Enter fills.
2. **Never surprising.** Nothing is filled without a user gesture. Nothing is saved without asking. Every prompt says which site and which account.
3. **Whole vault, not only this site.** Search finds any item; copy and fill work from anywhere.
4. **Same product as the desktop.** The same tokens (`src/shared/tokens.css`), the same words, the same calm look. Light and dark follow the system. Arabic is RTL.
   The tokens are identity C from DESIGN.md section 18 (warm sand and night teal), letter tiles use its eight-hue palette with cut corners, the popup header, field icon and save card show the approved ق app icon, and the mashrabiya lattice appears only on the locked and setup cards. `tests/tokens.test.ts` checks every text pair at 4.5:1 and every border, ring and dot at 3:1; `e2e/screens.spec.ts` saves a picture of every surface in light, dark and Arabic to `e2e/test-results/screens/`.
5. **Fast.** The popup is interactive in under 100 ms after the desktop answers. A content-script scan costs under 2 ms per mutation batch.

## One standard for every surface

The popup, the inline menu, the save card and the settings page share one scale, defined once in `src/shared/tokens.css` and checked by `tests/designScale.test.ts`:

| Token | Value | Used for |
|---|---|---|
| `--radius-xs` | 4 px | keycaps, small badges |
| `--radius-sm` | 6 px | quiet text buttons and links |
| `--radius` | 8 px | controls, rows, inner panels |
| `--radius-lg` | 12 px | outer surfaces: the menu, the save card, popup panels, settings sections |
| `--text-xs` / `--text-sm` / `--text-md` | 11 / 12 / 13 px | captions and hints / secondary lines / body |
| `--text-heading` / `--text-lg` | 14 / 16 px | card and section headings / page titles |
| `--control-h` / `--control-h-lg` | 32 / 36 px | buttons and fields / the main action of a card or bar |
| `--row-h` | 44 px | a login row and a settings row: the touch target |

Colours come only from the light and dark token sets (identity C), so every surface switches theme together; Arabic switches direction together through `applyLanguage`. A new surface uses these tokens and no raw corner value.

## Architecture
```
content scripts ──┐                        ┌── popup (popup.html)
 detect/  fill/   │  chrome.runtime msgs   │   options (options.html)
 ui-bridge        ├──── contract.ts ───────┤   inline menu + save prompt
                  │                        │   (extension-origin iframes)
                  └──── background ────────┘
                        router · session · vault cache · native client (kept)
                                   │ NaCl over native messaging (kept)
                              Qafl desktop (src/browser)
```
- `src/protocol/**` (the NaCl channel and the native client) is **kept**; the security audit passed it.
- `src/shared/contract.ts` is the **only** shape of messages between the parts. Nobody adds a message without adding it there first.
- Every UI surface that sits on a page (the inline menu, the field icon's menu, the save prompt) is an **extension-origin iframe**. The page can't read or restyle it. The existing visibility and clickjacking guards (`content/visibility.ts`) stay in force.
- One codebase builds for Chromium (`dist/`) and for Firefox (`dist-firefox/`). The Firefox build uses `background.scripts`, `browser_specific_settings.gecko.id = "browser@qafl.app"`, and no `offscreen`.

## Desktop protocol additions (protocol 2)
New actions in `src/browser`. They travel in the same encrypted envelope as today, and need an associated, unlocked database.

| action | request | response |
|---|---|---|
| `qafl-capabilities` | `{}` | `{ protocol: 2, appVersion, features: ["search","entry","favorites"] }` |
| `qafl-search` | `{ query: string, limit: number ≤ 50 }` | `{ entries: EntrySummary[] }`. An empty query returns favourites, then recently used. |
| `qafl-entry` | `{ uuid, fields: ("username"\|"password"\|"totp"\|"notes")[] }` | `{ uuid, username?, password?, totp?, totpPeriod?, totpRemaining?, notes? }` |

```ts
EntrySummary = { uuid, title, username, url, group, database, hasTotp, hasPasskey, favorite, expired }
```
- Search matches title, username, URL host and tags, with the same normalisation as desktop search, including Arabic. It is ranked: favourites first, then title-prefix matches, then the rest.
- It excludes the recycle bin and entries hidden from the browser (the existing `BrowserHideEntry` custom data).
- Summaries never carry secrets. `qafl-entry` is the only action that returns a secret, and only the fields that were asked for.
- The extension falls back to protocol 1 (`get-logins` for this site only) when `qafl-capabilities` is unknown. Search then shows "Update Qafl for desktop to search your whole vault."

## Toolbar button

The button tells the state at a glance. Unlocked, it uses the normal icon and shows a small badge with the number of saved logins for the page in the tab (nothing when there are none, `9+` past nine); its tooltip reads "Qafl: 2 logins for example.com". Locked or not connected, it switches to the locked or disconnected icon, shows no count, and the tooltip says why. The count is a number only. The toolbar never asks the vault by itself, because asking for a site's logins can make the desktop show its access dialog: it shows the count the extension already got for its own reasons (a page with a sign-in form asking whether to open the menu, or the popup listing the site's logins), and clears it when the tab goes to another page or the vault locks.

## Popup (380 × 560)
**Header**, 56 px:
- the Qafl mark (24 px)
- the search field, which fills the remaining width, is autofocused, and has the placeholder "Search Qafl"
- the vault status dot (green = unlocked, amber = locked, grey = not connected), with a tooltip

**Body**, scrolls:
- With no query:
  1. A **"For {site}"** section listing matching logins. The first row is selected.
  2. A **"Favorites"** section with up to 5 rows.
  3. A **"Recently used"** section with up to 5 rows.
  A section with no rows is hidden. If the site has no match, show a slim row "No logins for {site}" with a "＋ Save a login" text button.
  Under the lists, a folded **"Options for {site}"** holds three switches for that site only: **Show the Qafl icon in fields**, **Offer to save logins** and **Sign in automatically**. Turning one off adds the site to the matching list in Settings; turning it on takes the site (and its host) out. A switch that is off for every site in Settings shows off, cannot be changed here, and says so. Below it, the quiet **Report a problem on this site** link.
- While typing: a single result list across the whole vault, best matches first, updated after a 60 ms debounce.
- **Row**, 52 px:
  - a 32 px tile (site logo or initials, as on the desktop)
  - the title (body strong) over `username · domain` (caption, secondary)
  - trailing, on hover or selection only: icon buttons **Copy username**, **Copy password**, and **Copy code** (only when the item has a code; it shows a small countdown ring)
  The selected row has an accent-subtle background with a 3 px accent leading edge.
- **Keyboard:**
  - ↑ ↓ move
  - Enter fills the selected row into the active tab, then closes the popup. When the row is a login for another site (a favourite, a search result, or any login while the tab shows no site), Enter is **Open and fill**: the login's site opens in a new tab and its sign-in is filled when it appears there, step by step, and pressed when "Sign in automatically" allows it. Shift+Enter always opens and fills. The detail view's main button says **Fill** or **Open and fill** to match. Only http(s) addresses open, and nothing fills on any other site than the login's own
  - → or Space opens the detail view
  - Ctrl+C copies the password, Ctrl+B the username, Ctrl+T the code
  - Esc clears the search, or closes the popup if it is already empty
  - `/` focuses search
  Hint keycaps appear in the footer.

**Detail view**, which slides in from the trailing side, with a back arrow:
- a 48 px tile, the title and the domain link
- field rows: Username, Password (masked, with reveal), One-time code (large monospace digits in groups of 3, with a countdown ring), and Notes (collapsed)
- every value copies on click, with a toast "Copied · clears in 30 s" that uses the desktop's clear timeout
- a primary **Fill** button, and a secondary **Open in Qafl**, which asks the desktop to show the item

**Footer**, 44 px, a tab bar with three equal tabs: **Vault**, **Generator** and **Settings** (Settings opens the options page). The hint keycaps sit above it while the search field has focus.

**Generator tab:**
- the password on two lines at most, in monospace, with digits and symbols tinted (`--pw-digit`, `--pw-symbol`)
- a strength bar
- Length is a slider (8–64, default 20) next to a number field
- toggles: Letters, Digits, Symbols, and "Avoid look-alikes"
- a segmented control: Password | Passphrase (words 3–10, separator, capitalise)
- actions: **Copy**, **Fill** (fills the focused password field), and **Regenerate** (↻)
- the generator runs locally, through the desktop's `generate-password` only when "Use desktop rules" is on

**States**, which replace the body:
- **Not connected**: an illustration-free card titled "Connect Qafl for desktop", with 3 numbered steps (install or open Qafl; Settings → Browser & passkeys → turn on this browser; come back here) and a **Try again** button.
- **Not associated**: "Connect this browser to {database}?" with a **Connect** button, which runs `associate`. The desktop shows its own confirmation.
- **Locked**: the lock glyph, "Qafl is locked" and a primary **Unlock Qafl** button (`get-databasehash` with `triggerUnlock`). The popup refreshes itself when the vault unlocks.
- **Version mismatch**: the notice card from `compat.ts` at the top of the body. The rest keeps working.

## In-page UI
**Field icon:**
- the Qafl mark inside the trailing edge of each detected username, password or one-time-code field: 16 px in a 24 px target, 20 px in 28 px when the field is 40 px tall or more
- it is the live logo: the bolt lies over the two dots while the vault is locked or Qafl for desktop is out of reach, and slides off them when it opens. That state lives in the icon's closed shadow root; nothing the page can see changes with it
- shown only while the field is hovered or focused, at 60 % opacity, and 100 % on hover
- clicking it opens the inline menu; it never covers the page's own icons: when the page has a control at the trailing edge (a show-password eye), the icon steps inwards past it, up to two steps, and hides only when every spot is taken
- the user can turn it off per site; icons already on the page go at once

**Inline menu**, an iframe as wide as its field (280 to 360 px) that hangs under it, flipping above it when there is no room. It answers one question, "which login?", and keeps everything else one press away in its foot:
- **login fields:** up to 5 matching logins (rows of 54 px: tile, name, account; the saved site only when it is not this one). The row itself fills. The first row leads: it shows ↓ while the keyboard is still in the field and ↵ once it is in the menu. Nothing is chosen before that, except the one account of step two.
- **foot:** *Search* (typing a letter opens it too), then *New password* on a password field, *Open Qafl* on a username field, or *Another account (n)* on step two.
- **search:** replaces the list; up to 6 results over the whole vault, the site's own logins first. A result saved for another site carries an "Other site" tag, and choosing it replaces the list with an amber note naming both sites. The keyboard lands on **Go back**; only **Fill here anyway** sends the choice, marked as another site's: the background fills it only when confirmed, only on an https page (or one on this computer), only in the page's own frame, and never presses a button for it. Inside a frame from another site, other sites' logins are not offered. Enter in the box takes the highlighted result, else the first; Esc clears the search first, then closes the menu.
- **new-password fields:** the whole new password, and one green button that fills both password fields. On a sign-up form the password is also saved to the vault at once (title: the site; username: what is typed in the form's account field, if anything), so it is never lost if the sign-up fails or the tab closes. Not on a form that changes an existing password (the menu then says it asks to update the login afterwards), and not where Qafl may not offer to save; the line under the password says only what is true here. After the sign-up, the save card stays away when the saved login already matches, or offers "Add {username} to the new login for {site}?" when the account was typed after the password.
- **one-time-code fields:** the matching item's code, large, over a bar that runs down with its time; the row fills it. When a new code comes its digits fall into place (DESIGN.md section 14). Split code boxes fill one digit per box.
- **nothing saved here:** says so, and that Qafl offers to save after the sign-in (only where that is on), with *Search Qafl* and *Not on this site*, which turns the icon off here.
- **locked:** one sentence and **Unlock Qafl**, which triggers unlock and refreshes in place; the pins in the logo take turns while the desktop app is being asked. When exactly one login fits once unlocked (the signing-in account's, or the site's only login), it is filled straight away with the trust of that click, through the same gate; otherwise the list shows. The fill shortcut on a locked vault also unlocks first, then fills if the same page is still in front
- **not running, not connected, no answer:** one sentence and the one button that helps.
- **keyboard:** the field keeps focus; ↓ enters the menu, ↑ ↓ move, Enter fills, Esc closes. It opens on focus only when the site has matches and the user has not dismissed it for this page.
- **frames from another site:** when the field sits in a frame whose site differs from the page's (an embedded sign-in from an identity provider, or something posing as one), the menu opens with a notice, "This sign-in form comes from {frame}, inside {top}.", and a choice shows a bar with **Fill on {frame}** and **Cancel**. Only that button sends the choice; the background refuses an unconfirmed choice from such a frame. Esc cancels the bar first, then closes the menu.

**Save and update prompt**, an iframe card of 360 px, top-trailing, 16 px from the viewport edges:
- **Save:** "Save login for {site}?", then the editable username, the password masked with reveal, the folder (a dropdown of the desktop groups; default "Browser"), and a title prefilled with the site name. Buttons: **Save**, **Not now**, and a menu `⋯ → Never for this site`.
- **Update:** "Update password for {username}?", showing the old and new passwords masked with reveal. Buttons: **Update**, **Not now**.
- **Save to:** when the site already has logins, both cards start with a "Save to" dropdown: **A new login**, then **Update {title} ({username})** for each of the site's logins (up to 8). It starts on the login with the same username, else on a new login; changing it redraws the card. A login chosen by hand keeps its own username and title; only its password changes. The card asks the background for this list itself (the content script never sees it, and never any password), and the background updates only one of the site's own logins.
- It appears only after a **successful** login: navigation away from the form, removal of the form, or a success response with no error field visible after 1.5 s. If the page shows an error ("incorrect password" in any of the supported languages), it is not shown.
- It survives one navigation: the draft is kept in session storage for 2 minutes and shown on the next page of the same site.
- It never shows for a login that already exists unchanged.

## Detection (the "smartness")
- **Field classifier:** a score per input from:
  - `autocomplete` (the strongest signal), type, name, id, placeholder, `aria-label`, `aria-labelledby`, the `<label>` text and nearby text within 2 DOM levels
  - the form's action and title
  - the field's position relative to other fields
  - multilingual token lists: en, ar, fr, de, es, pt, it, ru, tr, zh, ja, ko
- **Form intent:** login (1 password field), signup (2 new passwords, or new-password plus email), change password (current plus new), OTP only, identifier-first step (a username field with no password, with a submit button), and search or newsletter, which is ignored.
- **Walks:** open shadow roots, same-origin iframes, and dynamically inserted forms (a `MutationObserver` batched with `requestIdleCallback`, under 2 ms per batch).
- **Sign-in blocks without a `<form>`:** the smallest wrapper of a field that holds a control naming the action (Sign in, Next, Continue, in any supported language) and at most 6 inputs is treated as the form. A control that names no action (a show-password eye) does not make a block. This keeps a search box elsewhere on the page out of the login and recognises a lone identifier step.
- **Labels the page did not tie to the field:** a `<label>` without `for`, or a label-like element (a `label`, `legend`, or an element whose class or id says label, caption or title) right before the field, right after it (floating labels) or one wrapper up, counts as the field's label.
- **Account field inference:** in a sign-in block, a plain text, email or phone field right before the password is the account field (phone-number logins, fields with no semantic name).
- **Newsletter boxes:** an email box whose block's buttons say Subscribe (or the like), with no password field in the block, is never a username, with or without a `<form>`.
- **Size floor:** a field must be at least 110 × 18 px (an unstyled Chromium input is 21 px tall). Split code boxes keep their own 20 × 20 px floor.
- **Multi-step login:** the username typed on step 1 is remembered for 2 minutes per tab and used to pick the login on step 2.
- **Filling:**
  - Each field is filled the way typing reaches a page: focus, `keydown`/`keypress` (no key named), `beforeinput`, the native value setter (which bypasses React's value tracker), `input`, `keyup`, `change`. React, Vue, Angular (including `updateOn: 'blur'`) and plain listeners all see it. It respects `maxlength`, ends with focus on the last field, and never fills hidden or off-screen fields.
  - The fill goes to the field the person chose from: the inline menu pins its field when a login is picked, and a field the page replaced on re-render is followed to its successor (same id, then name, then `autocomplete`).
  - After filling, the content script waits for the page's next render and checks every value. A field a framework reset is written once more through the browser's editing path (`insertText`, which raises real input events). The fill answers the background with whether the values stuck; a frame that filled nothing passes the fill on to the next candidate frame.
  - A form whose action is script-handled (`javascript:`, empty or `#`), or posts to the page's own host or a parent or child of it, is filled. Any other destination, or an https page posting to http, is refused.
  - Menu sessions and the tab's frame list are kept in `chrome.storage.session`, so a choice made after the MV3 worker was stopped still fills. A choice consumes its menu token.
  - The menu does not reopen on the focus a fill or the menu's own focus hand-back leaves behind.
- **Matching:** registrable domain (a public-suffix list is bundled), then exact host, then the port. Desktop entries' extra URLs count. Subdomain matches rank below exact host matches.
- **Corpus:** `e2e/sites/` holds at least 40 fixture pages covering each intent, each language family, shadow DOM, iframes, split OTP, SPA navigation and error pages. The vitest classifier tests run on the same HTML. Target: at least 95 % of fixtures correct, measured and printed by the test.

## Settings (options page)
Sections: **Autofill** (field icon on/off; open the menu on focus; per-site exceptions list), **Saving** (offer to save; never-save list), **Clipboard** (follows the desktop timeout; shows the value), **Shortcuts** (a link to the browser's shortcut page, showing the current keys), **About** (versions, protocol, and the compatibility state).

## Words
These are plain and short. They are the same in English and Arabic, are used in all surfaces, and live in the extension's i18n table. The UI never uses "credential", "entry" or "KeePassXC"; say "login" and "item".
