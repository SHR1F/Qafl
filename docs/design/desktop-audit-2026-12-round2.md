# Desktop audit, December 2026, round 2

Every screen of the Windows app, checked again after round 1 was merged, in Light, Dark and Arabic (right to left), at 100%, 125% and 150%. Two vaults were used: a generated **review vault** and an **empty vault**. Findings are ranked by how much a user would notice them:

- **High:** visible on the first screen or in everyday use.
- **Medium:** visible on a screen people open now and then.
- **Low:** a detail a careful eye would catch.

Settings has its own write-up, `docs/design/settings-inventory-2026-12.md` (D1, PR #62), so it is only summarised here.

## How the pictures were made

`tests/gui/TestQaflScreens.cpp` is a capture tool that skips unless `QAFL_SCREENS_OUT` is set. It builds two vaults in a temporary folder and never touches real data:

- **Review vault:** 640 items in 8 folders, including Arabic names, an emoji and a very long name. About 290 items have weak or reused passwords and about 50 are old. Some items have no title, no username, no password or no website. 32 have one-time codes. There are favorites.
- **Empty vault:** no items at all.

It opens each vault from its file (password `screens-fixture`), then saves every screen as `<theme>-<language>-<scale>-<vault>-<screen>.png`. That gives 324 pictures:

- **Screens:** Welcome, Unlock, Home, All items, the item view (and one with missing fields), the editor, New item, Safety Check, One-time codes, Passkeys, Favorites, the command palette, Quick Access, the ⋯ menu.
- **Settings:** every Settings page, also scrolled whole.

To run it on Windows, PowerShell:

```powershell
$env:QAFL_SCREENS_OUT = "$PWD\screens"
foreach ($t in "light","dark") { foreach ($l in "en","ar") { foreach ($s in "1","1.25","1.5") {
  $env:QAFL_SCREENS_THEME = $t; $env:QAFL_SCREENS_LANG = $l; $env:QT_SCALE_FACTOR = $s
  .\build\tests\gui\testqaflscreens.exe } } }
```

The pictures in this round were taken on Linux with the `offscreen` Qt platform (Qt 6.4, the bundled IBM Plex fonts). Windows draws text with ClearType, so letter shapes differ slightly. Sizes, colours and layout are the same. The Windows CI screenshots (`qafl-screenshots-<sha>`) could not be downloaded from the review machine this round.

Status column: the pull request that fixes the finding, **Open** for one still to do, or **Kept** when a closer look showed the current design is right.

## Summary

| # | Finding | Rank | Where | Status |
|---|---|---|---|---|
| 1 | With nothing chosen, the item pane shows the old KeePassXC folder page (General/Share tabs, "Searching: Enabled", "Autotype: Enabled") | High | Empty vault, empty Passkeys and One-time codes | #68 |
| 2 | An item with no title: an empty line in the list, the folder path as the heading of the details card, "(Untitled)" in Quick Access and the palette, two different Arabic words | High | Item list, item view, Quick Access, palette | #67 |
| 3 | Quick Access: Copy password and Copy username show for items that have neither; with nothing typed it lists whatever comes first under "Other items"; Arabic titles sit on the wrong side in the English app (and English usernames in the Arabic app) | High | Quick Access | #69 |
| 4 | Settings: about 35 options only in hidden KeePassXC tabs, rows without explanations, a duplicate High contrast picker, switches that do nothing, raw upstream Browser page | High | Settings | #62 |
| 5 | Long folder names run past the sidebar and are cut mid-letter, at the start of the name in Arabic | Medium | Sidebar | #70 |
| 6 | Safety Check says "343 items need attention" while the sidebar badge and Home say 294 | Medium | Safety Check, Home, sidebar | #72 |
| 7 | Empty Passkeys and One-time codes lists say only "No passkeys yet." with no hint of how to add one | Medium | Passkeys, One-time codes | #68 |
| 8 | Two words for the same thing: menus and dialogs say "2FA code", the sidebar, item view and editor say "one-time code" | Medium | ⋯ menu, item menu, palette, QR dialogs | #75 |
| 9 | Safety Check on an empty vault says "Everything looks good" | Low | Safety Check | #72 |
| 10 | Command palette footer offers "Ctrl C to copy password" when only actions are listed | Low | Command palette | #75 |
| 11 | Long empty-list messages run in one line across the whole list | Low | Empty lists | #68 |
| 12 | Quick Access at 150% on a small screen shows only one row and its chips | Low | Quick Access | Open (check on Windows) |
| 13 | The sidebar scroll bar thumb is a wide dark bar in Light | Low | Sidebar | Open (check on Windows) |
| 14 | Home shows "Add your name · Not now" with no question in front | — | Home | Kept |
| 15 | In Arabic the website address in the item view sits on the left, while every other value sits on the right (found later, while testing Use https) | Medium | Item view | #74 |

## Findings

### 1. The old folder page next to empty lists (High, #68)

![Folder details next to an empty list](desktop-audit-2026-12-round2/01-empty-pane-folder-details.png)

When nothing is chosen, KeePassXC shows the current folder's settings in the item pane. Qafl never restyled that page. It appears in a brand new vault, the first screen a new user sees, and whenever Passkeys or One-time codes is empty. In the Qafl themes the pane now closes, so the list's own empty state takes the width. Two or more chosen items still show the bulk actions. Classic keeps the folder page.

### 2. Items with no title (High, #67)

![The folder path as the heading](desktop-audit-2026-12-round2/02-untitled-heading-path.png)

Imported items often have no title. The details card used the folder path ("Review Vault / Personal") as the heading, so the item looked like a folder. The list left an empty line, and Quick Access and the palette said "(Untitled)", in Arabic with a different word from Home. Now every place reads "Untitled" ("بلا عنوان"), in the secondary colour in the list, with the folder path under the heading.

### 3. Quick Access (High, #69)

![Quick Access before](desktop-audit-2026-12-round2/03-quick-access-chips-and-alignment.png)

- **Copy chips:** an item with only a one-time code offered Copy password and Copy username, which copied nothing. Chips now follow the fields the item has.
- **Nothing typed:** with no match for the window, the list was simply the first 8 items in the vault, under "Other items". It is now the 8 items used most recently, under "Recently used".
- **Mixed scripts:** QLabel follows each text's own direction, so an Arabic title sat on the right of an English row, and an English username sat on the left of an Arabic row. Titles and usernames now line up with the row.
- **From the brief:** the 10,000-item speed test takes three rounds of samples, with the 8 ms budget unchanged. Its log line no longer prints a literal "%.3f" on Windows.

### 4. Settings (High, #62)

See `docs/design/settings-inventory-2026-12.md` for all 127 controls and the new page map in `DESIGN.md` §17.1.

### 5. Long folder names in the sidebar (Medium, #70)

![Long folder name cut off](desktop-audit-2026-12-round2/05-sidebar-folder-name-cut.png)

The folder column was set to stretch and also to "stretch last section". With both, Qt keeps the column as wide as the longest name once a vault is opened from its file. Turning the second off makes names end in "…" inside the sidebar, in both directions.

### 6. Safety Check counts disagree (Medium, #72)

![343 on the page, 294 in the sidebar](desktop-audit-2026-12-round2/04-safety-count-mismatch.png)

The sidebar badge and Home count items with weak or reused passwords (294). The Safety Check heading counts every item with any finding, old passwords and missing 2FA included (343). Both numbers are right, but side by side they read as a mistake. Suggested fix: the heading leads with the same number as the badge ("294 items worth fixing"), with the rest as a second line ("49 more to review").

### 7. Empty Passkeys and One-time codes (Medium, #68)

These lists said only "No passkeys yet." / "No one-time codes yet." They now say how to add one: open a login and choose Add one-time code, or let the Qafl browser extension save a passkey when a site offers to make one.

### 8. "2FA code" and "one-time code" (Medium, #75)

The sidebar, item view, Home and editor say "one-time code". The ⋯ menu, the item menu, the palette's attach command and the QR dialogs say "2FA code" ("Copy 2FA code", "Show 2FA code", "Scan 2FA QR code…"). That is two names for one thing. Suggested fix: use "one-time code" everywhere. Keep "2FA" only in the editor's field label ("One-time code (2FA)"), where it explains the term.

### 9. Safety Check on an empty vault (Low, #72)

![Everything looks good with nothing to check](desktop-audit-2026-12-round2/07-safety-empty-vault.png)

With no items, Safety Check shows a green tick and "Everything looks good". Suggested text: "Nothing to check yet. Add a login and Safety Check will look at it."

### 10. Command palette footer (Low, #75)

![Palette footer](desktop-audit-2026-12-round2/09-palette-footer.png)

The footer says "Ctrl C to copy password" when the list holds only actions (an empty vault, or a search that matches only commands). It should say that only when an item row is in the list.

### 11. Empty-list messages in one line (Low, #68)

Longer empty messages ran across the whole list. They now wrap at 440 px.

### 12. Quick Access at 150% on a small screen (Low, check on Windows)

In the capture tool the virtual screen is 800×600, so at 150% the panel is capped by the screen height and shows one result. A 1366×768 laptop at 150% has a little more room (911×512 usable). Worth checking on a real small laptop: if it shows fewer than three results, the panel should drop the chips' row gap and the footer before it drops results.

### 13. Sidebar scroll bar in Light (Low, check on Windows)

The sidebar's scroll bar thumb draws as a wide, dark taupe bar next to the folder names. It is the slim style from round 1, but in Light it is the darkest thing in the sidebar. It needs a look on Windows, where the scroll bar style can differ, before changing the token.

### 14. Home name prompt (Kept)

Home shows "Add your name · Not now" under the greeting with no question in front. Round 1 made this one quiet line on purpose, so it doesn't push the Safety card down. Kept.

### 15. Website address on the wrong side in Arabic (Medium, #74)

The address is wrapped so it reads left to right, and the label then lined it up by the address's own direction. In Arabic it sat on the left of its row while the username and password sat on the right. It now lines up with the reading side, like every other value.

## What was checked and looks right

- **Scaling:** at 125% and 150% the main window, Settings, Welcome and Unlock scale cleanly. No clipped buttons or overlapping text were found in those screens.
- **Arabic:** Arabic mirrors correctly on every screen. Numbers, shortcuts, website addresses and passwords stay left to right.
- **Empty vault:** Home, Welcome and Unlock read well with an empty vault.
- **Command palette:** Arabic titles are placed correctly in both directions.
- **Logo:** after #47, the logo shows in Quick Access, the vault switcher, About, Welcome and Unlock.
