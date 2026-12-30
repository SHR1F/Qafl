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
| `--radius-xs` | 5 px | keycaps, small badges, the cut between grouped rows |
| `--radius-sm` | 8 px | quiet text buttons and links |
| `--radius` | 10 px | controls, rows, inner panels |
| `--radius-lg` | 14 px | outer surfaces: the menu, the save card, popup panels, settings sections |
| `--radius-bolt` | 9 / 20 px | the one main action of a screen, and nothing else |
| `--text-xs` / `--text-sm` / `--text-md` | 11 / 12 / 13 px | captions and hints / secondary lines / body |
| `--text-heading` / `--text-lg` | 14 / 16 px | card and section headings / page titles |
| `--control-h` / `--control-h-lg` | 34 / 38 px | buttons and fields / the main action of a card or bar |
| `--row-h` / `--row-h-menu` | 44 / 54 px | a settings row / a login row in the menu in the page |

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

## Popup (380 px for this page, 680 × 540 for the vault)

The popup opens small and answers "sign me in here". It grows to two columns only for browsing: an item, search results or all items. The body carries `data-layout` (`small` or `wide`), and nothing is taller than 600 px, the most a browser allows.

**Header**, 56 px:
- the live logo, which is also the lock button: one press locks the vault. The door covers the popup before the desktop app answers; if the app cannot lock, the door goes away again and the logo says so
- the vault's name, a button that brings the Qafl app forward
- *Make a password*, *New login* (+) and *Settings*. There is no overflow menu
- messages appear beside the logo, in place of the name: "Password copied, clears in 30 seconds" with the seconds counting down, "Saved", or why something did not happen. There are no toasts

**Search**, under the header, always focused. "Search all {n} items" when the vault has fewer than 50, else "Search all your items". Screen readers hear what Enter does now ("Enter fills Example"); on screen the green button or the chosen row carries the ↵.

**Home**, with no query:
- **This page's login** as a card: tile, name, account, the one-time code with its time, one green **Fill this page**, and **Username** and **Password** to copy. It is the best match, or the account being signed in to
- **Other accounts here**, then **Favorites** (up to 5), or **Used lately** when nothing is a favourite and away from the web
- **Options for {site}** and **All items**
- with nothing saved for the site: a note that says so, with **Add**. When another account is being signed in to, it names that account
- an empty vault says how to fill it (import in the app, or sign in somewhere), with no search box

**Rows**, 56 px, are the buttons: a press opens the item. The chosen row says what Enter does, *Fill* or *Open*. A row's copy buttons show while it is chosen or under the pointer.

**Search results** replace the home, best matches first over the whole vault. Nothing found offers to add what was typed. When nothing matches, the same keys are tried on the other keyboard layout (Arabic and English), and the list says so.

**An item**:
- the tile, the name and the site; the pencil opens it in the Qafl app, which is where items are edited
- one green button: **Fill this page**, or **Open and fill** for another site
- each value is a line and pressing it copies it; the password has its own *Show password*. Codes, notes, the site, the folder and the last change follow. Secrets are asked for only when they are shown or copied

**Site options** is a page of its own: *Show Qafl's button in fields*, *Offer to save*, *Sign in by itself*, for this site only, then *Report a problem*. The three switches write to the same three lists as Settings. A switch that is off for every site in Settings shows off, cannot be changed here, and says so. A report copies a description of the form and sends nothing.

**New login** fills in the site and a strong password; the account is the first field to type in.

**The generator** keeps the options used last. Filling the page's password field is its green button when the page can take one, else copying is.

**Keyboard:**
- ↑ ↓ move, over the card and the rows
- Enter fills the chosen login into the active tab, then closes the popup. When it is a login for another site, Enter is **Open and fill**: the login's site opens in a new tab and its sign-in is filled when it appears there, step by step, and pressed when automatic sign-in allows it. Shift+Enter always opens and fills. Only http(s) addresses open, and nothing fills on any other site than the login's own
- → opens the item; ← goes back (the other way round in Arabic)
- Ctrl+C copies the password, Ctrl+B the username, Ctrl+T the code
- Esc goes one step back: from a page to the home, then clears the search, then closes the popup
- `/` focuses search

