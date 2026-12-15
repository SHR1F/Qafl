# Qafl polish guide (December 2026)

This guide applies on top of `redesign-spec-2026-12.md`. The spec says **what** each screen contains. This guide says **how it should feel**: the small details that make an app look expensive and smooth.

The rules come from studying polished apps in several categories, not only password managers:
- Revolut (Android, finance)
- Wise (Android, finance)
- Linear (web and iOS, productivity)
- 1Password (all platforms)

We keep Qafl's own structure, colours, icons and words, and we copy nothing. If a rule here conflicts with an owner decision (for example, Android tabs are **Vault · Codes · Safety · Settings**), the owner decision wins.

References used (Inspicado):
- Revolut home `440cc2f0`
- Revolut sign-in `553c97a4`
- Wise picker `048ece58`
- Wise success `b344825e`
- Linear iOS filter sheet `2f215b52`
- Linear web list `3f36e39e`
- Linear web settings page `ad480a4a`
- 1Password R1–R11, as in the spec

---

## A. Twelve rules for every platform

1. **Content sits on a surface, and the surface sits on a canvas.**
   - The window or screen background is the soft grey `bg.window`.
   - Content lives in white `bg.surface` panels with large radii: 16 px on Android cards, 12 px for the desktop content panel, 12 px for extension popups.
   - This two-layer look is the main reason Revolut and Linear look calm. A flat screen with lines everywhere looks cheap.

2. **Few dividers.** Separate things with space first (16–24 px).
   - Inside a grouped card, use hairlines: 1 px at about 8% black, inset from the leading edge to line up with the text, not the icon.
   - Never draw a divider above the first row or below the last row of a card.

3. **One big title per screen.**
   - Android: 28–32 sp, bold, left-aligned.
   - Desktop pages (Settings, Safety): 24 px semibold, followed by a one-line description in secondary text.
   - Everything below the title is at least two steps smaller.
   - The gap between the title and the first content is larger than the gaps between pieces of content.

4. **Two text colours do most of the work:** primary text, and secondary text at about 60% strength.
   - Use the accent colour only for things you can act on: links, the active tab, the primary button, and selection.
   - Status colours (danger, warning) are only for status.

5. **Tinted icon chips.** Leading icons sit in a circle or rounded square tinted at about 12% of a colour, with the icon in the full colour.
   - Item tiles: 40 px on Android, 32 px on desktop.
   - Settings rows: 32 px circles.
   - Letter tiles use a fixed palette of 8 soft tints, chosen by hashing the item title so the same item always gets the same colour.

6. **Pill shapes for search fields, segmented filters and primary buttons on mobile.**
   - Primary button: full-width pill, 52 dp tall.
   - Secondary button: a white or surface pill with a hairline border.
   - Selected segment: a white pill on a grey track. No underline tabs.

7. **Make status part of the thing it describes.**
   - A small badge on the corner of an avatar or tile, such as a "two-step code" clock or a weak-password dot.
   - A small dot before a title for "new" or "changed".
   - Never use a separate column of icons for status.

8. **Grouped list headers show a count and can collapse,** for example "Favourites · 9 ⌄".
   - The header is secondary text, semibold, 13 px.
   - Its trailing side holds one quiet action (`…` or "See all").
   - "See all" is a centred text link at the bottom of a card, not a button.

9. **Bulk selection uses a floating action bar:** a pill at the bottom centre with "3 selected · Move · Delete · ✕".
   - It replaces toolbars that only appear when items are selected.
   - Use it on desktop and Android multi-select.

10. **Sheets and menus are soft and quick.**
    - Bottom sheets: 28 dp top radius, a grabber of 32×4 dp, a search pill at the top when there are more than 7 options, and options grouped in an inset rounded container.
    - Desktop menus: 8 px radius, 4 px inner padding, rows 32 px tall with a 6 px radius hover highlight, a 16 px icon, the shortcut right-aligned in secondary text, and destructive items last and in danger colour.

11. **Every state is designed:**
    - **Loading:** a skeleton made of the real row shapes, not a spinner on a blank screen.
    - **Empty:** an icon, one-line title, one-line helper and one primary action.
    - **Error:** an inline message right under the thing that failed, never a modal unless data is at risk.
    - **Success:** a short toast with an Undo option when it can be undone.

12. **Numbers and codes look engineered.**
    - Use tabular figures everywhere numbers change: counts, timers, one-time codes, the score.
    - Show one-time codes as `482 913`, two groups with a thin gap, medium weight and wider letter spacing.
    - Animate a countdown ring smoothly. Do not redraw it once per second in steps.

## B. Motion and feel (all platforms)

| What | Duration | Curve |
|---|---|---|
| Press feedback (scale to 0.97, or tint) | 90 ms | standard |
| Hover highlight in | 80 ms; out 120 ms | linear |
| Sheet or dialog in | 240 ms | emphasized decelerate; out 180 ms accelerate |
| Screen push (Android) | 280 ms shared-axis X | |
| Desktop page swap | 150 ms crossfade, no slide | |
| List item insert or remove | 200 ms height + fade | |
| Copy confirmation | the icon morphs to a check for 1.2 s, then returns | |
| Score ring | 600 ms sweep on first show only | |

- Never animate on every data refresh.
- Reduced motion turns all of these into instant changes or 80 ms fades.
- Android haptics:
  - a light tick on copy, on toggling a switch, and when a swipe action passes its threshold
  - a reject pattern on a wrong password

## C. Android (Compose)

**Vault tab top**
- The large title "Vault", then the trailing actions: a round 40 dp button for Customise and the vault avatar.
- Then the search pill, 52 dp tall, on a `surfaceContainerHigh` fill.
- Then the section cards on the grey canvas: Safety summary, Favourites, Recently used.
- Then the full list, grouped by letter, inside the same card styling.

