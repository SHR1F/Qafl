# Desktop audit, December 2026

Every main screen of the Windows app, checked in Light, Dark and Arabic (right to left) on `main` as of 2026-12-11. Findings are ranked by how much a user would notice them: **High** is visible on the first screen or in everyday use, **Medium** is visible on a screen people open now and then, **Low** is a detail a careful eye would catch.

How the pictures were made: the GUI tests that save screenshots (`QAFL_SHOT_DIR`) were run with the `offscreen` Qt platform on Linux (Qt 6.4, the bundled IBM Plex fonts). Windows draws text with ClearType, so letter shapes differ slightly from a real Windows screen; sizes, colours and layout are the same.

Status column: the pull request that fixes the finding, **Open** for one still to do, or **Kept** when a closer look showed the current design is right.

## Summary

| # | Finding | Rank | Where | Status |
|---|---|---|---|---|
| 1 | Switching Light/Dark leaves the top bar, list header, sidebar footer and Lock button in the old theme | High | Main window, every theme switch | #18 |
| 2 | Item view shows empty Username and Password rows | High | Item view | #19 |
| 3 | Website shows the full underlined address | High | Item view | #19 |
| 4 | Field rows have no divider between them (the card is refreshed while hidden) | High | Item view | #19 |
| 5 | Title-bar sync status is cut off mid-word | High | Title bar | #19 |
| 6 | Default size feels large; rows are taller than they need to be | High | Everywhere | #25 |
| 7 | Recycle bin icon disappears after a theme switch | Medium | Sidebar | #23 |
| 8 | "Last edited" date is cut off with "…" in the item view | Medium | Item view | #23 |
| 9 | Home lists draw a divider only under every other row | Medium | Home | #23 |
| 10 | Link buttons ("Change password", "Add one-time code") are underlined at rest, with a wide gap after the "+" | Medium | Item view | #19 |
| 11 | Dark theme: the hairlines between field rows are almost invisible | Medium | Item view (dark) | #27 |
| 12 | Safety Check: three stacked grey buttons of different widths, and "Everything looks good" said twice | Medium | Safety Check | #27 |
| 13 | Full item editor still looks like the upstream app: labels with colons, a square Tags box, a framed left menu, "•" in the title | Medium | Item editor | #29 (the "•" kept) |
| 13b | Arabic: the item editor's expiry date reads "36:27:14 2026 Dec 11" | Medium | Item editor (Arabic) | #29 |
| 14 | "Fill" uses a smaller font than "Open site" and "Edit" next to it | Medium | Item view | #27 |
| 15 | Arabic: the recent-files box reads "5أحدث ملفات", with no space | Medium | Settings › General (Arabic) | #27 |
| 16 | Password generator: "Advanced" is in a bigger font than "Close" and "Use password" | Low | Generator | #27 |
| 17 | Item header subtitle has uneven space around "·" ("alex.morgan  · cedar.example") | Low | Item view | #27 |
| 18 | Quick Access: the key badges inside "Copy password Ctrl+C" draw a second border at the end of the chip | Low | Quick Access | #30 |
| 19 | Sidebar shows a "Folders" heading with nothing under it; only "Tags" has a chevron | Low | Sidebar | Kept |
| 20 | Settings: every row label is bold, so nothing stands out | Low | Settings | #32 |
| 21 | Settings: the page scroll bar is drawn on a black strip | Medium | Settings, Vault settings | #32 |
| 22 | Six Qafl source files are over the 1,500-line limit (DESIGN.md §20) | Code health | `src/gui/qafl/` | Open |

## High

### 1. Theme switch leaves parts of the window in the old theme (fixed in #18)

After Light → Dark, the top bar, the list header and the sidebar footer stay light, and the Lock button and "…" become light-on-light, so they vanish. Going back to Light leaves the list header dark. The cause: stylesheet rules that name a widget (`#qaflCardSortBar` and others) resolve their palette colours once and cache them, and the theme switch only repolished some widgets. #18 repolishes every widget the stylesheet names, and `TestQaflThemeSwitch` checks the colours of each surface and the text contrast through Light → Dark → Light → Dark and through Match Windows.

![Light then Dark](desktop-audit-2026-12/theme-switch-to-dark.png)
![Dark then Light](desktop-audit-2026-12/theme-switch-back-to-light.png)
![Match Windows](desktop-audit-2026-12/theme-switch-match-windows.png)
![Command palette after a switch](desktop-audit-2026-12/palette-dark.png)

### 2–5. Item view: empty rows, raw address, missing dividers, cut-off sync status (fixed in #19)

- Username and Password rows showed with nothing in them. View mode now shows only fields that have a value. A login without a password gets one quiet "Add password" link (not in the Recycle Bin, not for passkey logins, not in a read-only vault).
- The website showed `https://github.com/sessions/verified-device` underlined. It now shows the domain in the accent colour; the full address is the tooltip, and Copy still copies the full address.
- The field card is often rebuilt while it is hidden, and the divider code asked "is this row visible?", which is always "no" then. Every pair of shown rows now gets exactly one hairline.
- "Synced · Google Drive · Cloud only · j…" is now shortened by whole parts ("Synced · Google Drive"), with the full text in the tooltip.

![Item view, light](desktop-audit-2026-12/item-view-light.png)
![Item view, dark](desktop-audit-2026-12/item-view-dark.png)
![Item view, Arabic](desktop-audit-2026-12/item-view-arabic.png)

### 6. Default size (fixed in #25)

New installs start on Balanced density: list rows 52px instead of 58px, with matching sidebar, field and settings rows. Text sizes stay as they are; at 125% the list title is about 17 physical pixels, close to 1Password. People who already used Qafl keep Comfortable.