**The door**: what stands in place of the popup while the vault is out of reach. Deep green in both themes, with the logo as a lock, one sentence and one button.
- **Locked**: "Your vault is locked", **Open the vault** (`get-databasehash` with `triggerUnlock`)
- **Waiting**: the pins take turns while the app asks for the password; **Cancel** stops asking
- **Not running**: "Qafl is not running", **Try again**, and *Setup help*
- **Not connected**: "Connect to {database}?" with **Connect**, which runs `associate`. The desktop shows its own confirmation
- when the vault opens, the bolt draws back and the door folds into the logo in the header (DESIGN.md section 14.2). The vault is usable under it from the first moment: any key, click or turn of the wheel ends the motion and does its own job. With reduced motion there is no fold

**Version mismatch**: an amber note from `compat.ts` above the home. The rest keeps working.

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
- **search:** replaces the list; up to 6 results over the whole vault, the site's own logins first. A result saved for another site carries an "Other site" tag, and choosing it replaces the list with an amber note naming both sites. The keyboard lands on **Go back**; only **Fill here anyway** sends the choice, marked as another site's: the background fills it only when confirmed, only on an https page (or one on this computer), only in the page's own frame, and never presses a button for it. Inside a frame from another site, other sites' logins are not offered. Enter in the box takes the highlighted result, else the first; Esc clears the search first, then closes the menu. When nothing matches, the same keys are tried on the other keyboard layout, and a line says so.
- **new-password fields:** the whole new password, and one green button that fills both password fields. On a sign-up form the password is also saved to the vault at once (title: the site; username: what is typed in the form's account field, if anything), so it is never lost if the sign-up fails or the tab closes. Not on a form that changes an existing password (the menu then says it asks to update the login afterwards), and not where Qafl may not offer to save; the line under the password says only what is true here. After the sign-up, the save card stays away when the saved login already matches, or offers "Add {username} to the new login for {site}?" when the account was typed after the password.
- **one-time-code fields:** the matching item's code, large, over a bar that runs down with its time; the row fills it. When a new code comes its digits fall into place (DESIGN.md section 14). Split code boxes fill one digit per box.
- **nothing saved here:** says so, and that Qafl offers to save after the sign-in (only where that is on), with *Search Qafl* and *Not on this site*, which turns the icon off here.
- **a passkey:** when the page waits for a passkey picked from its sign-in field (conditional mediation) and the vault holds one for the site, the foot's last button becomes **Use a passkey**. Choosing it passes the same gate as a fill, then the desktop app asks the person, and the page gets what they agree to. The browser's own list keeps working; whichever answers first ends the other. Nothing is asked of the desktop app before the choice, and the menu keeps its size, so the page does not learn that there is a passkey.
- **an address that dresses up as a saved one:** nothing is saved here, but the address passes itself off as a site that is (`paypa1.com`, `paypal-login.com`, `paypal.com.evil.net`). A red note names both addresses, with **Open the real one** and *This is right*, which ends the warning for that site on this device. The popup says the same. The comparison (`src/shared/lookAlike.ts`) uses addresses only, happens on this computer, and is strict: it stays quiet about names that are merely close, the same name under another ending, and the gateways of libraries and offices, with a list of real addresses in `tests/lookAlike.test.ts` that must never raise it. It is asked only when the person opens the menu or the popup, and a sign-in frame from another site is left alone. The menu draws both answers one over the other, so its height does not tell the page that another site is saved.
- **locked:** one sentence and **Unlock Qafl**, which triggers unlock and refreshes in place; the pins in the logo take turns while the desktop app is being asked. When exactly one login fits once unlocked (the signing-in account's, or the site's only login), it is filled straight away with the trust of that click, through the same gate; otherwise the list shows. The fill shortcut on a locked vault also unlocks first, then fills if the same page is still in front
- **not running, not connected, no answer:** one sentence and the one button that helps.
- **keyboard:** the field keeps focus; ↓ enters the menu, ↑ ↓ move, Enter fills, Esc closes. It opens on focus only when the site has matches and the user has not dismissed it for this page.
- **frames from another site:** when the field sits in a frame whose site differs from the page's (an embedded sign-in from an identity provider, or something posing as one), the menu opens with a notice, "This sign-in form comes from {frame}, inside {top}.", and a choice shows a bar with **Fill on {frame}** and **Cancel**. Only that button sends the choice; the background refuses an unconfirmed choice from such a frame. Esc cancels the bar first, then closes the menu.

**Save and update prompt**, an iframe card of 360 px, top-trailing, 16 px from the viewport edges:
- It asks one question at a time, under the live logo, with the site beside it and one green button. The name of a field and its value share a line.
- **Save this login?** The name (the site at first), the username, the password masked with an eye, and the folder ("Browser" by default). **Save**, **Not now**, and **Never here**, which stops the question on this site at once and says so (the site options in the popup and Settings can turn it back on).
- **New password for {name}?** when the username matches a saved login: that login is chosen, **Update** changes only its password, and a line says the old one stays in its history. The old password is never asked for or shown. *Save as a second account* turns the card into a new login.
- **Which account changed?** when the page never said who signed in and several logins are saved, or after *Update a saved login instead*. Picking one leads to the question above, so nothing is changed on the first press.
- **Add {username} to {name}?** when a suggested password was kept before the account was typed.
- **Not saved yet** when the vault locked before Save was pressed: the login stays on the card, **Open the vault** asks the app, and the save goes through by itself when the vault opens, from there or from anywhere. *Drop it* lets it go.
- A sign-in that succeeded while the vault was locked waits without a word, in memory only, for up to ten minutes and as long as its tab lives. When the vault opens it is compared like any other: offered when it is new, dropped when it was saved all along, and never asked about over another site.
- Then it says what it did, *Saved in {vault}*, with a hop of the pins in the logo, and goes by itself. If Qafl refuses, the card stays with everything typed and says why.
- **Undo** stands beside *Saved in {vault}* for seven seconds, and as long as the pointer or the keyboard is on it. A changed password is put back. A new login leaves for the recycle bin, and Qafl for desktop asks first in its own window, which the card says while it waits. Only the login that this card saved a moment ago can be taken out, never any other.
- Qafl for desktop does not update a login that has no username, so *Add {account}* saves the account as its own login.
- The card asks the background for the site's logins itself (names and usernames, up to 8; the content script never sees them, and never any password), and the background updates only one of the site's own logins.
- When the page opens a modal dialog, the card goes inside it, since everything else is unclickable then; when the dialog closes it comes back out.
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
One page. It opens with a sentence that says what Qafl does in this browser, and the choices in the sentence are the settings:

> Qafl **shows my logins when I click a field**, **signs in for me**, and **offers to save new logins**.

- The first choice stands for two saved settings, the button in fields and opening on a click, in their four combinations. Each saved setting keeps its key and its meaning.
- **Clear what I copy after** (10 s, 30 s, 60 s, Never) and **Language** (Like the browser, English, العربية).
- **Sites with their own rules**: one table, a row for each site and a switch for each rule (*ق in fields*, *Sign in for me*, *Offer to save*). It is a view over the three saved lists, which stay three. A rule that is off for every site is off here too and says so. A row stays while the page is open, so a press can be taken back; its × makes the site like every other. *Add a site* accepts an address or a name, and explains itself when it gets something else.
- **Shortcuts** as the browser has them, and the way to the browser's page that changes them. **About**: both versions and whether they work together.
- The logo at the top is live and stays in sight; a change that could not be saved is taken back and said there. A switch turned in the popup shows here at once.

## Words
These are plain and short. They are the same in English and Arabic, are used in all surfaces, and live in the extension's i18n table. The UI never uses "credential", "entry" or "KeePassXC"; say "login" and "item".