**Item rows**
- 64 dp tall with a 40 dp tinted tile.
- Two lines: the title in 16 sp medium, the username in 14 sp secondary.
- The trailing side is empty by default. A swipe from the end reveals Copy password, with a teal background and an icon that scales up past the threshold.

**Quick actions on Item detail**
- A row of 3–4 round 56 dp tinted buttons with labels under them, in the style of Revolut's Add money and Exchange buttons: **Copy password · Copy username · Open website · Share code**.
- This replaces scattered icon buttons.

**Codes tab**
- One card per account: a tile, the account name in secondary text, a big code (28 sp, tabular), and a 28 dp countdown ring at the trailing side.
- Tapping copies the code with a haptic tick and a check morph.
- In the last 5 s the ring and the code turn warning colour and the next code fades in. The next code is never shown early.

**Unlock screen**
- A big left-aligned "Unlock Qafl" with the vault name under it.
- A pill field with a clear (×) button.
- A full-width pill primary button with a soft accent shadow. This is the only place Android uses a coloured shadow.
- "Use fingerprint" as a secondary pill under an "or" divider.

**Pickers (category, sort, folder)**
- A full-screen sheet with a big title, a close button in a tinted circle, and the search icon at the top right.
- Rows with a 44 dp tinted icon circle and a radio at the trailing side. 24 dp vertical rhythm, no dividers.

**Settings**
- Grouped rounded cards on the canvas.
- Each row has a 32 dp tinted icon circle, a title, an optional one-line description, and the trailing control or value plus a chevron.
- Section headers in secondary text sit above each card, not inside it.

**Bottom navigation**
- 4 items, each with an icon and a label.
- The active item gets a tinted pill (64×32 dp) behind its icon, and its icon becomes the filled version.
- The bar uses `surfaceContainer`, with no top divider.

**Edge to edge**
- Content draws under the system bars.
- The title bar collapses as the list scrolls: the large title shrinks into a 22 sp top bar, and a hairline appears only once content scrolls under it.

## D. Windows desktop (Qt)

**Inset content panel**
- The window background is `bg.window`.
- The list and detail area is one white panel with a 12 px radius, inset 8 px from the sidebar and the window edges.
- The sidebar sits directly on the grey with no border.
- Draw it with a QFrame and a stylesheet radius, not with shadows.

**Sidebar**
- 14 px text, 16 px outline icons, 32 px rows, a 6 px radius hover and selected fill.
- Section labels ("Categories ⌄", "Tags ⌄") in 12 px secondary semibold. Clicking a label collapses its section.
- Counts are right-aligned, tabular and in secondary text.

**List**
- Group headers on a faint tinted band with a ⌄ chevron, the name and a count. Clicking collapses the group.
- Rows 56 px tall with a 32 px tile, the title in 14 px medium and the username in 13 px secondary.
- On hover, a 6 px radius fill appears and one quiet trailing icon shows (copy password).
- The selected row gets the accent-selected fill plus a 3 px leading bar.

**Filter chips** above the list: "All items · Favourites · Weak · Has code", shown as pills. The selected chip is a white pill with a hairline border.

**Detail**
- Centred in the panel, at most 720 px wide.
- Fields sit in one bordered rounded card: label above the value, actions shown on row hover (Copy, Show, Open), and hairlines between fields.
- A row of 3–4 quick-action buttons under the title.

**Multi-select** with Ctrl or Shift brings up the floating bottom-centre pill bar described in rule 9.

**Settings page** (Linear-style)
- A centred column at most 720 px wide.
- Page title plus a one-line description.
- Each section has a heading and a one-line explanation, then a bordered rounded card with rows: label and description on the left, control on the right, hairlines between rows.
- A settings search sits at the top of the settings sidebar.

**Menus** follow rule 10. **Ctrl K** opens a palette 560 px wide, 20% from the top, with a search field 44 px tall, grouped results, and the shortcut for each command on the right.

**Footer**
- A quiet 28 px status strip: "Saved · 2 min ago", the sync state, and a round "?" button that opens the shortcuts sheet.

## E. Browser extension

- The popup is 360 px wide, with a soft shadow `0 12px 32px -12px rgba(14,40,32,.35)` and a 1 px ring.
- The in-field menu uses the same card, attached 6 px under the field.
- Rows are 52 px tall with a 36 px tinted tile, the title in 14.5 px semibold and the username in 13 px secondary.
- The row that will be filled has a tinted fill, a 3 px leading bar, and a right-aligned hint: "Fill ↵".
- Section labels are 12 px secondary uppercase with 0.3 px tracking, for example "FOR EXAMPLE.COM" and "RECENT".
- Footer actions sit as two halves of one bar ("Open Qafl" | "Use another account") separated by a hairline.
- Options page:
  - centred, at most 640 px wide
  - Linear-style settings cards (section D)
  - toggles are 38×22 px switches in the accent colour
- Every interactive element gets a 2 px accent focus ring with a 2 px offset, visible only for keyboard focus (`:focus-visible`).

## F. Quality bar (reviewer checklist)

A screen is done only when every answer is yes:
1. Is there exactly one big title, and does the spacing get larger around more important things?
2. Does every colour come from a token? No new hex values in screen code.
3. Is the accent used only for things you can act on and for selection?
4. Are loading, empty, error and success all designed?
5. Do numbers and codes use tabular figures, with codes grouped?
6. Do press, hover and focus states all exist? Is the focus ring visible with the keyboard?
7. Is it right in dark mode, in Arabic RTL (mirrored, with Latin digits kept in codes), and at 200% text size (Android) or 150% scaling (Windows)?
8. Do motion timings follow section B, and does reduced motion work?
9. Does it scroll at 60 fps with 640 items?
