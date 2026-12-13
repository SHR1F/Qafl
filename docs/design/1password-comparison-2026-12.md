# Qafl desktop compared with 1Password for Windows (December 2026)

Round 2, workstream D3. The brief asks for a comparison of quick access, item editing, sidebar
structure and keyboard use, a list of what is worth adding, and the clear wins built.

1Password is the reference for behaviour only. Everything here comes from 1Password's public help
pages (listed at the end). No code, artwork, icons or wording were copied. Where Qafl copies a
behaviour, the label and layout are our own.

## Summary

Qafl already matches 1Password on most daily paths: a global Quick Access panel, item history with
restore, large type, an edit shortcut, a collapsible sidebar, favorites and tags, and a security
dashboard. The gaps that matter most to someone moving from 1Password were in Safety Check
(no check for websites saved with `http://`) and a few keyboard and window habits.

Built in this round: **Use https** (Safety Check lists logins saved with `http://`, and the item
view offers a one-click switch to `https://`).

## Quick Access

| Behaviour | 1Password | Qafl | Verdict |
|---|---|---|---|
| Global shortcut opens a search panel over any app | Yes (Ctrl+Shift+Space) | Yes, shortcut set in Settings | Same |
| With nothing typed, shows suggestions for the app or site in front | Yes | Yes (window title match) | Same |
| With nothing typed, shows recently or most used items | Yes | Yes, "Recently used" (PR #69) | Same |
| Copy username, password, one-time code from a result | Yes, from the ⋯ menu | Yes, as chips with Ctrl+B, Ctrl+C, Ctrl+T (PR #69 only shows chips for fields the item has) | Same |
| Fill the app in front with Enter | The help page describes copying from Quick Access; filling apps is a separate Auto-Type feature | Yes, Enter types the login into the app in front | Keep ours |
| Open the item in the main app | Ctrl+Shift+O | No (Ctrl+O opens the website) | Later: one more action chip and shortcut |
| Clicking the tray icon opens Quick Access instead of the main window | Optional setting | No | Later: small, but changes tray behaviour people rely on |

## Item view and editing

| Behaviour | 1Password | Qafl | Verdict |
|---|---|---|---|
| Edit button and Ctrl+E, save with Ctrl+S | Yes | Yes | Same |
| Item history: see older versions and restore one | Yes | Yes ("Last edited" opens history, Restore this version) | Same |
| Large type for a password | Yes | Yes | Same |
| Custom fields, tags, custom icon | Yes | Yes | Same |
| Duplicate, move, favorite from the ⋯ menu | Yes | Yes | Same |
| Archive (hide an item without deleting it) | Yes | No, only Recycle Bin | Never for now: needs a new item state that KeePassXC doesn't read, which would break the "opens in KeePassXC" promise |
| Share an item with a time-limited link | Yes | No | Never: needs a server and a network call, which Qafl rules out |
| Open an item in its own window | Ctrl+O | No | Later: useful when copying from one item into a form, but needs window management for unsaved edits |

## Security dashboard (Watchtower / Safety Check)

| Check | 1Password | Qafl | Verdict |
|---|---|---|---|
| Reused, weak, breached passwords | Yes | Yes (breach check only when the user asks) | Same |
| Expired and expiring items | Yes | Yes | Same |
| Sites that offer 2FA or passkeys | Yes, with Ignore | Yes, with Ignore | Same |
| Websites saved with `http://`, with a one-click fix | Yes ("Unsecured websites") | **Built in this PR** | Now |
| Duplicate items, with "keep one" clean-up | Yes | No | Later: needs a careful merge design so no field is lost |

## Sidebar structure

| Area | 1Password | Qafl | Verdict |
|---|---|---|---|
| Account and vault switcher at the top | Yes | Yes (vault switcher) | Same |
| Favorites, tags | Yes | Yes | Same |
| Categories | Filter above the list | Sidebar section | Keep ours: one click instead of a menu |
| Security dashboard | Yes | Safety Check, with a count | Same |
| Archive and Recently deleted | Both | Recycle Bin | See Archive above |
| Collapse the sidebar | Ctrl+Shift+D | Ctrl+\ | Keep ours (Ctrl+Shift+D is unused, but Ctrl+\ is already documented in the shortcuts sheet) |

## Keyboard

| Action | 1Password | Qafl | Verdict |
|---|---|---|---|
| Copy username / password | Ctrl+C / Ctrl+Shift+C | Ctrl+B / Ctrl+C | Keep ours: matches KeePassXC, which existing users know (DESIGN.md §22) |
| Copy one-time code | Ctrl+Alt+C | Ctrl+T | Keep ours, same reason |
| New item / search / edit | Ctrl+N / Ctrl+F / Ctrl+E | Same keys, plus Ctrl+K for the command palette | Same |
| Lock (global) | Ctrl+Shift+L | Lock from the app (Ctrl+L) and on idle | Later: a global lock shortcut is a small, clear win once global shortcuts share one registry |
| Arrow keys move between list and item | Yes | Yes | Same |

## What was built

**Use https** (this PR):

- Safety Check flags a login whose website starts with `http://`, has a password, and points at a
  public host. Local and private addresses are left alone: `localhost`, `*.local`, `*.lan`,
  `*.internal`, `*.home.arpa` and IP addresses (routers, NAS boxes and printers often only speak
  http).
- These appear under the Safety Check group that already holds 2FA and passkey suggestions, now
  called **Sign-in upgrades**, so the list doesn't grow a new row for a small check.
- The item view shows **Use https** on the trailing end of the website row. One click switches the
  saved address to `https://`, keeps the old address in item history (so Restore undoes it), and
  shows a toast. It is hidden for read-only vaults and items in the Recycle Bin.
- No network call: Qafl doesn't test whether the site answers on https. Nearly every public site
  does today, and the old address is one click away in history.

## Suggested next (not built)

1. Duplicate items check with a guided "keep one" merge.
2. A global lock shortcut.
3. Optional "tray click opens Quick Access".
4. Open an item in its own window, and open the item in the main app from Quick Access.

## Sources (public pages, read 2026-12-13)

- Quick Access: https://support.1password.com/quick-access/
- Watchtower: https://support.1password.com/watchtower/
- Item history: https://support.1password.com/item-history/
- Keyboard shortcuts: https://support.1password.com/keyboard-shortcuts/
- Auto-Type on Windows: https://support.1password.com/windows-auto-type/
- Getting started on Windows: https://support.1password.com/getting-started-windows/
- Features overview: https://1password.com/product/features
