# Extension gap review: Qafl Browser and 1Password in the browser (December 2026)

This compares Qafl Browser with 1Password's browser extension, feature by feature, and decides for each one whether Qafl builds it **now** (this round), **later**, or **never**. 1Password is the reference for behaviour only: nothing here copies its code, artwork, icons or wording.

## Sources

Read on 12 December 2026, public pages only:
- [Get to know 1Password in your browser](https://support.1password.com/getting-started-browser/)
- [Save and fill passwords in your browser](https://support.1password.com/save-fill-passwords/)
- [Manage autofill confirmation prompts](https://support.1password.com/autofill-confirmation/)
- [Save and fill credit cards and addresses](https://support.1password.com/credit-card-address-filling/)
- [1Password in the browser: release notes](https://releases.1password.com/b5x/stable/) (8.12.34 to 8.12.48, August to December 2026)

## What matters most to the owner

1. **The right account, every time.** On a two-step sign-in the password step must offer the account chosen or typed on step one. 1Password's sign-in prompt shows the best login first and puts the rest under another option; it also lets a full URL on an item win over the site match.
2. **One click signs you in.** 1Password fills and signs in after a choice, with a global switch ("sign in automatically after autofill") and a per-login "don't sign in automatically".

## Feature by feature

Legend: **Has** = Qafl has it today (after this round's PRs where noted). **Decision**: now / later / never.

### Filling and signing in

| Feature | 1Password | Qafl | Decision | Notes |
|---|---|---|---|---|
| Inline menu on the field | Yes | Has | – | Extension-origin iframe; visibility and click-delay gates. |
| Best match first | Yes (favourites and full URLs rank first) | Has | now | Round 2: the signing-in account comes first and only (B1). Next: favourites rank first among equals. |
| Two-step sign-in keeps the account | Yes | Has (B1, #45) | – | Picked item, then the account the page shows, then the typed account; the page wins. |
| No match says so, never fills another | Partly (shows "other logins") | Has (B1) | – | "No saved password for …", other accounts folded. |
| Sign in automatically after a pick | Yes, on by default | Has (B2, #46) | – | One press per step, never retries a password, stops at CAPTCHA, passkey or unknown. |
| Per-login "don't sign in automatically" | Yes | Has | – | The desktop item's own skip-auto-submit option is respected. |
| Per-site "don't sign in automatically" | Via per-login option | Has (B2) | now | Also reachable from the popup's "This site" options (B5). |
| Keyboard control of the menu | Yes (arrows, Enter, Esc) | Has | – | ↓ from the field enters the menu. |
| Search the whole vault from the menu | Yes (sign-in prompt search, 8.12.42) | Opens the popup | **now** | Type in the menu to search every login, then pick to fill. |
| Fill shortcut | Yes | Has | – | Uses the same account rules; never fills another account. |
| Open a site and fill in one step | Yes ("Open & Fill") | No | **now** | Popup row action: opens the item's site in a new tab and fills (and signs in) once its form appears. |
| Provider sign-in ("Sign in with Google") remembered | Yes | No | later | Needs the desktop item to carry the provider; desktop work. |
| Universal sign-in for any method (8.12.36) | Yes | No | later | Builds on provider sign-in. |
| Autofill confirmation before sensitive fills | Optional | Has for frames from another site | later | A global "ask before filling" option fits with card filling. |

### Saving

| Feature | 1Password | Qafl | Decision | Notes |
|---|---|---|---|---|
| Offer to save after sign-in | Yes | Has | – | Only after a successful sign-in. |
| New login vs changed password | Yes | Has | – | Update prompt when the account exists with another password. |
| Choose which item to update | Yes (edit before saving) | No | **now** | The save card lists the site's logins for that account and "Save as new". |
| Save when username and password are on separate screens (8.12.38) | Yes | Has | – | The sign-in session carries the account to the password step. |
| Strong password on sign-up | Yes ("Use suggested password") | Has | – | Inline menu on new-password fields. |
| Generated password saved at once | Keeps a generator history | No | **now** | Using a suggested password saves it to the vault right away, so it is never lost if the sign-up fails or the tab closes. |
| Never save on this site | Yes ("hide on this page") | Has | – | Settings list; also from the save card. |

### Popup

| Feature | 1Password | Qafl | Decision | Notes |
|---|---|---|---|---|
| Suggestions for this site | Yes | Has | – | Signing-in account first (B1). |
| Search, favourites, recently used | Yes | Has | – | Protocol 2. |
| Item details, copy, reveal | Yes | Has | – | |
| Generator with options | Yes (with history) | Has | later | History needs a store that never syncs; later. |
| Per-site options in the popup | Hide on this page | No | **now** | "This site": hide the field icon, never save, don't sign in automatically. |
| Report a problem on this site | Diagnostic reports | Has (B4, #49) | – | Copies structure only; sends nothing. |
| Edit, move, archive, share items | Yes | Open in Qafl | never in the extension | The desktop app edits items; the extension stays a fast front door. |
| Watchtower alerts | Yes | No | later | Qafl's desktop Safety Check can feed a small badge later. |

### Other item types

| Feature | 1Password | Qafl | Decision | Notes |
|---|---|---|---|---|
| One-time codes | Yes | Has | – | Large code with ring; split boxes; filled after the password when signing in automatically. |
| Passkeys | Yes (full support, 8.12.48) | Has | – | WebAuthn relay to the desktop. |
| Cards (fill after a click, never submitted) | Yes | No | later | The desktop protocol has no card or identity fields yet, and `src/browser` is locked. Planned with a desktop protocol change in its own reviewed PR. |
| Identities and addresses | Yes | No | later | Same as cards. |
| Steam Guard codes (8.12.48) | Yes | No | later | Needs the Steam TOTP variant in the desktop. |

### Unlock and trust

| Feature | 1Password | Qafl | Decision | Notes |
|---|---|---|---|---|
| Unlock with the desktop app | Yes (biometrics through the app) | Has | – | |
| Carry on with the fill after unlock | Yes | No | **now** | "Unlock Qafl to fill" unlocks the desktop, then fills when exactly one login matches the account; otherwise shows the list. The fill shortcut does the same. |
| Clear locked state | Yes | Has | now | Redesigned locked card (B5). |
| Language setting | Yes | Has (B3, #48) | – | Automatic, English, العربية; never the page's language. |

### Never

- **Accessibility services, screen reading or drawing over other apps:** not needed; the extension works inside the page through its own iframes.
- **Sending data to a server:** no analytics, no crash reports, no network calls. Reports are copied by the person, never sent.
- **Filling or submitting because a page loaded:** every fill starts with a person's pick.

## The "now" list (built this round)

1. Search the whole vault from the inline menu.
2. Popup "Open and fill".
3. Popup "This site" options: hide the field icon, never save, don't sign in automatically.
4. Save card: choose the item to update, or save as new.
5. A suggested password is saved to the vault the moment it is used.
6. Locked: unlock, then carry on with the fill.
7. One visual standard for the popup, inline menu, save card and Settings in light, dark and Arabic (documented in `EXTENSION.md`).

Built earlier this round: the right account on two-step sign-ins (B1), signing in automatically (B2), the language setting (B3), site fixtures and the problem report (B4).