![1920×1080 at 125%](desktop-audit-2026-12/default-scale-125.png)
![1920×1080 at 100%](desktop-audit-2026-12/default-scale-100.png)
![2560×1440 at 150%](desktop-audit-2026-12/default-scale-150.png)

## Medium

### 7–9. Recycle bin icon, "Last edited", Home dividers (fixed in #23)

The Recycle bin asked for the icon `user-trash`, which the Qafl theme doesn't have after a theme switch; it now uses `trash`. The disclosure button for "Last edited" was 3px too narrow for its text. Home rows drew their divider at the bottom edge, where the next row's background covered every other one.

![Home before and after](desktop-audit-2026-12/home-light.png)

### 10. Link buttons (fixed in #19)

Link buttons are now plain accent text with the underline only on hover, and the "+" sits next to its words.

### 11. Dark theme hairlines are almost invisible (fixed in #27)

`border.subtle` on the item card (`bg.elevated`) is 1.05:1 in Night teal, so the rows of the item card run together in Dark. #27 uses `border.strong` for the card's hairlines in Dark (1.32:1, close to Light's 1.28:1) and adds the pair to `contrast_check.py`.

### 12. Safety Check layout (fixed in #27)

When nothing needs attention the page says "Everything looks good" twice (subtitle and centre). The Vault protection card stacks three full grey buttons of different widths ("Backups off · Turn on", "Emergency recovery sheet", "Advanced reports"), which reads as unfinished. #27 hides the repeated line in the clean state and gives the stacked buttons one shared width.

![Safety Check](desktop-audit-2026-12/safety-check-light.png)

### 13. Full item editor (mostly fixed in #29)

The full editor (Edit › More, or Advanced) is the upstream form with Qafl colours: right-aligned labels with colons, a square Tags box next to rounded inputs, a framed left menu that Settings doesn't have, "•" between the breadcrumb parts where the rest of the app uses "·", and a Presets button whose arrow sits apart from its label. #29 removes the frame and the colons and rounds the Tags box. The "•" stays: it's a readable breadcrumb separator, and the upstream `TestGui` asserts it. The Presets arrow is still the base style's small triangle; it is drawn inside the stylesheet's button path, which a Qafl painter hook doesn't reach, so it's left for a later pass.

While checking this screen in Arabic: Qt mirrors a date edit's format in right-to-left layouts, so the expiry date read "36:27:14 2026 Dec 11". #29 keeps it one left-to-right run.

![Full editor, light](desktop-audit-2026-12/editor-full-light.png)
![Full editor, dark](desktop-audit-2026-12/editor-full-dark.png)

### 14. Fill button font (fixed in #27)

"Fill" is drawn in the 12px body font while "Open site" and "Edit" use the 13.5px button type, so the primary button looks smaller than the secondary ones. Visible in the item view pictures above.

### 15. Arabic recent-files box (fixed in #27)

The suffix translation has no leading space, so the box reads "5أحدث ملفات". It now reads "5 ملفات حديثة". A check of the whole Arabic file found 17 more strings that drop a space their English source has (" ms", " seconds", " MiB" and some CLI prompts); #27 fixes them all and adds a test so it can't come back.

![Settings General in Arabic](desktop-audit-2026-12/settings-general-ar.png)

## Low

### 16. Generator buttons (fixed in #27)

"Advanced" uses a larger font than "Close", "Use password" and the character pills beside it. It now uses the pills' type.

![Generator](desktop-audit-2026-12/generator-light.png)

### 17. Header subtitle spacing (fixed in #27)

The username and domain under the item title are two labels with a separate "·", so the space before the dot was 7px and after it 4px. Both are now the same, in both directions.

### 18. Quick Access key badges (fixed in #30)

Each action chip ends with a key badge whose border doubles up with the chip's own border. The keycaps stretched to the full chip height; #30 centres them at their own height.

![Quick Access](desktop-audit-2026-12/quick-access.png)

### 19. Sidebar headings (kept as is)

"Folders" shows even when a vault has no folders, and "Tags" is the only heading with a chevron. On a closer look both are right: the Folders heading carries the "New folder" button, which is how you make the first folder, and Tags is the only section that collapses.

### 20. Settings labels all bold (fixed in #32)

Every row title in Settings is semibold, the same weight as the section headings, so the page has no hierarchy. #32 makes row titles Medium.

![Settings Appearance](desktop-audit-2026-12/settings-appearance-light.png)

### 21. Settings scroll bar (fixed in #32)

The Settings scroll bar is a black strip. A closer look showed it is real: Qafl paints the track in the colour of the view behind it, and the Settings pages use a see-through view whose palette says black. #32 takes the colour from the first ancestor that paints a background.

## Code health

### 22. Files over 1,500 lines (open)

DESIGN.md §20 caps files at 1,500 lines. Over the limit on `main`: `QaflLayout_p.h` (2,748), `QaflCards.cpp` (2,357), `QaflShell_p.h` (about 1,785), `QaflQuickAccess.cpp` (1,699), `QaflMenus.cpp` (1,628) and `QaflVaultSettings.cpp` (1,516). Splitting them is a pure move with no behaviour change and goes in its own PRs.

## Test failures already on `main` (Linux, offscreen)

These fail before any audit change, so they are not caused by the fixes above. Most are offscreen or Linux effects; CI on Windows is the reference.

- `testqaflperf`: save-stall median over budget on the Linux cloud machine.
- `testqaflshell`: Ctrl+2 tab switching, and a crash while tearing down the main window in seven cases.
- `testqafllayout`: RTL letter tile, read-only file check when run as root, menu bar text, Fill/Open site order.
- `testqaflmenus` (mirrored graphics) and `testqaflemergencysheet` (waits for an active window).
