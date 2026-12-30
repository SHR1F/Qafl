# Qafl Design System & Redesign Plan

> Status: **v2.0** (2026-12-29). The third design, "the door", being built on the branch `redesign/v3` for all three apps. **§23 holds the rules the apps share, and it wins wherever an older section says otherwise.**
> Qafl (قفل, Arabic for "lock") is an unofficial, AI-assisted UI redesign fork of [KeePassXC](https://keepassxc.org).
> Scope: the **UI layer only** (`src/gui/**`, `share/icons/**`, stylesheets, `.ui` layouts).
> Crypto, file format, keys, database logic and browser integration are **off-limits**.

**Changes in v2.0:** a new logo geometry with a locked state (§13); Qafl's own fonts for everyone who never chose one (§3); the logo in the window is the lock button and shows short messages (§14, §17, §23); grouped rows instead of bordered cards, the bolt-shaped main button, softer control shapes (§4, §5); warmer warning and danger colours, one step more contrast between surfaces (§18); octagon letter tiles everywhere (§18); Settings in eight pages with sentences, and Vault settings in three (§17.1, §17.2); every small window and question on one sheet (§17.3).

**Changes in v1.2:** Settings regrouped by what people look for (§17.1). Every option that only lived in the hidden KeePassXC tabs now has a row on the page where people expect it; the Advanced page lists the rare options as normal rows instead of opening old tabs; Browser & passkeys is a real Qafl page; every row has one plain sentence under its title; High contrast is picked only in Appearance › Theme; options that did nothing in Qafl (classic toolbar, "show notifications", the KeePassHTTP migration prompt, the tray icon colour on Windows and macOS) are no longer shown. Config keys are unchanged, and `TestQaflSettingsAudit` checks that every control saves, survives a reopen and a restart, and that old settings files still load.

**Changes in v1.1:** the December 2026 desktop audit (`docs/design/desktop-audit-2026-12.md`). New installs start on **Balanced** density (list rows 52px, sidebar rows 32px, field rows 48px, settings rows 50px), between Comfortable and Compact; anyone who already used Qafl keeps their size (§4, §16). The item view shows only fields that have a value, with one quiet "Add password" link for a login without one; the website shows its domain in the accent color with the full address on hover; link buttons are underlined only on hover; every pair of shown field rows has one hairline; the title-bar sync status keeps whole parts and puts the full text in a tooltip (§5). Switching Light/Dark restyles every surface the stylesheet names (top bar, list header), so nothing keeps the old theme (§7). In Dark, item card hairlines use `border.strong`, because `border.subtle` is almost the card colour there (§2). The full item editor drops the colons after its labels and its framed menu, like Settings, and dates stay left-to-right in Arabic (§5, §8).

**Changes in v1.0:** describes the app as it ships rather than as planned. Adds the 2.0 code layout (feature screens in `src/gui/qafl/<area>/`, the design system alone in `src/gui/styles/qafl/`, no file over 1,500 lines) (§20), speed budgets enforced by tests (§21), and the keyboard-first rules (§22). §11 and §12 point to the new folders.

**Motion (2026-12-30):** immediate control and page feedback; the few moments that move are the lock's own parts, pins, bolt and door (§14).

**Changes in v0.8.3:** batch 5 approved; batch 6 (search radius, menus, cooler dark warning banner); legacy icons = option D (outline + classic switch); RTL tree elision note.

**Changes in v0.8.2:** batch 4 (Lucide icon theme) built and approved; owner's icon fixes (batch 4b): `trash` → Lucide trash, `dialog-error` → `circle-alert` ("!", not "×"), `password-generator` → `dice-5`, `preferences-other` → `settings-2`; new `icon.disabled` token so disabled light-theme icons look disabled, not missing; Phase 2 note on the legacy KeePass icons.

**Changes in v0.8.1:** owner's guardrails for motion and setup (§11, §14, §15) with a test that locks new-vault defaults to upstream; batch 1 review fixes (stronger selected rows with an accent bar, tag chip color, generator toggles = `accent.subtle` + accent border); Qafl paints buttons in C++, so upstream `QPushButton` stylesheet rules are skipped while a Qafl theme is on (§5, §12).

**Changes in v0.8:** new product goals from the owner: **motion everywhere** (§14) and **effortless setup** (§15). Phase 0.5 done; Phase 1 batch 1 (color tokens) built.

**Changes in v0.7:** logo chosen (ق app icon with a 16px-grid small master, padlock tray icon, hand-drawn wordmark) and a Windows .ico (§13).

**Changes in v0.6:** all builds run on GitHub Actions (the local vcpkg + Qt build needed ~66 GB); CI publishes test-build zips and light/dark/RTL screenshots; a fast local MSYS2 loop is planned before Phase 1 (§10, Phase 0.5); CI font check (§3).

**Changes in v0.5.1:** HIBP → cloud-alert, lock-question → custom lock with "?" (shield de-duplication).

**Changes in v0.5:** icon set approved; passkey = custom shield + key; two-tone `lock-open-alert` with a new `warning.icon` token (`#B87500`, 3:1 graphic contrast); stroke 1.75/1.5 confirmed.

**Changes in v0.4:** icon sheet approved with 6 fixes (key/lock icons made distinct, two custom icons, cloud-sync, lightbulb); size-dependent stroke (1.75px at 16px); coexistence decisions approved; no browser-settings warning.

**Changes in v0.3:** Lucide pinned (1.82.0) and isolated as its own icon theme; KeePassXC/Qafl coexistence plan (Phase 5); security track is now auto-alert plus "as fast as possible" (no fixed SLA); fork-isolation rules for C++ styling (§12).

**Changes in v0.2:** every contrast pair is now verified by script (§2.4) and the failing colors were fixed; Qt stylesheet limits and fallbacks are listed (§9); a dark-accent A/B choice was added; there's an icon contact sheet gate; a fast-track for upstream security releases; RTL/Arabic checks; "before" screenshots; GUI tests are required; and the name is now Qafl.

---

## 1. Design principles

0. **Delight, then get out of the way.** People should be impressed the first time they use Qafl and never slowed down after that: immediate feedback on everyday interactions (§14), a setup that takes under a minute (§15), and nothing that ever hides or delays a secret.
1. **Calm by default.** Neutral surfaces, one accent color, few borders. Color is used to say something (selected, primary action, warning), never just to decorate.
2. **Trust through clarity.** A password manager must look precise. Aligned edges, a consistent 4px grid, no visual noise around secrets.
3. **At home on Windows 11.** Its own face, but Windows' own habits: standard shortcuts and title bar, a real dark mode, and the Windows light/dark setting is followed automatically.
4. **Balanced density.** Two-line rows with calm, even spacing (Balanced is the default): easy to scan, still efficient for vaults with thousands of entries.
5. **Accessible and bidirectional.** WCAG 2.1 AA contrast (script-verified), visible keyboard focus everywhere, Windows High Contrast still goes to "classic" mode, and every screen works mirrored right-to-left (Arabic).
6. **One word for one thing.** The six-digit code from an authenticator is a **one-time code** everywhere (sidebar, menus, palette, toasts, Safety Check; Arabic «رمز لمرة واحدة»). "2FA" names the sign-in method ("2FA Directory", "logins without 2FA", "2FA QR code"), never the code itself.

Inspiration (the feel, not copied): 1Password/Bitwarden (vault layout), Linear/Raycast (calm surfaces, quiet chrome), Windows 11 inbox apps (native metrics).

---

## 2. Color tokens

Tokens are named by *role*. **The source of truth is [`docs/design/contrast_check.py`](docs/design/contrast_check.py)**; the tables below mirror it. Each theme maps tokens to Qt `QPalette` roles (in `LightStyle.cpp` / `DarkStyle.cpp`) and to `.qss` values.

### 2.1 Neutrals

| Token | Light | Dark | Used for | Qt role |
|---|---|---|---|---|
| `bg.window` | `#F6F7F7` | `#151719` | App background, sidebar | `Window` |
| `bg.surface` | `#FFFFFF` | `#1C1F21` | Lists, inputs, cards | `Base` |
| `bg.surface-alt` | `#F9FAFA` | `#1F2224` | Alternating rows (very subtle) | `AlternateBase` |
| `bg.elevated` | `#FFFFFF` | `#24282B` | Menus, popups, tooltips | (qss) |
| `bg.control` | `#F0F2F3` | `#262A2D` | Secondary buttons | `Button` |
| `bg.control-hover` | `#E7EAEC` | `#2E3337` | Hovered secondary button / row | `Midlight` |
| `border.subtle` | `#E4E7E9` | `#2A2F32` | Dividers (decorative) | `Mid` |
| `border.strong` | `#CDD2D6` | `#3A4044` | Card/container outlines (decorative) | `Dark` |
| `border.input` | `#80898F` | `#6C747A` | **Input, checkbox, radio boundaries** (≥3:1) | (style) |
| `text.primary` | `#1A1D1F` | `#E7E9EA` | Body text | `WindowText`, `Text` |
| `text.secondary` | `#596167` | `#9CA4A9` | Labels, metadata | (qss) |
| `text.placeholder` | `#687076` | `#8A9297` | Placeholders | `PlaceholderText` |
| `text.disabled` | `#B3B9BE` | `#4F565B` | Disabled text (WCAG-exempt) | Disabled `Text` |
| `icon.disabled` | `#9AA1A7` | `#4F565B` | Disabled icons (WCAG-exempt; 2.44:1 light, 2.41:1 dark on `bg.window`) | Disabled icons via `Icons.cpp` |

### 2.2 Accent: teal-emerald

| Token | Light | Dark | Used for |
|---|---|---|---|
| `accent.default` | `#0B7F63` | `#3FBF94` | Primary button, focus ring, links, checked controls |
| `accent.hover` | `#096B54` | `#5CCFA8` | Hover on primary |
| `accent.on` | `#FFFFFF` | `#04261C` | Text/icons on accent fill |
| `accent.subtle` | `#E3F3EE` | `#173A31` | Selected list row background |
| `accent.subtle-text` | `#075A46` | `#A7F0D6` | Text on a selected row |

**Dark accent: B ("soft", `#3FBF94`), chosen 2026-11-27** from side-by-side screenshots (A was the brighter `#2DD4A0`).
Selected rows use the **subtle** accent (calm), not a full-strength fill.

### 2.3 Status colors (replace `StateColorPalette`)

| Token | Light | Dark |
|---|---|---|
| `danger` | `#C23434` | `#F47C7C` |
| `warning` | `#8F5B00` | `#F2C14E` |
| `warning.icon` | `#B87500` | `#F2C14E` |
| `info` | `#1F6FB2` | `#6CB2F0` |
| `success` | = `accent.default` | = `accent.default` |
| Banner bg (error / warn / info) | `#FBEAEA` / `#FBF2DE` / `#E6F0F9` | `#3A1F20` / `#3B2A14` / `#1A2C3D` |

`warning.icon` is for **filled graphics only** (icon badges). It needs 3:1 (SC 1.4.11), not the 4.5:1 for text. `#8F5B00` (the text color) looked dark brown on a small badge and didn't read as a warning. `#B87500` measures 3.11–3.76:1 on every light surface, including hover.

Password-health colors (Critical → Excellent) keep their meaning and are only used as bar/badge fills next to a text label (color is never the only signal): `#C23434`, `#D9822B`, `#D8B000`, `#4C9F70`, `#0B7F63` (dark: lightened ~20%).

### 2.4 Contrast verification

Run `python docs/design/contrast_check.py`. It exits non-zero on any failure and **runs before every phase commit**.

- Text pairs need **4.5:1** (SC 1.4.3). Control boundaries, focus rings and meaningful icons need **3:1** (SC 1.4.11).
- Disabled text and decorative dividers are exempt and reported as "info" only.
- **Current result: 151/151 required pairs pass** (light, dark-A, dark-B).

Fixes made by the script run (v0.1 → v0.2):

| Pair | v0.1 | Ratio | v0.2 | Ratio |
|---|---|---|---|---|
| Light placeholder on white | `#868E94` | 3.33 ❌ | `#687076` | 5.04 ✅ |
| Light placeholder on window | `#868E94` | 3.10 ❌ | `#687076` | 4.69 ✅ |
| Dark placeholder on surface | `#6F777C` | 3.63 ❌ | `#8A9297` | 5.24 ✅ |
| Light danger on error banner | `#C93B3B` | 4.33 ❌ | `#C23434` | 4.71 ✅ |
| Light warning on white / banner | `#A86A00` | 4.44 / 3.99 ❌ | `#8F5B00` | 5.73 / 5.15 ✅ |
| Light input boundary on white | `#CDD2D6` | 1.52 ❌ | new `border.input` `#80898F` | 3.56 ✅ |
| Dark input boundary on surface | `#3A4044` | 1.58 ❌ | new `border.input` `#6C747A` | 3.49 ✅ |
| Accent claims in v0.1 | "5.0" / "9.6" | n/a | measured | 4.96 ✅ / 8.50 ✅ |

---

## 3. Typography

- **Font (v2.0): Qafl's own set**, the same files in all three apps, built by `docs/design/build_fonts.py` from open fonts (all OFL 1.1, licence next to the files in `share/fonts/qafl`):

  | Family | Built from | Used for |
  |---|---|---|
  | Qafl UI | Figtree 400 / 500 / 600 | The interface, Latin |
  | Qafl Arabic | Vazirmatn 400 / 500 / 600, Arabic letters only | The interface, Arabic |
  | Qafl Display | Readex Pro 500 / 600 | Titles in both languages: item, page, dialog and vault names |
  | Qafl Code | Atkinson Hyperlegible Mono 400 / 500 / 600 | Passwords, one-time codes, card numbers, keys |

  Why these: Latin and Arabic sit at one height with one line height, 0 and O or 1, l and I cannot be confused, and the set is about half the size of the one it replaces.
- **Default:** the Qafl set for everyone who never chose a font. Someone who chose "System font" keeps it, and the setting stays in Settings › Advanced.
- **Secrets, codes, card numbers and dates always read left to right**, also inside Arabic, and always use Qafl Code (dates use the UI font).
- **CI font note:** GitHub's runner is Windows Server, which may not have Segoe UI Variable. The screenshot script logs which fonts are installed and which font Qt actually used. If CI falls back, decide whether to accept that for CI (regression/before-after only) and do the real visual review on a Windows 11 PC.
- The user's existing "font size" setting keeps working (`Application::applyFontSize`). All sizes below are relative to the base.

| Style | Size | Weight | Use |
|---|---|---|---|
| Caption | base − 1pt | Regular | Metadata, timestamps, hints |
| Body | base (10pt ≈ 13px) | Regular | Default text |
| Body strong | base | Semibold (600) | Entry titles in list, field labels |
| Subtitle | base + 1pt | Semibold | Section headers, group box titles |
| Title | base + 4pt | Semibold | Dialog/page titles |
| Display | base + 10pt | Semibold | Unlock screen and welcome screen headline |
| Mono | Qafl Code (Cascadia Mono / Consolas with the system font), base | Regular | Passwords, TOTP codes (always LTR, even in RTL layouts) |

---

## 4. Spacing, size and shape

- **Grid:** 4px. Allowed spacing values: `4, 8, 12, 16, 24, 32`.
- **Control height:** 34px (buttons, inputs, combo boxes), 38px for the search field. Compact controls: 28px.
- **Row heights by density (v1.1):**

  | Row | Compact | Balanced (default) | Comfortable |
  |---|---|---|---|
  | Item list (two lines) | 42 | 52 | 58 |
  | Sidebar | 28 | 32 | 34 |
  | Item view field | 44 | 48 | 52 |
  | Settings row | 44 | 50 | 56 |

  New installs get Balanced; an existing install with no saved density keeps Comfortable (`Appearance/DefaultsVersion` in `qafl.ini` records that this was decided once).
- **Radius:** `6px` small (checkbox), **`10px` controls**, **`14px` containers** (groups, dialogs, menus, notes), `5px` between the rows of one group. Tags are pill-shaped. **The bolt** has 9px corners where it starts and 20px where it ends, and mirrors in RTL.
- **Borders:** only around a field you type into (`border.input`) and around things that float (menus, dialogs). Groups, notes, buttons and sheets have none; High contrast gives them all one.
- **Groups:** rows that belong together sit on `bg.surface-alt` and are cut apart by a 2px gap. No divider lines. In Dark the gap shows the window colour, because the surface is too close to the rows. Code: `RowGroup` and `RowGap` in `QaflRows.h`.
- **Focus:** 2px `accent.default` ring drawn *inside* the control's bounds with a 1px surface-colored gap (see §9 for why).
- **Elevation:** no drop shadows inside the window. Elevation = `bg.elevated` + border.
- **Direction:** use logical sides (leading/trailing), never hard-coded left/right, so layouts mirror correctly in RTL.

---

## 5. Components

| Component | Spec |
|---|---|
| **Primary button** | The bolt: `accent.default` fill, `accent.on` text, 34px tall, 9px corners at the start and 20px at the end. Hover `accent.hover`. **One per screen**, and it is the only filled green on it. |
| **Secondary button** | `bg.control` fill, no border, 10px radius, `text.primary`. Hover `bg.control-hover`. |
| **Ghost / tool button** | Transparent; hover `bg.control-hover`; checked = `accent.subtle` + accent icon. |
| **Toggle button** (e.g. generator A-Z / a-z / 0-9) | Off = secondary button. On = `accent.subtle` fill, 1px `accent.default` border, `accent.subtle-text` label (not a full accent fill: calm, not neon). |
| **Tag chip** | `chip.bg` fill (light `#D6EEE6`, dark `#1B4438`), `text.primary` text. |
| **Text input** | `bg.surface`, 1px `border.input`, 10px radius, 34px tall, 8px leading padding. Focus = accent ring. Error = `danger` border. |
| **Password field** | Same as input + mono font + inline reveal / generate icon buttons. |
| **Checkbox / radio** | 16px, `border.input` outline, 4px radius (radio round). Checked = accent fill + `accent.on` check. |
| **Combo box / spin box** | Same metrics as input; chevron in `text.secondary`. |
| **Tabs** | Flat underline: selected = `text.primary` + 2px accent underline. |
| **Lists / tables** | No grid lines, no outer frame on main views, 32px rows, hover `bg.control-hover`, selected `accent.selected` (light `#C8E7DC`, dark `#173A31`) + `text.primary`, plus a 3px `accent.default` bar on the leading edge (left, or right in RTL). Header: caption, `text.secondary`, bottom border only. |
| **Sidebar** | `bg.window` background. The place you are in is a soft `accent.subtle` strip, flush with the window's edge and round where it ends, with its label in bold. Places and folders share one drawing (`Painter::drawPlace`). |
| **Switch** | 40×24px, no outline when on. |
| **Notes and banners** | Tinted by meaning (`banner.*`), 14px radius, no outline, an icon and words. |
| **Menus / popups** | `bg.elevated`, 14px radius (see §9), 1px `border.subtle`, 28px items, 6px item highlight. |
| **Tooltips** | `bg.elevated` (dark `#2E3337`), `text.primary`, 6px radius. |
| **Message banners** (`KMessageWidget`) | Status-tinted bg, 8px radius, icon + text. |
| **Scrollbars** | Slim, no arrows, rounded thumb (see §9). |
| **Toolbar** | Flat, icon-only, 32px buttons, groups split by 8px space. |
| **Search box** | Filled with `bg.control`, no outline at rest, 12px radius, 38px tall, leading search icon. |
| **Progress / strength bar** | 4px tall, rounded, status colors + text label. |
| **Item with no title** | Reads "Untitled" everywhere (item list in `text.secondary`, details card heading with its folder path underneath, Home, Quick Access, command palette). The folder path is never used as the heading. |
| **Item pane with nothing chosen** | Closes, so the list (and its empty state) takes the width. The KeePassXC folder details page is a Classic-theme view only. Empty-list messages say what goes there and how to add it, wrapped at 440px. |
| **Fix link in a field row** | Small `accent.subtle-text` caption-size link on the trailing end of the value, before the copy button (e.g. **Use https** on a website saved with `http://`). Only shown when the fix is safe and the vault is editable; one click makes the change, keeps the old value in item history and shows a toast. |

---

## 6. Icons

- **Style:** thin outline, 24×24 grid, round caps and joins, **[Lucide](https://lucide.dev)** (ISC license, GPL-compatible).
- **Stroke depends on size (approved):** **1.75px for icons ≤16px**, **1.5px for ≥20px**. Tested at 100% scaling (1× render, `docs/design/icons-stroke-test-1x-zoom3.png`): at 16px, 1.5px lines fall between pixels and look gray and faint, especially in dark mode. 1.75px is crisp and still light. 2px is too heavy for the calm style. Implementation: two folders in the `qafl` icon theme, `16x16/actions` (1.75px) and `scalable/actions` (1.5px), so Qt's icon loader picks by size and `Icons.cpp` needs no extra code. Confirmed in the real app (batch 4) and by `testqaflicons`, which checks that 16px loads the 1.75px file and 24px the 1.5px file.
- **Color:** recolored at runtime by `Icons.cpp`, so one SVG set serves both themes. On a **selected row** icons use `text.primary` (like the row text), not upstream's `HighlightedText`: our selection is a soft tint, and `accent.on` (white in light) vanished on it. Measured on the selected demo row: 12.8:1 light, 10.2:1 dark.
- **Build:** `python docs/design/build_qafl_icons.py <extracted lucide-static package>` rewrites `share/icons/qafl/` and `share/icons/qaflicons.qrc` from `icon-map.json`; it refuses any version other than the pin.
- **Sizes:** 16px menus/lists, 20px toolbar, 24px empty states.
- **Pinned source:** `lucide-static` **1.82.0** from npm, integrity `sha512-Xzzpfkx06hHXjXoLWOk1RWg52OhfaRcIOIK72hCbRty8Jq29WQUV4J4Z9GvjAKDoPxGf7tlcqBbJX4qrr1U8+w==`. License: **ISC** (Lucide), and **MIT** (Cole Bemis) for the icons Lucide derived from Feather. Both go into `COPYING`. The pin is also recorded in `share/icons/qafl/LUCIDE_VERSION`. Our only modification is `stroke-width` 2 → 1.5.
- **Scope (isolated):** the new icons live in a **separate Qt icon theme `share/icons/qafl/`** whose `index.theme` says `Inherits=application`. They use the same icon names as the originals (e.g. `entry-new`), and `Icons.cpp` switches the theme name from `application` to `qafl` (a ~2-line change). Any icon we don't replace falls back to the original automatically. Upstream's `share/icons/application/` is **left untouched**, so upstream icon updates never conflict. Brand icons (Bitwarden, 1Password, Proton, YubiKey) and KeePass entry icons (`share/icons/database/`) stay.
- **RTL:** directional icons (arrows, chevrons, "move", sort) get checked in RTL; Qt mirrors some automatically, the rest are noted.
- **Custom icons** (`docs/design/qafl-custom-icons/`, derived from Lucide, ISC; built from plain paths and even-odd fills because QtSvg doesn't support `<mask>`):
  - `database-lock-all`: two locks, distinct from the single `lock`.
  - `passkey-shield-key` (used for `passkey`): shield with an upright key, like the upstream passkey idea. Chosen over stock `shield-keyhole` because the key's tooth tells it apart from `shield-alert` (HIBP) at 16px. Comparison: `docs/design/icons-key-strip-1x-zoom3.png`.
  - `lock-open-alert`: **two-tone**. The base layer `lock-open-alert.svg` (open lock, with a corner gap) is recolored like every icon. The badge layer `lock-open-alert.badge.svg` (solid circle with a cut-out "!") is painted in **`warning.icon`**.
- **Badge layers (implementation):** any icon `X` may have a companion `X.badge.svg`. `Icons.cpp`'s `AdaptiveIconEngine::paint` draws the recolored base, then the badge filled with `warning.icon` from the Qafl palette. That's one small hook (`// QAFL-HOOK`) plus a helper in `src/gui/styles/qafl/`. Upstream already lets callers pass an override color, but that tints the *whole* icon, so it isn't enough here.
- **Shield icons, one meaning each (checked at real 16px, `docs/design/icons-shield-strip-1x-zoom3.png`):** passkey and HIBP sit next to each other in the Reports sidebar, and at 16px a key and a "!" inside the same shield looked alike. So the *outline* changes, not just the inner mark: **HIBP → `cloud-alert`** (an online breach check) and **`lock-question` → custom lock with "?"** (password quality unknown in the entry list; this was the upstream concept). Only passkey (shield + key) and security-high (shield + check) remain shields, and they're clearly different.
- **Real-app icon checks (after the baseline build, before Phase 1 sign-off):**
  1. Stroke 1.75px@16 / 1.5px@20+ in real Qt rendering at 100% scaling (the tests so far used Edge).
  2. Two cloud icons: `hibp` (cloud-alert) is only used in the Reports dialog sidebar; `remote-sync` (cloud-sync) only in the Database Settings sidebar and the Database → Remote Sync menu. Verified in code, they never appear side by side. Re-check if a later phase moves either one.
  3. `lock-question` in the entry list at 16px: if the "?" reads as a plain lock, split it into base + `lock-question.badge.svg` (a "?" badge tinted with a status color, like `lock-open-alert`).
- **Key icons are distinct at 16px:** change master key = `key-round`, copy password = `rectangle-ellipsis` (password dots), passkey = `passkey-shield-key`.
- **Owner fixes 2026-11-30 (batch 4b):** `trash` (Remove tag, Delete wordlist) now uses Lucide `trash`, like Empty Recycle Bin. `dialog-error` is `circle-alert`: in Reports it marks warnings such as "expired" or "short passwords", and an "×" read too strong (it is also the error mark in the password and URL fields; message banners show no type icon). `password-generator` is `dice-5`: `dices` read like a share/export box at 20px. `preferences-other` is `settings-2` instead of `ellipsis`, which looked like a placeholder; the same upstream icon name is also "General" in Application and Database Settings, so those change too.
- **Approval gate: APPROVED 2026-11-27** (`docs/design/icons-contact-sheet.png`, stamped). Before any icon file is replaced, a **before/after contact sheet** (`docs/design/icons-contact-sheet.html` + PNG: name | old | new, light and dark) is generated and **you approve it**. Rejected icons are redone or kept.
- `COPYING` gets the Lucide (ISC) and Feather (MIT) entries, **in the same commit that adds the icon files** (COPYING describes files in the tree, so it can't list files that aren't there yet). The existing Material Design Icons entries stay, because those files stay too.

---

## 7. Themes

- **Auto** (default) follows the Windows light/dark setting.
- **Light** and **Dark** are both first-class.
- **Classic** (and Windows High Contrast) stays unchanged as the escape hatch.
- Theme config keys stay the same, so existing settings carry over.

---

## 8. Accessibility checklist (every phase)

- [ ] `contrast_check.py` passes.
- [ ] Keyboard only: every control reachable with Tab, and focus is always visible.
- [ ] Windows High Contrast → classic mode still works.
- [ ] 150% and 200% display scaling: nothing clipped.
- [ ] **RTL:** launched with the **Arabic** translation and `-reverse`. Layout mirrors, nothing overlaps or gets clipped, Arabic text renders, and passwords/URLs/TOTP stay LTR.
- [ ] Screen reader spot check (Narrator): main window, unlock, entry edit.

---

## 9. What Qt stylesheets (QSS) can't do, and the fallbacks

Qt's QSS looks like CSS but is much smaller. Also, giving a widget a QSS rule makes Qt draw that widget with its own simpler QSS painter, which turns off our custom C++ style for it. So **colors come from `QPalette`, shapes come from `BaseStyle.cpp` (C++ painting), and QSS stays small.**

| Wanted effect | Possible in QSS? | Fallback |
|---|---|---|
| CSS variables / tokens | ❌ | Tokens → `QPalette` roles; a few extra tokens substituted into the `.qss` text at load time in `src/gui/styles` (UI code only). |
| `outline` / focus ring **offset** | ❌ (no `outline`, nothing outside the widget's box) | Paint the ring in `BaseStyle.cpp` *inside* the control, with a 1px surface-colored gap, so it looks offset. Same 2px accent ring. |
| `box-shadow`, drop shadows, blur, glow | ❌ | No shadows. Elevation is a lighter surface plus a 1px border. |
| Optional motion | ❌ in QSS | The lock's moves, and the palette and toast fades, are implemented in C++ (§14). |
| **Overlay scrollbars** (float over content, auto-hide) | ❌ (scrollbars always take layout space) | Slim permanent scrollbar: 10px lane, transparent track, 4px rounded thumb that paints to 8px on hover (paint-only change in `BaseStyle.cpp`, so there's no layout jump). |
| Rounded **menus / tooltips / popups** | ⚠️ partial (corners show square window behind) | Try: translucent background + rounded painting in `BaseStyle::polish(QMenu)`. If it causes glitches on Windows, fall back to square corners with a 1px border. |
| Windows 11 Mica / acrylic window backdrop | ❌ | Not used. Solid `bg.window`. |
| Rounded selection "pill" in tree/list | ⚠️ partial (`::item` radius doesn't cover the branch arrow area) | Phase 1: paint the row highlight in `BaseStyle.cpp` (`PE_PanelItemViewItem`) as a full-row rounded rect. Phase 2: a custom item delegate if needed. |
| Flat underline tabs | ⚠️ (works via QSS but switches tabs to the QSS painter) | Draw in `BaseStyle.cpp` (`CE_TabBarTabShape`). |
| `rem`/`em`/`%` sizing | ⚠️ limited | px values; Qt's high-DPI scaling handles 150%/200%. |
| Logical CSS properties (`margin-inline-start`) | ❌ | Qt mirrors layouts and margins automatically in RTL. Hard-coded left/right in QSS or code are found and fixed during the RTL check. |
| Variable font weights (e.g. 550) | ⚠️ | Use standard weights: Regular 400, Semibold 600. |
| Hover on whole rows in item views | ✅ `::item:hover` | Paint in `BaseStyle.cpp` to avoid the QSS-painter switch. |

---

## 10. Phased plan

Each phase: delegate (Codex / Antigravity) → **Claude reviews every diff** → quick local check (MSYS2, Phase 0.5) → **one push per batch of related changes** → GitHub CI builds and runs **all tests, core and GUI (`WITH_GUI_TESTS=ON`)** + `contrast_check.py` + screenshots (**light, dark, RTL/Arabic**, side by side with the "before" set) → your approval of that batch → merge.

**Where things run:** GitHub Actions (`qafl-ci.yml`, Windows, MSVC + vcpkg, release-only dependencies) is the **final check** for every change: build, all tests, screenshots, and on trusted runs a 14-day test-build zip labelled "not for real passwords". No MSVC/vcpkg build on the developer PC (it needs ~66 GB).

### Phase 0: Baseline *(no code changes)*
- Clean Windows build on GitHub CI (MSVC + vcpkg), full `ctest` with GUI tests: all green.
- **"Before" screenshots** of all main screens in light, dark and RTL/Arabic, taken by CI and committed to `docs/screenshots/before/`. Screens: welcome, unlock, main window (demo DB), entry preview, entry edit (all tabs), password generator, settings (general + security), database settings, reports/health check, about, search, a message banner, a context menu.
- **testgui flakiness baseline (CI, unchanged app, 2026-11-27): 1 failure in 7 runs.** Run 46016037551 failed once (no output captured then). Run 46019931834 and all 5 attempts of run 46023250453 passed (testgui took 39-56 s). So a single testgui failure in CI is *not* automatically ours; a repeat failure, or a failure in a new check, is. Locally, testgui also fails on `editPassword->hasFocus()` when the PC is in use (Windows blocks focus stealing), so local testgui results don't count.

### Phase 0.5: Fast local loop *(done 2026-11-27)*
Goal: check design tweaks on the PC in seconds; GitHub stays the final check.
- **MSYS2 (UCRT64)** with prebuilt packages only: GCC, CMake, Ninja, Qt 6.12 (base, svg, tools, translations), libbotan 3, argon2, qrencode, minizip, readline, zlib. Nothing big is compiled.
- **Measured:** MSYS2 was already installed, so only 25 packages were downloaded (91 MB, 0.6 GB installed). First build 6 min; the build folder `..\build-msys` (next to the repo, never in git) is 354 MB. A no-change rebuild takes about 0 s.
- One command: `.github\qafl\local-build.ps1 [-Run [-Theme light|dark|rtl]] [-Test]`. It builds incrementally and opens the app with a throwaway config and a copy of the demo database (password `secret`).
- Local tests: 47/48. `testcli` / `testNonAscii` fails only with MinGW (non-English command-line text becomes "??"). It passes on CI's MSVC build. CI decides pass/fail.
- Known differences from CI: GCC instead of MSVC, and MSYS2's Qt version may differ slightly from vcpkg's. Good enough for visual checks; CI decides pass/fail.
- **Real visual review happens on the user's PC** (true Windows 11 fonts and scaling); CI screenshots are for regressions and before/after (see §3 font note).

### Phase 1: Theme, stylesheet and icons *(no layout changes)*
Files: new `src/gui/styles/qafl/**`, small hooks in `src/gui/styles/**` and `src/gui/Icons.cpp`, new `share/icons/qafl/**`, `COPYING`. (See §12 for how changes are isolated.)
1. Token palettes in `qafl/QaflPalette.cpp`; `LightStyle.cpp` / `DarkStyle.cpp` only call into it.
2. A new `qafl/qafl.qss` loaded *after* the upstream `.qss` files (kept small, see §9).
3. Shape painting (radii, focus ring, scrollbar, tabs, item highlight) in `qafl/QaflPainter.cpp`, reached through small hooks in `BaseStyle.cpp`.
4. Status and health colors re-tuned (`StateColorPalette.cpp` calls into the Qafl palette).
5. **Icon contact sheet → your approval →** Lucide icons added as the `qafl` icon theme.
6. ~~Dark accent A vs B~~ **done: B (soft) chosen 2026-11-27.**
7. **Motion policy** (§14): controls respond immediately. Optional motion respects the Windows "Animation effects" setting.

Batches: (1) color tokens + Qafl qss + status colors **[built]** → (2) shapes: radii, focus ring, inputs, buttons, rows **[built]**, (2b) tabs, scrollbars **[built]** → (3) motion foundation **[built]** → (4) Lucide icon theme **[built]**. One push and one screenshot review per batch.
**Done when:** the whole app looks new in light and dark, with the same layout and behavior.

### Phase 2: Main window layout
`MainWindow.ui`, `DatabaseWidget`, `EntryView`, `GroupView`, `EntryPreviewWidget`, `SearchWidget`: cleaner toolbar, sidebar-style groups and tags, quieter entry list, a calm details panel with copy buttons, prominent search.
- **Batch 5 [built]** (painting only, no layout changes): tool buttons painted by Qafl (transparent, hover `bg.control-hover` with the hover fade, checked = `accent.subtle` + `accent.subtle-text` icon; tool buttons outside toolbars look like secondary buttons); toolbar groups split by space instead of lines; list headers with `text.secondary` captions and a bottom border only; message banners in the soft status tints (`banner.*`, `accent.subtle` for positive) with `text.primary` text and 8px radius.
- **Legacy KeePass group/entry icons (owner note, 2026-11-30):** the colorful built-in icons (`share/icons/database/`) clash with the calm style. Propose options before building; whatever we pick is **display only** and must never change the icon number or custom icon stored in the .kdbx. **Owner picked option D** (2026-11-30): outline versions of the built-in icons plus a setting to switch back to classic; website/custom icons stay as they are. Own batch, contact sheet approval first.
- **Batch 6 [built]:** search box with the 8px container radius; menus on `bg.elevated` with 28px items and a 6px `bg.control-hover` item highlight (square menu window, §9 fallback); dark `banner.warning` moved from an olive `#3A3119` to a cooler, darker amber `#3B2A14`.
- **Batch 7 [built]** (Qafl-only, `QaflLayout.cpp` + hooks; classic theme unchanged): sidebar 240px default (min 180), no frames, column follows the viewport so names elide with "…" (fixes RTL clipping), rounded 6px selection/hover pill inset 4px, thin `text.secondary` chevrons; edge-to-edge panes with 1px `border.subtle` dividers; preview panel opens at its saved height or 240px (upstream left it at 0 on first run), `bg.surface`, 16px padding, `text.secondary` field labels, 1.25x title, ghost close button, copy username/password buttons that call the existing `DatabaseWidget::copyUsername/copyPassword` (no new clipboard code); menu bar item = `bg.control-hover` pill. Implemented by Codex (gpt-6.2-sol) from the designer's spec, reviewed and tested by the designer.
- **Batch 8 [built] vault-style (owner approved 2026-11-30):** Qafl-only "List style: Cards / Columns" (Settings → General → User Interface, stored in `qafl.ini` next to the config, no `src/core` change; Cards default). Cards: 48px two-line rows (24px icon, DemiBold title, `text.secondary` username; search adds "· group"), header hidden, saved column state parked and restored untouched. Details become an 8px-radius card on the trailing side (360px default, min 300, width saved separately), one-column fields with copy buttons, masking unchanged. 5,000 entries: cards 103/196/69 ms vs columns 100/119/62 ms (show/scroll/search).
- **Batch 8b [built] card fixes (owner approved 2026-11-30):** one `attributes-copy` ghost button (24px) for Username, Password and URL (URL uses the existing `copyURL()`); both preview close buttons always show ×; password row plain on the card surface, masking unchanged; tab reads "Auto-Type"; "Searches and Tags" is a collapsible, keyboard- and RTL-aware header (tags fit up to 40% of the sidebar, state in `qafl.ini` `MainWindow/TagsExpanded`, classic splitter sizes untouched).
- **Batch 9 [built] Arabic auto-mirroring (owner request 2026-11-30):** root cause: `qtbase_ar.qm` is not shipped on Windows and KeePassXC's catalog has no `QT_LAYOUT_DIRECTION`, so Qt stayed LTR. Fix (general, upstreamable, both themes): KeePassXC's translator answers Qt's direction marker from the language of the catalog that actually loaded (`QLocale::textDirection()`); `-reverse` still works, CLI unaffected. Also: ghost eye button (background only on hover/revealed), distinct saved-search icons (x, list, calendar-x, shield-alert, timer), Auto-Type tab uses the existing translated string.
- **Batch 10 [built] outline database icons (owner approved map 2026-11-30):** all 69 built-in icons drawn as Lucide outlines per `docs/design/database-icon-map.json` (#13 = key), tinted `text.primary`, cached per icon/size/scale/color. Display only: icon numbers and custom icons unchanged. "Entry icons: Outline / Classic" in Settings → General → User Interface (`qafl.ini` `MainWindow/IconStyle`, default Outline, applies on save). Fix: Clear Search is the tag view's current row at startup; Qafl now never paints it selected.
- **Batch 12a [built] letter tiles (rule approved 2026-11-30):** entries with icon #0 and no custom icon show a 2-letter tile (one word = first two letters, else initials; Arabic initials split by U+200C, one Arabic word stays joined). Setting "Letter tiles: Default-icon entries / Always / Never" (`qafl.ini` `MainWindow/LetterTiles`). 8 hues, FNV-1a of the case-folded title, soft bg + strong fg per theme, every pair >= 6.3:1. Radius = size/4, DemiBold at 0.42 x size. Only the main entry list model (parent EntryView) and the details header; icon picker and groups unchanged. 5k entries: show/scroll/search medians within 2% of before.
- **Batch 12b [built] favorites + date headers:** favorites are the tag `Favorite` (read case-insensitively; one normal edit with history), toggled by a ghost star in the details header (accent fill when on; disabled in Recycle Bin/read-only/locked), shown as a 12px star after the title, and as a first "Favorites" row in Searches (vault-wide, Recycle Bin excluded); the tag chip is hidden in Qafl (still in the edit dialog). Card sort control above the list shows the current choice with an inline ▾ (Title A–Z default / Last modified / Date created, `qafl.ini` `MainWindow/CardSort`); date sorts add inert 28px section headers (Today, Yesterday, This week, This month, month names, years; localized) skipped by keyboard and excluded from the entry count. Copy buttons hide for empty values. New strings are translated in `keepassxc_ar.ts` (no hard-coded Arabic in C++). **Letter-tile refinement (needs owner OK):** a word's leading Arabic article "ال" is skipped ("البوابة الطبية" → "بط", "البنك" → "بن").
- **Batch 14 [built] command palette (Ctrl+K):** a centered 560px popover over the main window: search field, then Favorites / Recent (empty query) or Items (fuzzy match on title, username, URL host, tags, with matched letters in accent) plus Actions (New item, Lock, Password generator, Settings, Open database, list style, unlock when locked). Keys: arrows move, Enter opens, Esc closes, Ctrl+B/C/U/T copy username/password/URL/TOTP, Shift+Enter opens the URL. Secret safety: it only reads unprotected title/username/URL/tags (never resolves references, never shows passwords/notes/protected fields); copying goes only through the existing DatabaseWidget copy actions (clipboard clear timer unchanged), after selecting the entry and checking the selection matches; entries are held by QPointer and the palette closes when the database changes; nothing is logged. Locked vaults show only actions. 1.5 ms per keystroke with 5,000 entries. Arabic strings in `keepassxc_ar.ts`; RTL mirrored.
- **Batch 17a [built] welcome, unlock card, empty states (Qafl only):** `QaflOnboarding.cpp` restyles the existing widgets through one-line hooks. The welcome page stacks the three choice cards (Create, Open, Import; the existing actions) at every width in a column capped at 560 px, with recents (existing list, 44 px rows, name plus middle-elided folder) in a bordered card that hides when empty. The unlock card caps at 440 px and keeps every existing control; the failure shake (200 ms, 3 oscillations, up to 8 px, danger-colored field until the user types) is a display-only `QaflMotion` effect that respects reduced motion. The cards view shows the first-login prompt only when the vault has no entries outside the Recycle Bin; an empty group and empty search have one-line messages, and Favorites keeps its existing empty message. The existing upstream import button (`buttonImport`) stays visible and connected as a small link row ("More import options…") under the three cards, so no upstream control is lost.
- **Batch 17b [built] new-vault steps and automatic backups (Qafl only):** `QaflNewVault.cpp` presents the wizard as three calm steps through one hook in `NewDatabaseWizard.cpp`. Page order, page ids and navigation stay exactly upstream (name, encryption, password, with the password page as the final page), so `TestGui::testCreateDatabase` and `TestQaflNewVaultDefaults` are unaffected. (1) "Name your vault" (existing name and description, description secondary). (2) "Security settings": the existing Encryption page, fully functional including its Basic/Advanced tabs, with the sentence "The recommended settings are already chosen. Only change them if you know what you need." (3) "Choose your master password": existing password, strength meter, generator and key file / hardware key options (the toggle is relabelled "Advanced options…"), a calm info note "Qafl cannot recover this password…", and an "Automatic backups" section: one checkbox bound to the existing app setting `Config::BackupBeforeSave` (read when the wizard opens, not pre-checked, written only when the wizard is accepted, disabled if the setting is managed) and a gray line showing the existing `BackupFilePathPattern`. A separate fourth backups page was rejected because upstream's GUI test finishes the wizard from the password page. Each page has a "Step N of 3" line, a bold heading and one sentence, 40 px inputs and the primary accent button; the wizard uses the plain page layout instead of the Mac-style sidebar. The classic theme keeps the three upstream pages. `TestQaflNewVault` compares a finished Qafl vault with a classic-wizard vault and checks that the typed password lives only in the existing password controls.
- **Batch 17c [built] emergency sheet (Qafl only):** `QaflEmergencySheet.cpp` adds "Emergency sheet…" to the Database menu (one hook in `MainWindow.cpp`, enabled only while the current vault is unlocked) and to the Ctrl+K action list. It opens a small dialog with a read-only live preview of the sheet (always black on white, like the printout) and "Save as PDF…" (QPdfWriter plus QTextDocument::print, A4, 20 mm margins; Qt PrintSupport is not used) and "Close". The file dialog proposes "<vault name> - emergency sheet.pdf" in Documents; that PDF is the only file written and nothing is sent anywhere. The sheet says where the vault file is and when it was last saved, whether backups are on and where the pattern resolves for this vault (the same helper a save uses), whether the key has a key file and a hardware key (yes/no only), and four recovery steps naming Qafl, KeePassXC, KeePassDX and Strongbox. **Secret safety:** the builders take only a `Facts` struct filled by `readFacts`, which reads the file path, the public vault name (as on the unlock screen, else the file name), the file modified time, the two backup settings, and booleans derived from the key component UUIDs. It never reads entries, groups, the description, key contents, the key file path or name, or hardware key details, and it does not log. `TestQaflEmergencySheet` builds a vault with unique tokens in every secret field, plus a key file in a token-named folder, and asserts that none appear in the HTML, the document text, or the raw PDF bytes (plain, hex and UTF-16). The sheet is localized and mirrors in right-to-left languages (numbered steps and header are mirrored by hand because the text engine does not mirror tables).
- **Batch 19 [built] Watchtower (Qafl only):** `QaflWatchtower.cpp` adds an overview page that is the first and default page of the existing Reports dialog (one hook in `ReportsDialog.cpp`; the Health Check, HIBP, Statistics, Browser statistics and Passkeys pages are unchanged), plus a "Watchtower" action in the Database menu before Reports (one hook in `MainWindow.cpp`, enabled only while the vault is unlocked) and in Ctrl+K. A calm summary line ("%n item(s) need attention" or "Everything looks good") sits above five severity-tinted tiles with counts: Weak passwords, Reused passwords, Old passwords, Expiring soon and Missing 2FA (zero is a neutral tile with a check). A tile opens its list of affected items (44 px rows: item icon or letter tile, title, gray "username · group path", a short reason such as "Very weak", "Used in 3 items", "Not changed since <date>", "Expires on <date>", "Expired <date>", "Site may support 2FA"). Double-click or Enter opens the item through the dialog's existing edit flow, and the right-click menu offers "Exclude from reports" through the same `Entry::setExcludeFromReports` the Health Check page uses; excluded items and Recycle Bin items are never counted. Weak means a `PasswordHealth(password)` quality below Good and reused means the same password in more than one non-recycled item, counted like `HealthChecker` counts it (excluded items count as users), so both match the Health Check page. Old means the current password is more than a year old: the time is that of the first version carrying it (the version after the newest history item with a different password) or the creation time when no such item exists; it is compared in memory and never stored. Expiring covers items expired or expiring within 30 days, Missing 2FA means a URL and a password but no one-time password (`Entry::hasTotp`). Breached passwords (HIBP) are not computed here: an info card explains that the check sends a partial hash online, is optional and starts only when you press the button on the existing HIBP page, which the card's button just switches to. **Secret safety:** rows carry derived text only (title and username only when not protected, group path, reason); passwords are read only inside `PasswordHealth`, the re-use count and the history comparison, TOTP only as a yes/no, notes and attributes never. The page keeps no results while hidden and writes no log and no network request. `TestQaflWatchtower` plants unique tokens in passwords, history, TOTP seed, notes and protected attributes and asserts that no model role, tooltip, accessible text or label contains one. Logins with few recovery codes left will be one more `Category` (enum value, one rule in `analyze`, one tile, strings) once recovery codes exist (batch 13).
- **Batch 22a [built] Account safety (Qafl cards):** The entry details card shows up to three status rows after the main fields and before Notes when the selected entry has a password. The first row uses Watchtower's shared strength classification and shows the reuse count in warning color alongside it. Recycle Bin entries and password references are excluded from reuse counts. Entries excluded from reports show "Excluded from password reports" in place of that first row. The second row shows whether a 2FA code is saved and is omitted when there is neither a code nor a URL. The last row uses Watchtower's password-change history and the UI locale to show a date until the one-year anniversary. Recovery codes have an insertion point for batch 13. The existing Qafl details refresh hook supplies the entry. **Secret safety:** The vault root owns an in-memory index of randomly salted SHA-256 digests and counts. Entry and group signals invalidate the index immediately, and the database modification signal invalidates it as well. Locking or closing destroys it with the vault root. The section receives status text, reuse counts and dates. It has no clipboard actions, network requests or logging. TestQaflSafetySummary checks classification, translations, cache lifetime, widget and accessibility text, classic theme and selection timing with 5,000 entries. In the Windows offscreen run, 100 cached selections took a median of 0.92 ms and a maximum of 1.13 ms. The first index build took 1.86 ms and the first selection after an edit took 3.45 ms.
- **Batch 22b [built] Generator and application settings:** The shared generator widget gains a 19px monospace field, ghost controls, an accent primary action, a 6px strength meter and character-class pills. The original bar keeps its value immediately while its painted fill moves for 180 ms. The current password fades onto its field background in 120 ms without capturing the previous value. Application Settings uses 40px category rows with the main sidebar selection pill and a leading content column capped at about 640px. Settings uses flat titled sections (no cards), with leading-aligned 14px semibold titles, 8px below each title, 24px between sections and 24px side padding. Checkable sections keep their checkbox in the title row. Category changes slide and fade for 220 ms. All three animations are instant under reduced motion. Existing controls own the generator options, password text, copy/apply actions and settings writes. TestQaflDialogs covers the classic comparison, original actions, password confinement, category selection, reduced motion and Arabic screenshots.
- **Batch Q2-MAIN [built]** (main window shell, item list rows, item details card, and top-bar `⋯` app menu): Part A delivers the 52 px top bar with five controls (vault switcher, centred search field with inline `Ctrl F` hint and live results popover, primary accent "+ New item", Lock, and `⋯`) and the Qafl sidebar. Part B updates the Cards-mode item list to 56 px rows with 32 px rounded (8 px radius) tiles/icons, 14 px title (DemiBold when selected) and 12.5 px secondary line, instant rounded selection/hover pills (no fade), and a 46 px header bar restyling the existing sort control; and redesigns the Cards-mode details pane on `bg.surface` with a top line (folder breadcrumb on the leading side; favourite star, secondary Fill keeping Auto-Type confirmation, primary Edit, and `⋯` opening the existing item menu on the trailing side), a 60 px rounded (14 px radius) icon/tile and 23 px DemiBold title, one bordered fields card (10 px radius, `bg.elevated`) holding username, password (with strength word + ring, reveal, copy), and one-time code (only when present, with countdown ring, reveal, copy), followed without borders by website link, notes, pill tags, existing Account safety rows, a collapsed "Last edited <date>" disclosure expanding created/modified/expiry, and quiet sections for custom attributes, attachments, and Auto-Type when present. Part C replaces the top-bar `⋯` app menu with a curated 4-group layout (New item ▸ / New vault… / Open vault…; Import ▸ / Export ▸; Settings… / Hide sidebar / Help ▸ / More ▸; Lock Qafl / Close vault / Quit) reusing the existing `MainWindow` actions and shortcuts directly, with `More ▸` holding Vault ▸, Safety check, Passkeys, Password generator, SSH agent ▸ (when enabled), View ▸, Entries ▸, Groups ▸, and any Tools leftovers so every menubar command stays reachable and the classic menu bar is untouched. All card widgets are reused in place across selections; masking, reveal, copy and the clipboard clear timer are unchanged; light, dark, and mirrored RTL/Arabic (with LTR isolation for names, emails, URLs, passwords, and codes); classic theme unchanged.
- **Batch Q2-SETTINGS [built] (Settings as 7 calm pages, Qafl theme only):** `QaflSettingsPages.cpp` reorganizes Application Settings through the existing `Qafl::Dialogs::installSettings` hook into exactly 7 pages in the left list — General, Appearance, Security, Browser, Auto-Type, Advanced, and About — each presented as a single leading-aligned scrolling column capped at 640 px wide. Every option re-places the existing upstream `QObject` control (keeping `loadSettings`, `saveSettings`, `resetSettings`, import/export, and config keys untouched) beneath flat section headings with one sentence of wrapped `Type::caption` `text.secondary` text that is also set as the control's `accessibleDescription`. Browser embeds the existing `BrowserSettingsWidget` untouched; Auto-Type links to General › Keyboard shortcuts for the global Auto-Type shortcut rather than duplicating it; Advanced holds the remaining General and Security controls, every extra `ISettingsPage` (Shortcuts, SSH Agent, KeeShare, Secret Service), and the Reset/Import/Export buttons headed by "Power settings from KeePassXC. Most people never need these."; About shows the Qafl crest, `QAFL_VERSION_DISPLAY`, "Based on KeePassXC <version>", `QaflLinks.h` links, and a button opening the existing `AboutDialog`. Pages are built once with no animations and no per-show rebuild, keyboard Up/Down switches pages immediately, Tab order follows visual order, RTL mirrors the list and pages while keeping numbers, shortcuts, paths, and versions LTR, and Classic theme stays completely upstream.
- **Batch Q2-WATCHTOWER [built] Safety check score and tile links (Qafl only):** `QaflWatchtower.cpp` replaces the plain status-icon summary row above the five tiles with a 72 px safety-score ring (6 px stroke, `border.subtle` track, status-colored arc: `success` for 70–100, `warning` for 50–69, `danger` for 0–49) displaying the 0–100 score in `text.primary` DemiBold (`Type` scale) alongside its tier label (`90–100` Excellent, `70–89` Good, `50–69` Fair, `0–49` Needs work) and the existing summary sentence underneath; the ring's accessible name announces `"Safety score %1 out of 100, %2"`. The score is computed in the existing `analyze()` pass with no extra secret reads and nothing stored: eligible items are non-recycled, non-excluded entries with a password, each taking the largest penalty of its categories (Weak 1.0, Reused 0.8, Expired 0.6, Old 0.3, Expiring soon 0.2, Missing 2FA 0.2), with `score = round(100 * (1 - sum(penalties) / eligible))` (100 when eligible is 0). Every tile with count > 0 now includes a focusable accent-colored `"Show items →"` link at the bottom (arrow mirrors to `←` and aligns to the leading edge in RTL; Tab-reachable, Enter/Space-activatable, opens the same category list as clicking the tile); tiles with count 0 stay neutral with the check icon and no link. Classic theme is unchanged. `TestQaflWatchtower` verifies the score formula across tiers and empty/healthy vaults, ring accessible name, tile links, keyboard activation, RTL arrow mirroring, secret-token isolation on the score widgets, and light/dark/Arabic screenshots (`safety-score-{light,dark,ar}.png`).
- **Batch Q2-LOGOS part 1 [built] automatic sharp site logos (Qafl only, compiled with `KPXC_FEATURE_NETWORK`):** `QaflSiteLogos.cpp` attaches per `DatabaseWidget` through the existing `Qafl::Layout::polishDatabaseWidget` path (no new upstream C++ hook) and watches `Group::entryAdded` and `Group::entryDataChanged` across unlocked vaults. When an eligible non-recycled entry with an unprotected `http`/`https` URL and no custom icon is saved or edited, Qafl debounces 1.5 s, queues at most one origin at a time across open vaults (one request in flight, 8 s per-origin timeout, and one attempt per origin per app session), and issues GET requests only to that site's own origin (no cookies, up to 3 redirects within the same scheme, host, and effective port, using `NetworkManager` so proxy settings apply): (a) `"/"` (first 256 KB only) parsed for `<link rel="icon" type="image/svg+xml">`, `<link rel="apple-touch-icon">` and `<link rel="icon" sizes="...">` choosing an SVG or the largest raster >= 64 px, (b) `"/apple-touch-icon.png"`, (c) `"/favicon.svg"`, then (d) nothing (`favicon.ico` and third-party services such as DuckDuckGo are never used). Accepted SVGs (rendered with `QSvgRenderer`) and rasters (>= 48 px) are smoothly normalized to 128x128 PNGs with transparent aspect-ratio padding, deduplicated and stored via `Metadata::findCustomIcon` / `addCustomIcon` (marking the database modified and leaving entries that already gained a custom icon untouched). Everything aborts immediately on lock, close, switching to Classic, or disabling the setting; nothing is logged; classic theme never fetches automatically. Setting `MainWindow/FetchSiteLogos` in `qafl.ini` defaults to ON (`Qafl::Settings::fetchSiteLogos` / `setFetchSiteLogos`, plus localized title/description getters ready for the rebuilt Settings UI). Custom icons at 32 px (list) and 60 px (details) are now smooth-scaled directly from the stored 128 px image (devicePixelRatio-aware) inside the existing rounded tile clip; letter tiles stay for entries without icons.
- **Batch Q2-IMPORT [built] calm import wizard (Qafl only):** `QaflImport.cpp` restyles the existing `ImportWizard` as three calm steps through one gated hook in `ImportWizard.cpp` while leaving all upstream importers, CSV parsing, and database opening/merging untouched. Step 1 ("Where are your passwords now?") shows a 2-column grid of 64 px, 12 px-radius source tiles using the existing Qafl letter-tile painter for brand names (no brand logos or downloads) and Lucide outline icons for generic sources, mapping only to the seven existing upstream `ImportWizard::ImportType` formats (1Password 1PUX, 1Password OPVault, Bitwarden JSON, Proton Pass JSON, Chrome/Edge/Firefox/Safari/Other app CSV, KeePass 1 `.kdb`, and Remote vault `.kdbx`); arrow keys (RTL-mirrored), Enter, double-click, and Esc work throughout. Step 2 ("Export from <source>") shows a one- or two-sentence export instruction, the existing 40 px file picker (and password/key-file/remote options in place, with file paths and passwords LTR), a calm warning line ("Export files are not encrypted. Delete the file after importing.") for unencrypted formats, and Continue governed by upstream `ImportWizardPageSelect::isComplete()`. Step 3 ("Review") shows `"%n item(s) will be imported"`, a flat 40 px-row preview list, collapsed-by-default in-place CSV options, and the upstream destination choice (new, current, or temporary vault) synced with `ImportIntoType`/`ImportInto`, finishing with the primary "Import" button. **Secret safety:** CSV review wraps `tableViewFields` in a `QSortFilterProxyModel` that excludes Password, Notes, and TOTP columns (leaving upstream `CsvParserModel` intact for `buildDatabase()`), and non-CSV review removes column 3 (Password) from the preview `QTableWidget`, so passwords and notes never appear in any visible text, tooltip, model cell, or accessible interface. No animation (motion policy v2); classic theme keeps the upstream 2-page wizard unchanged. Covered in `TestQaflDialogs` (tile mapping, completion guard, CSV parity vs classic, secret confinement, Esc cancel, RTL mirroring, and screenshots).
- **Batch Q2-EDIT [built]** — Qafl edits an existing item in the details pane. The Editing bar and form replace the view instantly. Save adds an entry-history snapshot through the existing update transaction. Attachments and one-time-code setup are staged with the other fields. Passwords and protected values start masked. The original editor remains available for new items and advanced settings. Navigation offers Save, Discard and Cancel. Locking uses the upstream Discard/Cancel prompt and clears the form and hidden preview values before switching to unlock. Custom attributes follow KeePass's existing key order. KeePass stores no attribute order, so the form has no drag-to-reorder.
- **Batch Q2-HOME [built] Home view (Qafl only):** adds a "Home" row with a Lucide house outline icon at the top of the Qafl sidebar above All items. Selecting Home switches a `QStackedWidget` (`qaflContentStack`) in `mainSplitter` widget 1 from the item list + details pane (`rightHandSideWidget`) to `Qafl::Home::Widget` (`QaflHome.cpp/.h`); choosing another sidebar entry, folder, tag/search, Ctrl+K result, or typing in the top-bar search switches back. The Home page renders a single centred column capped at 880 px: a time-of-day greeting (`Type::display`, DemiBold UI font; morning 05:00–11:59, afternoon 12:00–17:59, evening otherwise; Arabic uses صباح الخير / مساء الخير) with the L1 mashrabiya lattice (`Onboarding::latticeStrokes`) painted only in the trailing greeting corner (14% light / 20% dark accent radial fade, clipped clear of text); a one-time inline name card ("What should Qafl call you?" with Save / Not now) persisted only in `qafl.ini` (`Home/UserName`, `Home/NameAsked`), never in the vault; a Safety check summary card powered by `Qafl::Watchtower::analyze` (with a TODO for the Watchtower score ring) and an "Open Safety check" button triggering `actionWatchtower`; three status chip buttons opening Settings (`BackupBeforeSave`, missing 2FA count, and `Security_LockDatabaseIdle` timeout); up to 6 "Recently used" 56 px rows sorted by `lastAccessTime` descending (Recycle Bin excluded), each with a secondary "Fill" button that selects the entry and triggers `actionEntryAutoType` (preserving "Always ask before Auto-Type"); and up to 8 "Favorites" compact tiles matching `FavoritesQuery` (empty state "Star an item to keep it here."). Clicking any recent row or favorite tile opens that entry in All items with its details card visible. `Qafl::Settings::openTo()` / `setOpenTo()` (`qafl.ini` `Home/OpenTo`, default `Home`, UI placement deferred to the Settings batch) controls whether unlocking a vault opens Home or All items. **Secret safety & performance:** Home reads only unprotected titles, usernames (respecting `GUI_HideUsernames`, rendered LTR), icons/letter tiles, timestamps, and Watchtower counts — never passwords, notes, protected attributes, or TOTP secrets/codes; contents compute lazily on show, refresh with a 150 ms debounce on `databaseModified` while visible, clear on lock, and use no animations. Classic theme is unchanged.
- **RTL tree elision (owner note, 2026-11-30):** in Arabic the group tree cuts names off ("swords", "rnet"). Fix the sidebar width and elision in the layout work of this phase.

- **Batch Q2-NEWITEM [built].** The Qafl top-bar New item button opens an instant, searchable type picker with a mirrored grid in Arabic, website suggestions that prefill Login titles and URLs, and a link to the existing import action. Type templates apply before the entry editor opens and use ordinary custom attributes with English names and protection flags. Ctrl+N and the New Entry action continue to open a plain Login directly.
- **Batch Q2-EDIT round 2 (in-place editor polish) [built]:** the password field spans the card with 32x32 ghost reveal (eye) and generate (dice) buttons inside its trailing edge; a 4 px rounded strength bar with the details-card strength word on its trailing side. Hidden custom fields get the same inline reveal and a ghost trash button outside the field ("Remove <name>"). Tags have no separate add button: the field takes Enter, comma or Arabic comma, placeholder "Add tag". Every "Add a field" entry has an outline icon from the Qafl set. Labels 12.5 px text.secondary, 16 px between field groups. Ctrl+S saves even while tag suggestions are open.
- **Batch Q2-TYPES [built]** — Browse by item type (Qafl theme only). Reuses the single `Qafl::NewItem` item-type table (`login`, `secure-note`, `card`, `identity`, `api-key`, `wifi`, `bank-account`, `passport`, `server`, `software-licence`) without duplicating names or icons. Read-only `NewItem::detectTypeIndex()` checks the unprotected `"Qafl type"` attribute first and falls back to untagged inference (`hasTotp()` or non-empty URL or non-empty username + password -> `login`; non-empty notes without username/password/URL/TOTP -> `secure-note`; otherwise `login`) without copying or revealing protected attribute text and without modifying entries. The sidebar gains a collapsible `Categories` section (`qaflCategoriesHeader` + `qaflCategoriesList`, expanded state persisted in `qafl.ini` under `MainWindow/CategoriesExpanded`) between Safety check and Folders, listing only non-empty types outside the Recycle Bin with trailing counts in `text.secondary`, full keyboard navigation (Up/Down + Tab), and pluralized accessible names (`"%1, %n item(s)"`); selecting a category runs a vault-wide `qafl-type:<id>` query through the existing `Qafl::Layout::searchEntries` hook and shows the type name in `qaflListHeaderTitle`. When All items or a non-recycled folder is shown in Cards mode, a ghost `All types ▾` button (`qaflTypeFilter`) next to the sort control opens `qaflTypeFilterMenu` with `"All types"` and the non-empty types in the current view (with trailing counts), filtering both Title sort (`TypeFilterProxy`) and Modified/Created date-section sort (`DateSections`) while preserving date headers and resetting on any sidebar switch. Category counts refresh on `databaseModified` with a 120 ms single-shot debounce (no per-keystroke work, no animation; 5,000-entry refresh stays well under 15 ms in `TestQaflPerf`). No upstream files were modified (zero new `QAFL-HOOK` rows needed). In the Qafl theme, All items leaves out Recycle Bin entries, like 1Password; the Recycle Bin row shows them.
- **Batch Q2-RING [built] Home safety score ring and palette Import (Qafl only):** `QaflHome.cpp` replaces the 24 px status icon on the Home safety card with a 44×44 Watchtower score ring (`qaflHomeSafetyRing`, accessible name `"Safety score <n> of 100, <label>"`) drawn by a shared `Qafl::Watchtower::paintScoreRing` helper reused by the 72×72 Safety check ring; the card heading reads `"Safety score: <scoreLabel>"` above the existing attention summary. Analysis runs via `Watchtower::analyze` after Home is shown (deferred with a 0 ms single-shot timer, never on the unlock path, showing an empty track with an em dash while computing), recomputes on `databaseModified` with a 500 ms debounce, and shares an in-memory `ReportCache` owned by `Database::rootGroup()` (invalidated immediately on group/entry/metadata/database changes and destroyed on lock or close) between Home and the Safety check page so unmodified vaults are never analyzed twice. `QaflCommandPalette.cpp` adds `"Import…"` (`actionImport`, `document-import` icon) next to `"Open database"`, filtered out when disabled. Covered in `TestQaflShell` (with `home-ring-{light,dark,ar}.png`) and `TestQaflCommandPalette`.
- **Batch Q2-keys [built] keyboard shortcuts overlay (Qafl only):** `QaflShortcuts.cpp` adds a centered 640 px popover in the command-palette style (`bg.elevated`, 12 px radius, painted `drawPopoverCard` shadow and immediate opening), opened via `Ctrl+/` (reusing `MainWindow`'s `actionKeyboardShortcuts`), "Keyboard shortcuts" in Group 3 of the top-bar `⋯` menu, and "Keyboard shortcuts" in the `Ctrl+K` command palette. It presents a live filter field and three groups — Items (New item, Edit, Delete, Copy username, Copy password, Copy one-time code, Open URL, Auto-Type), Vault (Lock, Search, Command palette, Save), and App (Settings, Password generator, Keyboard shortcuts) — reading every key sequence live from the window's `QAction`s / `ActionCollection` and live `QShortcut`s via `QKeySequence::NativeText` (never hard-coded, hiding rows whose action is missing or unassigned), drawn as 4 px-radius keycaps with 12 px text and monospace digits (`Qafl::Type::keycap` / `keycapMono`) that stay LTR inside RTL-mirrored rows. Arrows move selection, Enter runs only enabled actions and closes, Esc closes and restores prior focus, clicking outside closes, no secrets are read or logged, and Classic theme is completely untouched. The Help menu retains the KeePassXC keyboard shortcuts guide.
- **Batch Q2-vaultset [built] (Calm Vault settings, Qafl theme only):** `QaflVaultSettings.cpp` restyles `DatabaseSettingsDialog` through gated one-line hooks in `DatabaseSettingsDialog.cpp` by reusing the shared page, section, caption, and category-list helpers exposed from `QaflSettingsPages.h`. The left list shows outline icons for General, Security, Encryption, Browser integration (when built with `KPXC_FEATURE_BROWSER`), and Maintenance (Custom icons plus Remote sync, KeeShare, and Secret Service integration when built), each in a single leading-aligned scrolling column capped at 640 px with flat `Type::subtitle` section titles and `Type::caption` `text.secondary` help lines. Every upstream widget stays alive and owns its own `loadSettings`, `saveSettings`, and `discard` paths (no default or write behavior changes): Security presents Password, Key file, and Hardware key as three rows with short `"Set"` / `"Not set"` statuses (never displaying passwords or key-file paths) wired to the existing `KeyComponentWidget` add/change/remove/cancel buttons, and Encryption places `"Changing these can make your vault slower to open or unreadable by other apps."` directly above the upstream Basic / Advanced toggle. Pages switch immediately with no animations (motion policy v2), Tab order follows visual order, RTL mirrors layout while keeping numbers and commands LTR, and Classic theme stays completely upstream.
- **Batch Q2-CONTRAST [built]** — Settings › Appearance offers High contrast light and High contrast dark as live Qafl preferences. System follows the platform contrast preference and color scheme. Both palettes keep Qafl’s token names, use opaque teal selections and 3 px focus rings, and require at least 7:1 for text (including disabled text) and 4.5:1 for control boundaries and focus. The CI contrast guard checks the shipped token values.
- **Batch Q2-BULK [built]** Selecting two or more items in Qafl replaces the details pane with a localized count, up to five stacked item icons with a `+k` overflow, and 40 px actions for favorites, moving to a folder, adding a tag, and deleting. The actions use the existing entry and folder models and deletion confirmation. Tab moves through the actions, Enter activates them, and Esc keeps one item selected. The pane mirrors in Arabic, works in light and dark, and updates immediately.
- **Settings placement for Q2-HOME and Q2-LOGOS [built]:** "Open Qafl to" (Home / All items, default Home) sits in General › Startup and tray; "Fetch site logos" (default on, only when built with network support) sits in Security › Privacy and confirmations with the sentence "When you save an item with a website, Qafl asks that website for its logo once. Nothing else is sent." Both are Qafl controls created in `QaflSettings.cpp` and saved with OK like the other Qafl options.

### Phase 3: Unlock and welcome screens
`DatabaseOpenWidget.ui`, `WelcomeWidget.ui`: a centered unlock card; clear Open / New / Import actions; recent databases.

### Phase 4: Editing and dialogs
`EditEntryWidget*.ui`, `PasswordGeneratorWidget.ui`, settings, reports: aligned forms, a better generator, card-style settings.
- **Category sidebar** (`CategoryListWidget`: Entry / Advanced / Icon … in edit entry, settings, database settings) still shows a big filled selection block from its own delegate. Make it match the list selection style: `accent.selected` tint + 3px leading accent bar (§5). *(Owner note, 2026-11-27.)*

### Phase 5: Rebrand to **Qafl**
- **Batch 11 implementation (2026-11-30):** Product identity applies to every theme. Approved app, tray, and About artwork is wired in. Windows GUI settings use `%APPDATA%\Qafl\keepassxc.ini` and `%LOCALAPPDATA%\Qafl\keepassxc.ini`; existing keys and file names are unchanged. If neither Qafl config exists, the first launch with legacy settings offers to copy each KeePassXC INI and any sibling `qafl.ini` into its matching Qafl folder. The choice is stored separately; a failed copy rolls back only files created by the import, leaving KeePassXC untouched. Portable, debug, test, and explicit-config launches skip migration.
- **Windows packaging:** Qafl UpgradeCode is `2EB941CF-5D4F-4966-BE87-FD9F62CAC85D`. Qafl has separate installer bookkeeping, a Qafl Start-menu shortcut and the `Qafl.kdbx` ProgId. The Windows GUI executable is now `Qafl.exe` (the CMake GUI target and `PROGNAME` are `Qafl` on Windows; WiX ids become `CM_FP_Qafl.exe` / `CM_CP_Qafl.exe`; the Run-at-startup registry value is named `Qafl`). The installers close only a running `Qafl.exe` (`taskkill /IM Qafl.exe`) and never `KeePassXC.exe` or `keepassxc-proxy.exe`, so a side-by-side KeePassXC keeps running. `keepassxc-cli.exe` and `keepassxc-proxy.exe` keep their names unchanged (browser native messaging depends on them). Arabic translations write the brand as قفل while `<source>` stays `Qafl` (`docs/design/rebrand_translations.py`). Live MSI/registry validation is pending outside this batch.
- **Browser coexistence:** Enable browser integration in only one app (KeePassXC or Qafl). No protocol, socket, extension, or host-registration changes. Use different global Auto-Type shortcuts if both apps run together; avoid adding the same keys to the same SSH agent twice.
- Name **Qafl** (قفل, "lock") in UI strings: window title, About, tray tooltip, welcome screen, installer/product text, and app/tray icons.
- New logo: a minimal outline padlock in the accent color (a design proposal is shown before it goes in).
- Remove KeePassXC logos and names from the app UI. **Keep** the credits: the About dialog's "Based on KeePassXC" + contributors + license, and the README.
- **Not renamed** (stays compatible / safe): `.kdbx` format, config file *keys*, browser-integration protocol names and native-messaging IDs (security code is off-limits), and the KeePassXC-Browser extension compatibility. If a rename needs non-UI code → **stop and ask**.
- **Coexistence with KeePassXC on the same PC**, from the code audit. **Approved 2026-11-27:** separate config folder + one-time import, new installer UpgradeCode, `Qafl.kdbx` ProgId, single-instance rename. Browser: docs only. (⚠️ = touches files outside `src/gui`; approved for exactly these changes.)

| Shared thing | Where in code | What happens today if both are installed | Proposal |
|---|---|---|---|
| **Single-instance lock** | `src/gui/Application.cpp`: lock/socket named `keepassxc-<user>` | 🔴 Launching Qafl while KeePassXC runs just hands the file to KeePassXC and Qafl quits (or the reverse). | Rename the identifier to `qafl-<user>`. UI layer, safe. |
| **Config folder** | `src/main.cpp` `setApplicationName("KeePassXC")` → `%APPDATA%\KeePassXC\keepassxc.ini` (`src/core/Config.cpp`) | 🟠 Both apps read and write the same settings file, and Qafl theme choices change KeePassXC's. | ⚠️ App name `Qafl` → `%APPDATA%\Qafl\`. On first run, if no Qafl config exists, offer a one-time "Import settings from KeePassXC" (copies the ini; never moves it). Needs `src/main.cpp` + a small `Config.cpp` path change (not database logic). |
| **Launch at startup** | `WinUtils.cpp`: Run key named after `qAppName()` | 🟠 Shares the `KeePassXC` Run entry. | Fixed automatically by the app-name change. |
| **Browser integration** | `src/browser/*`: native-messaging host `org.keepassxc.keepassxc_browser`, socket `org.keepassxc.KeePassXC.BrowserServer` | 🔴 Both register the same host. Whichever app saved settings last "owns" the browser, and the second app can't open the socket. | **Keep IDs unchanged** (the KeePassXC-Browser extension hard-codes them, and `src/browser` stays off-limits). **Decision: documentation only.** README and the Qafl docs say: "Enable browser integration in only one app (KeePassXC *or* Qafl)." No in-app warning. |
| **Installer upgrade code** | `src/CMakeLists.txt` `CPACK_WIX_UPGRADE_GUID 88785A72-…` | 🔴 Installing the Qafl MSI would **uninstall KeePassXC** (same product family). | ⚠️ New UpgradeCode GUID and product name `Qafl`. Packaging only. |
| **.kdbx file association** | `share/windows/wix-patch.xml` ProgId `KeePassXC.kdbx` | 🟠 The last installer wins and overwrites the other's association. | ⚠️ ProgId `Qafl.kdbx`. Windows then offers both under "Open with". |
| **Auto-Type global shortcut** | Settings → Auto-Type | 🟡 Both register the same shortcut, so the second one fails silently. | Document it. (Optional later: a UI hint when registration fails.) |
| **SSH agent** | `src/sshagent` | 🟡 Both can add keys to the same agent (duplicates). | Document only. |
| **Group policy keys** | `HKLM\SOFTWARE\Policies\KeePassXC` | 🟢 Admin policies apply to both. | Keep. That's the safer default. |
| **Debug builds** | identifier `-DEBUG` | 🟢 Already separate. | n/a |
| **.kdbx "generator" field / TOTP issuer** | `src/core/Metadata.cpp`, `Totp.cpp` write "KeePassXC" | 🟢 Harmless label. | Leave it (core, off-limits). |
- Translations: `python docs/design/rebrand_translations.py --check` checks the mechanical product-name changes in all 48 TS catalogs. Arabic keeps the localized brand and translates the new About and import copy.

### Phase 6: Release and upstream sync
- README: what changed, that this is an **unofficial AI-assisted fork**, KeePassXC credit, and how to build.
- **Upstream sync, two tracks:**
  - **Normal track (weekly):** a GitHub Action merges `keepassxreboot/keepassxc` `develop`/latest release into a `sync/upstream-YYYY-MM-DD` branch and opens a PR. CI builds and runs all tests, then it's reviewed and merged.
  - **Security fast-track (auto-alert):** a scheduled Action runs every 6 hours and checks upstream for new **releases**, **GitHub Security Advisories**, and "security"/CVE mentions in release notes. On a hit it immediately **opens an issue assigned to the maintainer** (GitHub emails and pushes it to the mobile app) labeled `security`, and opens a ready-to-test merge PR. There's no fixed time promise. The README says: *"Upstream security fixes are merged and released **as fast as possible**. If you need guaranteed response times, use official KeePassXC."* Security PRs skip the design-review queue (they don't touch UI) but must still pass all tests.
  - `SECURITY.md` updated: report Qafl-specific UI issues here, and core vulnerabilities upstream to KeePassXC.
  - Merge-conflict policy: see §12.

---

## 11. Guardrails

- Never edit: `src/crypto`, `src/format`, `src/keys`, `src/core` (database logic), `src/browser` security code, `src/fdosecrets`, `src/sshagent`. If a UI change seems to need it → stop and ask.
- No change may alter *what* is shown around secrets (masking, clipboard clearing, auto-lock). Only *how it looks*.
- **"Copied" toast** only *displays* the existing clipboard-clear timer. It never changes clipboard behavior (what is copied, when it is cleared, or the timeout setting).
- **New-vault defaults** (cipher, KDF and its settings, compression, recycle bin, history limits, all security settings) stay **exactly identical to upstream**. `tests/gui/TestQaflNewVaultDefaults` proves it on every CI run; its expected values were captured from the unmodified upstream wizard and must never be edited to make a Qafl change pass.
- **Animation code** lives only in `src/gui/styles/qafl/` or `src/gui/qafl/`, reached from upstream files by one-line `QAFL-HOOK`s. It respects Windows "Animation effects" off.
- Every phase keeps the full test suite green: **core and GUI tests**.
- GPL license files and original copyright headers stay. New files carry the same GPL header.

---

## 12. Fork isolation (keep upstream merges painless)

Most styling is C++, so we keep our code **out of upstream's files** wherever possible:

1. **New code goes in new files.** Qafl screens live in `src/gui/qafl/<area>/` (§20). The design system lives in `src/gui/styles/qafl/`: `QaflTokens.h` (the token table, mirroring `contrast_check.py`), `QaflPalette.cpp` (light/dark `QPalette`), `QaflPainter.cpp` (rounded controls, focus ring, scrollbar, tabs, row highlight), and `qafl.qss`.
   Buttons must be painted in C++ (QSS-styled widgets can't be animated), so while a Qafl theme is on, `Qafl::adjustAppStyleSheet` drops upstream's `QPushButton` stylesheet rules and keeps all the others. The classic theme is untouched.
2. **Upstream files get tiny hooks only.** For example, in `BaseStyle::drawPrimitive`: `if (Qafl::Painter::drawPrimitive(elem, option, painter, widget)) return;`, one line at the top. Large upstream functions are never edited inline.
3. **Every hook is tagged** `// QAFL-HOOK: <reason>`, so `git grep QAFL-HOOK` lists every touch point. The list also lives in `docs/design/upstream-touchpoints.md`.
4. **Upstream assets are never overwritten.** The new icons are a separate theme (`share/icons/qafl/`), and the stylesheet is an extra file loaded after the upstream ones.
5. **One concern per commit**, so a conflicting upstream change can be resolved or reverted commit by commit.
6. **Merge rule:** outside `src/gui/styles/qafl/`, `src/gui/qafl/`, `share/icons/qafl/` and branding files, upstream wins. Hooks are re-applied by hand if they conflict.
7. **Layout phases (2–4)** have to edit `.ui` files in place (there's no hook mechanism for Qt Designer files). Those are the expected conflict hot spots, so we keep each `.ui` change focused and note it in the touch-points list.

## 13. Brand (logo chosen 2026-11-27, drawn again 2026-12-29)

- **App icon: the letter ق** on the teal tile (`#0B7F63`, radius 58/256). The letter is white and its two dots are
  **mint lock pins** (`#7CF0D0`): they are always coloured, on every size and theme, so the mark is the lock itself.
  The master, `docs/design/qafl-logo/qafl-app.svg`, is the only source of the shape.
- **Two states.** Open: the pins are free (`qafl-app.svg`). Locked: a mint bolt (`#5FE0BD`) lies over both pins on the
  door's deep green `#0A4A40` (`qafl-app-locked.svg`). In between, the bolt covers one pin: about to lock, or working.
- **Small version:** `qafl-app-small.svg` and `qafl-app-locked-small.svg`, placed on a 16px grid so the pins stay two
  separate dots at 16 to 24px. `Qafl::IconTheme::appIcon()` draws it at 24 device pixels or less and the master above that.
- All files are generated by `qafl-logo/tools/build_brand_assets.py`. The mark drawn live by code (`Qafl::Mark` on
  Windows, `DoorMark` on Android) uses the same numbers, and tests compare them with the artwork.
- **Never type the letter as a logo.** Every place that shows the logo draws `icons()->applicationIcon()`.
  `TestQaflLogo` fails if desktop UI code draws a lone ق, and `TestQaflQuickAccess` checks the Quick Access mark.
- **Windows icon:** `qafl-logo/qafl.ico`, 16/20/24/32/40/48/64/128/256px. The 16, 20 and 24 px frames come from
  the small version and the rest from the master; `build_logo_ico.py` checks every frame.
- **Leftover KeePassXC artwork:** the Linux hicolor files under `share/icons/application/` keep their upstream
  names (packaging looks them up by name) but now hold the Qafl tile, tray and document icons. The
  "Based on KeePassXC" credits in About and the README stay.
- **Tray icon (2026-12-29): the ق tile itself**, its state told by the bolt. The padlock is retired: with the new small
  geometry the bolt reads clearly at 16px, and a coloured tile is found faster than one more grey glyph. On a dark
  taskbar the locked tile has a thin light rim (`#2F8F78`).
- **Wordmark:** hand-drawn "Qafl" + "قفل" (no font, so no font license). Arabic checked by a native reader 2026-11-27: reads correctly. **Logo approved.**
- **Avoid:** keyhole in a circle (1Password), shields (Bitwarden), key in a circle (KeePassXC).
- Review sheet: `docs/design/qafl-logo-review.png`. The approved artwork is wired into the app, Windows executable, tray, and About dialog in Phase 5.

## 14. Motion: the lock moves (v3, 2026-12-30)

**The idea.** Qafl's mark is the oldest kind of lock: pins fall by their own weight into a bolt, a key lifts them, the bolt
slides away, and the door opens. The two dots of the ق are the pins. Everything in Qafl that moves is one of these three
parts, and each part means one thing. If a motion cannot be said with these parts, Qafl does not have it.

| Part | It only | It means |
|---|---|---|
| **Pin** (a dot) | rises and falls | something is being checked, or was just done |
| **Bolt** | slides sideways, in from the right and out to the right, as in the logo, also in Arabic | the lock's state changed, or the logo has something to say |
| **Door** (the deep green) | opens by folding into the logo, and closes by covering at once | you went in, or you are out |

The unlock screen is the locked logo at the size of the window. Opening folds it back into the logo's own place, so the
eye is left on the button that locks it again.

### 14.1 Weights and times

| Move | Time | Curve |
|---|---|---|
| Pin rises | 120 ms | `cubic-bezier(.2,.9,.25,1)` |
| Pin falls | 200 ms | falls for 120 ms on `cubic-bezier(.5,0,.9,.5)`, rebounds by 14% of its height, rests |
| Bolt, on the door | 220 ms | `cubic-bezier(.4,0,.1,1)` |
| Bolt and messages, in the logo | 420 ms in, 180 ms out | `cubic-bezier(.2,.9,.25,1)` |
| Door folds | 320 ms | `cubic-bezier(.4,0,.1,1)` |
| Between the first and the second pin | 40 ms | the right pin is always first |

In the logo's 256-unit box a pin rises 48 units. On the door the bolt is a band from y 25 to y 77 across the whole door,
with the end that comes into view rounded, and it carries its two sockets (radius 19) with it, so it can be seen to move.

### 14.2 The moments

| Moment | What moves | Total |
|---|---|---|
| **Opening the vault** | While the key is worked out, the pins take turns rising 26 units and falling, once a second. When it is right: both pins rise (0 to 160), the bolt slides out (60 to 280), the door folds into the logo (200 to 520) and the pins fall home in it. | 520 ms after the vault is ready |
| **Wrong password** | Both pins rise 22 units, find the lock shut and fall back. The bolt, the door and the field stay still; the field's ring turns red and the reason is written under it. | 360 ms |
| **Locking** | The door covers everything in its first frame. Then the bolt slides in and the pins fall into it. | 400 ms |
| **A new vault** | The person builds the lock. The bolt waits with two empty sockets and the pins hang over it. The first pin falls when the password is strong enough, the second when it was typed the same twice, and creating the vault opens the door. | each on its own |
| **First start ever** | The ق is written the way a hand writes it: the ring, the bowl, then the two dots fall. Once per device. | 960 ms |
| **Copied, offline, about to lock** | The bolt comes out of the logo with the words (§23). About to lock: it covers one pin. The copy icon becomes a tick at once and does not travel. | 420 / 180 ms |
| **Saved** | The two pins in the logo rise 14 units and fall, right then left. | 360 ms |
| **A Safety problem fixed** | Its pin sinks until it is level with the others. When it was the last one, the bolt slides over all of them. | 200 ms, then 420 |
| **A passkey used, a login filled from a prompt** | The opening in small, in the logo of that sheet: pins up, bolt out, pins home. | 520 ms |
| **A new code** | Only for the one code a person has opened: its digits fall into place from the right, 24 ms apart. In a list of codes they change at once. | 320 ms |
| Command palette, toast | Fade, as before: 90 ms and 120 ms. | |

### 14.3 What never moves

Hover, press, focus, selection, lists, scrolling, search, tabs, page changes, settings, password fields, switches, strength
meters and filling a page change in the same frame. Something done many times a day has to feel like nothing at all; motion
belongs to the few moments that open, close or finish something.

### 14.4 Rules that protect the person

1. **Typing moves nothing.** Nothing outside the field reacts to a master password being typed, so nobody watching the
   screen learns its length or rhythm. The pins move only after it was submitted, and move the same way for every password,
   key file, hardware key, fingerprint and Windows Hello.
2. **The door tells only what the app already said.** Pins rise fully only once the vault is open; before that the motion is
   the same whatever the answer will be.
3. **Locking covers first and moves after.** No picture of an open vault is used, kept or faded when locking.
4. **The vault is ready before the door moves.** The door is drawn over a vault that already takes keys and clicks. The first
   key, click, touch or wheel ends the motion on the spot and still does its own job. No budget in §21 changes.
5. **One at a time.** A new moment replaces the one that is running, from where it stands.
6. **Off means finished.** With reduced motion, Windows "Animation effects" off, `QAFL_NO_MOTION=1`, High contrast, or a
   phone in power saving, the last frame is shown at once. Every moment is also told in words, so nothing is lost.
7. **Touch.** The phone answers with its own short vibrations, only where the system allows them: confirm when the door
   opens, reject for a wrong password, one tick when the bolt closes.

### 14.5 Where it lives

Windows: `src/gui/styles/qafl/QaflMotion.*` (times and curves), `QaflDoor.*` (the lock and the fold). Phone:
`ui/components/Door.kt` (times, curves, the door and its fold), `QaflMark.kt` (the drawing). Browser: `src/shared/`, with the same names and numbers.
`testqaflmotion` checks the times, both motion settings and that a key ends a motion; `testqaflperf` measures interaction
latency in a synthetic 500-entry vault under Qafl Light and Classic. The clipboard timeout and lock timers keep their
existing behavior.

## 15. Effortless setup (added v0.8)

Goal: from download to the first saved password in under a minute, with no knowledge of "KDBX", "key files" or "KDF".

- **Welcome screen [P3]:** three big choices, *Create a new vault*, *Open an existing vault*, *Import from another app* (Bitwarden, 1Password, CSV, KeePass), with the logo and a short line about what Qafl is.
- **New vault in 2 steps (§17.5):** its name and place, then the password. The advanced choices (key file, hardware key, time to open) are behind "Advanced options", with secure defaults unchanged from KeePassXC. **UI only: the wizard calls the same existing database-creation code.** The defaults must stay exactly identical to upstream, and `tests/gui/TestQaflNewVaultDefaults` checks every one of them (KDF rounds are excluded only because upstream benchmarks them per machine; the target unlock time is checked instead).
- **First-run tips [P3]:** a dismissible empty state in the main window ("Add your first login", "Install the browser extension") instead of a blank list.
- **Import [P4]:** the existing import wizards, restyled and reached from the welcome screen.
- Anything that would need a change outside `src/gui` (for example new import formats) is out of scope unless the owner approves it first.

## 16. Curated customization (added 2026-12-01)

Settings › Appearance offers a small set of tested choices, not endless knobs (mockup: canvas page "Details, unlock, Appearance").

| Option | Choices | Default |
|---|---|---|
| Theme | Light / Dark / Match Windows | Match Windows |
| Accent color | Teal #007866 (proposed in R7, was #0B7F63) · Blue #1F63C4 · Indigo #4B4FC4 · Violet #7442BD · Berry #A8336F · Graphite #4A535B (dark-theme pairs #2CC9A0, #7AABF2, #A3A6F7, #C39DF2, #F294C7, #B9C1C8), plus Custom | Teal |
| Density | Compact / Balanced / Comfortable (replaces View › Compact mode) | Balanced |
| Font + text size | Qafl font / System font; size slider | Qafl font, 100% |
| Icons | Outline / Classic | Outline |
| Item list | Cards / Columns | Cards |
| Corners | Sharp / Medium / Round | Medium |
| Sidebar shows | Favorites, Safety check, Folders, Tags, Recently used, Recycle bin | all but Tags, Recently used |
| Later | Pure-black dark theme, high-contrast theme | |

**Rules**
- Every combination must pass `docs/design/contrast_check.py` (text ≥ 4.5:1, icons and focus rings ≥ 3:1). A test walks all theme × accent × density combinations.
- Presets were checked: white text on each light accent ≥ 4.96:1, each dark accent on the dark surface ≥ 7.05:1.
- **Custom accent:** the app darkens (light theme) or lightens (dark theme) the picked color until it passes, and shows the corrected color in the picker.
- **Warning colors never change:** weak, breached, expired and other security states keep their danger/warning colors in every combination. No preset is red, orange, amber or green, so an accent can never look like a warning.
- Every option has a live preview and "Reset to defaults".

## 17. Where features live (added 2026-12-01)

The toolbar keeps the live logo with the vault's name, search and ⋯ More; + New sits on the list. **The logo is the lock button** (`Ctrl+L` too): its tooltip says when the vault will lock, and the separate lock button and countdown are gone. Nothing KeePassXC can do becomes unreachable:
- **+ New item:** the usual types as tiles, the rarer ones under "More types", a login for a website by its name, and import. Ctrl+N opens the editor directly. **Pasting a message** with a login, a network or a card in it (English or Arabic, with names in front of the values or without) shows which part goes where, passwords behind dots, and one button makes the item. Text without a login is offered as a secure note, and a line that found no place becomes the note of the item, so nothing is lost. Nothing is saved before Save, and nothing pasted stays in the window (`src/gui/qafl/home/QaflPaste.h`, tested by `testqaflpaste`).
- **⋯ at the end of the top bar** opens the list of every command, grouped and searchable (the same list as `Ctrl K` without a question). The old menu with levels inside levels is gone.
- **The icon by the clock (v2.0):** Open Qafl, Quick Access, Make a password, Lock now ("Lock all vaults" once more than one is open), Quit. A click on the icon itself still shows and hides the window. `Qafl::Tray`.
- **Item ⋯ / right-click:** Copy ▸, One-time code ▸, Auto-Type, Open website, Tags ▸, Passkey ▸, SSH agent ▸, Download icon, Duplicate, Expire now, Move up/down, Delete.
- **Folder right-click:** new, edit, duplicate, sort, download all icons, delete. Recycle bin: empty, restore.
- **Ctrl F** and **Ctrl K** both focus the top-bar search field (`Ctrl K` opens the live popover with Favorites, Recent and every action when empty). **Every shortcut stays the same.** **Alt** shows the classic menu bar; View › Show menu bar keeps it on.
- The full action-by-action map is on the canvas page "Where features live".

### 17.1 Settings map (v2.0, `redesign/v3`, Windows step 9)

Most-used first. A page that has one choice everybody makes says it as a **sentence with the choices in it** ("The vault locks after [15 minutes] without use."), and the rows under it are the exceptions. Every row has a title and one line under it. Search finds every row on every page, every word of a sentence, and every item of a list. Config keys did not change.

| Page | The sentence | Sections |
|---|---|---|
| General | Qafl starts … and opens on … | Window (keep running when closed, icon by the clock, start hidden, search from any app) · Items (ask before deleting, suggest a password, suggest usernames, expiring items) · Last vaults |
| Look | | Theme cards · accent, background, rows, zoom, language · List and icons · Site logos · Easier to use (high contrast, less motion, focus outline) |
| Locking and privacy | The vault locks after … What you copy is cleared after … | Opening (Windows Hello, master password) · Also lock when · Hide until I ask |
| Browsers and passkeys | | One switch, the extension, the passkeys of the open vault (§17.3), and the rest only while it is on: browsers · when a site asks · matching · special setups |
| Backup and sync | Changes are saved … Before each save, Qafl … | Sync · Backups (the last ones, emergency sheet) · The vault's file |
| Import and export | | Bring in · Take out · Settings |
| Advanced | | Clicks and copying · Files and updates · Text and list · Window and search · Auto-Type · More (shortcuts, SSH agent, shared folders, each on a page of its own) |
| About Qafl | | What is new, shortcuts, details for a bug report · Built on KeePassXC (and the way to its own look) |

- **One choice for a switch and its number.** "Never / 5 minutes / 10 minutes / Another time…" stands for the KeePassXC switch and the number beside it, which stay alive and hidden and still load and save (`Qafl::Picks`). A stored number that is not on offer gets its own item. `TestQaflSettingsAudit` checks that every KeePassXC option is in exactly one place, that a sentence says what is stored, and that everything survives a reopen and a restart.
- **A row that opens a part of the vault leaves Settings first**, because the vault's own commands rest while Settings shows.
- **Same frame as the vault:** the page list at the window's edge, one sheet beside it, "Back to vault" on top.

### 17.2 Vault settings (v2.0)

Three pages in the same frame: **This vault** (name, what is seen before it is open, deleted items and old versions, saving), **Opening** (one sentence says what opens it, one row for each way, one choice for how long a guess takes with the numbers behind it) and **Advanced** (connected browsers, icons, sharing, commands). Save and Cancel stand under the sheet. Leaving with changes asks once: Save, Drop it, Go on here.

A vault's own color and icon are **one small round sign over its name on the door**, not a frame around the page.

### 17.3 Small windows (v2.0, Windows step 10)

Every small window and every question has **one shape**: a round sheet over the dimmed window it belongs to, no title bar of the system, a title that says what it is, one filled button that does it, quiet ones beside it, and the way out last as plain words. The sheet can be dragged by any empty part of it.

- **Where it lives.** `Qafl::Sheet` (`styles/qafl/QaflSheet`) dresses a dialog from outside, the moment it says its name, so the files of KeePassXC and the guarded folders stay as they are. `src/gui/qafl/windows/` puts what is inside in order: `QaflWindows` for whole windows, `QaflWindowsItem` and `QaflWindowsBrowser` for the ones with parts of their own, `QaflWindowsAnswers` for the buttons of every question. New windows are built with `Windows::Form`.
- **Questions say what happens.** The title is the question, the buttons are the answers ("Delete it", "Keep it"), never Yes and No. A button that loses something is red and is never the one Enter presses.
- **Size.** 420, 500, 560 or 640 px wide (`qaflSheetRoom`), as high as its words. It is never higher than the window under it, unless that one is small, and never past the screen: what is inside scrolls then, and the buttons stay in view.
- **It does not jump.** A line that appears or a part that unfolds makes the sheet grow downwards, and folding it again puts it back where it stood. It opens and closes at once (§14.3).
- **Locking closes it** and whatever it had open, without a question. `Sheet::deleteAfterUse` keeps it alive until a question or a file picker inside it has returned.
- **A folder is one small window** (`Qafl::Folder`): picture, name and the folder it is in. Sharing it as a file is a window of its own; notes, expiry, search, typing and the browser rules unfold under one row. "Same as above" always says what the folder above answers.
- **Passkeys** (`Qafl::Passkeys`): one row each, which goes to its item, with a copy to a file at its end, and a row that brings one in.
- `TestQaflWindows` opens every window and asks every question of the app, checks the shape, and takes the pictures in both languages, every theme and up to 200%.

### 17.4 Taking it back (v2.0)
Moving items or a folder to Deleted, and leaving an item out of Safety, can be taken back for ten seconds. The strip beside the logo says what happened with **Undo** at its end, and Ctrl+Z does the same wherever the keyboard is, except in a field that has typing of its own to undo. What comes back goes to the folder and place it left and is the chosen one again. One thing at a time; locking, closing or leaving the vault ends it (`src/gui/qafl/shell/QaflUndo.h`). When one message follows another, the strip grows or shrinks to the new words instead of jumping.

### 17.5 A new vault (v2.0)

Two questions, then it is there: **what is it called and where is it kept**, and **the one password to remember**. A sheet says that it is ready and what is worth doing now.

- **Places are tiles**, each with what it means: this computer, every folder that something on this computer already syncs (OneDrive, Dropbox, Google Drive and others), a cloud account, somewhere else. The line under them shows the file as it will be. The vault is written there at the end; no file window comes afterwards.
- **A password's strength is said as time** ("Guessed in days. Make it longer."), never as a grade. "Strong" starts where KeePassXC stops warning. **Suggest one** makes six or more random words, shows them, and asks to have them typed once more. The same two fields are in Vault settings › Opening (`Qafl::NewPassword`).
- **What is missing is said beside the field that misses it**, not in a window. Until then the pins hang over the bolt (§14.2).
- **Backups** are offered switched on for the first vault and for one that several devices can change. The answer is Qafl's one setting for it, and it is written only when the vault is made.
- **The encryption page is gone, its values are not.** Cipher, KDF and memory are KeePassXC's own; the one choice that matters, the time to open, is under "Advanced options".
- **An empty vault is not a blank list:** "Bring my passwords" or "Add one" (`Qafl::EmptyPlace`), and in every folder what to do there.
- Both wizards (new vault, import) are built from `vault/QaflWizardParts`: the door beside the page, the step line, tiles, and the buttons in one order.

### 17.6 When the file is the trouble (v2.0)

A door that stays shut for a reason that is not the password says so in the password's place, with the way out first (`Qafl::DoorTrouble`). The lock over it does not move.

- **The file is not where it was:** where it was, and whether its folder is there or its drive is away. "Look for it" takes what Qafl knows about the vault along to the new place, "Forget this vault" takes it off the list. When the file comes back, the door works again by itself.
- **The file cannot be read:** Qafl looks for backups and tries the newest ones with the key that was just given, and says from when the first one that opens is and that later changes are not in it. "Open the backup" puts a copy of it in the vault's place. **Nothing is deleted:** the damaged file stays beside it under a new name, and the backup stays a backup. One that cannot be tried opens as a copy of its own.
- **Not its business:** a wrong password, a missing hardware key, a file that another app holds, a vault from a newer or much older app. Those keep their own words.
- Windows Hello keeps its key when the file is the trouble.

## 18. Identity C: "Mashrabiya + Warm night" (chosen by the owner 2026-12-01)

Goal: Qafl must not look like any other password manager. The identity comes from two things the owner chose:
- **The lock.** The wooden pin lock of ancient Egypt is among the oldest known lock designs. Its pin-tumbler idea lives on in the cylinder locks on most doors today (Linus Yale's 19th-century design was based on it). Say "among the oldest", never "the oldest": Mesopotamian finds may be as old.
- **The mashrabiya.** The carved wooden window screen of Arab houses lets people inside see out without being seen. That is what Qafl does for passwords.

**Colors** (all pairs checked with the contrast_check formula)

| Token | Light (warm sand) | Dark (night teal) |
|---|---|---|
| bg.window | #F7F4EE | #0D1919 |
| bg.surface | #FFFDF9 | #122121 |
| bg.surface-alt (grouped rows) | #F5F1E9 | #182A2A |
| bg.control / hover | #EFE9DF / #E6DED1 | #1E3333 / #284141 |
| border.subtle / strong | #E8E1D5 / #D3C8B6 | #223737 / #2E4545 |
| border.input (≥ 3:1) | #857B6C (4.1:1) | #6F837F (3.7:1) |
| text.primary / secondary | #1F1B16 / #5E574D (7.0:1) | #E6EEEC / #9DB1AD (7.4:1) |
| text.selected-secondary | #5E574D | #B4C7C3 |
| warning / its note | #7A4B00 / #FBEFD3 | #F2C14E / #33290F |
| danger / its note | #A6261C / #FBE4E1 | #F6A29A / #3A1D1B |
| warning.icon | #A86C00 | #F2C14E |
| the door / raised / quiet words | #0A4A40 / #12604F / #D5F2E7 | #0B3D35 / #14564A / #D5F2E7 |
| bolt / pins | #5FE0BD / #7CF0D0 | same |
| accent (more confident teal) | #007866, white text 5.4:1 | #2CC9A0, text #04261C 7.7:1 |
| accent.subtle / selected text | #DDF1E9 / #0A5C4E (6.7:1) | #16382F / #A7F0D6 (9.8:1) |
| brass (favorite star, crest ring only) | #8A6A28 (4.95:1) | #CDB27A (8.1:1) |

- **Locked 2026-12-01:** warm sand is the light theme and night teal is the dark theme. Cool grey (light) and cool charcoal (dark) stay available as **Settings › Look › Background: Warm · Cool**. They use the section 2 neutrals with the same accent.
- Cool grey uses #596167 for selected-row secondary text, and cool charcoal uses #B3BBC0. Cool grey keeps the #B87500 warning icon.
- **Brass is never a status color.** It is close to the warning amber, so it is used only for favorite stars and the thin ring around the ق crest. Warnings (weak, breached, expired) keep their own colors and an icon.

**The mashrabiya lattice**
- **Pattern L1 (locked), a turned-wood grid:** straight bars, a round bead where bars cross, and a spindle bulge in the middle of each bar. **32px cells with a 1.33px line**, so it reads as woodwork, not graph paper (canvas board "L1 at 24px vs 32px"). L2 (diagonal) and L3 (tight spindles) were rejected. **No star motifs**: the earlier two-overlapping-squares star resembles Rub el Hizb, a Quran section marker, and was removed.
- **Only in brand moments:** unlock, empty states, onboarding, About, and the Home greeting corner. **Never behind data**, never behind text, at 14% (light) / 20% (dark) of the accent, faded out toward the content.
- **Lock motion:** §14.

**Shape and type**
- The ق crest (approved app icon) sits in the vault switcher and title bar.
- Letter tiles are octagons (corners cut at 24%) in all three apps. Arabic titles get one letter.
- **Tiles always use the coloured tile palette, never a beige or neutral tile** (owner decision). Both light themes share the same palette. The table also shows the Night teal palette. `contrast_check.py` checks every Neutrals option for CIE76 ΔE ≥ 11 from `bg.window` and `bg.surface`, ΔE ≥ 7 from `accent.subtle`, and letter contrast ≥ 4.5:1.

  | Hue | Light bg / letter | Dark bg / letter |
  |---|---|---|
  | lagoon (replaces teal, which vanished on the teal selection) | #CBE6EE / #0F5566 | #1D4A5A / #B9E6F5 |
  | blue | #D8E8F9 / #194D7F | #1F3B55 / #B2D9FD |
  | indigo | #E0E5FB / #393E88 | #2B3153 / #C6CEFF |
  | violet | #EEE5FA / #5B3A8A | #382D52 / #DCC8FF |
  | pink | #F8E3EF / #822F63 | #492D41 / #F4BCD9 |
  | red | #FADCD8 / #8A2E28 | #4A2A2A / #F6B8B2 |
  | orange (stronger, the old one looked beige on sand) | #FCDFC6 / #7A3D0C | #493521 / #F5D0A3 |
  | green | #DCEFD6 / #2F5A26 | #2F4526 / #C9E6BD |

- The selected item in the list has a 3px teal bar at its start edge until the joined row replaces it (`redesign/v3`, Windows step 4).
- **Display font:** Qafl Display (§3) for every title in both languages. Reem Kufi stays only for the Arabic greeting on Home until that page is rebuilt.

**Home (default view)**
- Shows the greeting, the safety score with "Open Safety check", backup / 2FA / auto-lock status, recently used items (each with Fill), and favorites.
- Setting: the sentence on **Settings › General** (default Today).
- **Name:** asked once on Home ("What should Qafl call you?", Save / Not now). It is stored in Qafl's app settings on this computer, **never in the vault**. With no name the greeting is just "Good evening" / "مساء الخير". The greeting follows the local time: morning, afternoon or evening.

**Details header:** Fill (Auto-Type) is the primary button, followed by Edit and ⋯. Favorites are a brass star.

Mockups: canvas page "Identity C". The A/B/C options stay on "Identity options (C chosen)".

## 19. Menus (identity C, added 2026-12-01)
Applies to every QMenu in Qafl themes (right-click menus, toolbar dropdowns, the long menus behind "More"). Drawn by the Qafl style; upstream `.ui` files are not edited. Mockup: "Menus" page on the design canvas.

- **Surface:** `bg.elevated` (#FFFDF9 / #182A2A), 1 px `border.strong`, 6 px padding.
- **Corners and shadow:** Windows 11: ask DWM for rounded corners (8 px, "round" preference) and keep the native popup shadow. Windows 10, Linux, macOS: square corners + border. No translucent/painted shadows (slow layered windows, flicker over Remote Desktop).
- **Rows:** 32 px high. Hover/current pill inset 6 px, radius 5, `bg.control-hover`. Icons 16 px in one 28 px column on every item (checkmark replaces the icon for checkable items; empty slot keeps alignment). Shortcut end-aligned, 12 px, `text.secondary`, always LTR.
- **Sections:** 12 px semibold `text.secondary` headers ("Copy", "Item", "Vault") instead of bare dividers. One divider only, before the destructive group.
- **Destructive:** Delete and similar are always last, after a divider, text and icon in `danger` (#C23434 / #F47C7C).
- **Info line (item menus):** non-clickable block on `bg.surface-alt` at the top: password age + strength, code seconds left, last used. Password age comes from the entry history (last version with a different password); without history it reads "Item changed …". Never shows a secret.
- **Type-to-filter:** menus with 10+ items. Typing shows a filter field at the top, removes non-matching rows from that menu only (actions shared with the toolbar are untouched), underlines the match, shows "3 of 18". Esc clears, second Esc closes. Short menus keep normal letter (mnemonic) navigation.
- **Keyboard:** native arrows / Enter / Esc / submenu arrows, mirrored in RTL. A 2 px accent ring on the current row appears only after keyboard navigation (focus-visible); mouse hover shows the pill only.
- **Motion:** menus open and close immediately (§14).
- **Contrast (script-checked):** text 16.9 / 12.7, shortcuts 7.0 / 6.6 (5.5 / 5.7 on the pill), danger 5.4 / 5.7, focus ring vs pill 4.2 / 6.1.

---

## 20. Code layout (added v1.0)

| Folder | Holds |
|---|---|
| `src/gui/styles/qafl/` | The design system only: tokens, palette, painter, motion, icons, type, metrics, secret dots, cards, dialogs, menus, `qafl.qss`. |
| `src/gui/qafl/shell/` | Main window frame, sidebar, command palette, keyboard shortcuts. |
| `src/gui/qafl/home/` | Home screen and item list. |
| `src/gui/qafl/entry/` | Item view and in-place editor, type cards, site logos. |
| `src/gui/qafl/settings/` | Settings pages, one file per page. |
| `src/gui/qafl/vault/` | Vault settings, cloud sign-in. |
| `src/gui/qafl/safety/` | Safety check and its analysis. |
| `src/gui/qafl/windows/` | What is inside the small windows and questions (§17.3). |
| `src/gui/qafl/updater/` | Signed updater and the pinned release key. |
| `src/gui/qafl/onboarding/` | Welcome, unlock and first-run screens. |

Rules:
- **No file over 1,500 lines.** Split along the classes or pages already in it. Helpers that two files share go in a private `<Name>_p.h`.
- **A screen never defines its own colours, sizes or fonts.** It reads them from `Tokens`, `Metrics` and `Type`. A size used twice becomes a `Metrics` token.
- **Restyling a widget after a property change** goes through the one `Qafl::repolish()` helper, never a hand-written unpolish/polish pair.
- **Translation contexts don't change when code moves.** A split keeps every `tr()` call in its old context, so no Arabic string is lost. CI runs the translation audit on every push.

---

## 21. Speed budgets (added v1.0)

Qafl has to feel instant. These budgets are measured on a 10,000-item vault (5,000 where noted). Tests in `tests/gui/TestQaflPerf.cpp` and its neighbours enforce them. A test may retry a measurement up to three times, so a busy machine doesn't fail it, but a budget is never raised to make a change pass.

| Moment | Budget | Enforced by a test |
|---|---|---|
| Unlock (after key derivation) to a painted list | under 50 ms | from Qafl 1.3 |
| One search keystroke | p95 under 8 ms | from Qafl 1.3 (today: under 16 ms) |
| Theme switch | under 100 ms | from Qafl 1.3 |
| Safety summary refresh (5,000 items) | p95 under 5 ms | yes |
| Scrolling | no frame over 16 ms | not yet |
| Cold start to the unlock screen | under 300 ms | enforced < 600 ms in-process (CI: 1,200 ms); ~160 ms measured idle |

- Key derivation time is the user's security setting and is never counted against a budget.
- Expensive work (logo decoding, Safety analysis, backup scans) runs off the GUI thread on a snapshot, never on live database objects.
- `QAFL_TRACE=1` logs timings for named steps. It never logs item names, URLs or anything from the vault.

---

## 22. Keyboard first (added v1.0)

Everything can be done without a mouse, and the keyboard is never a second-class path.

- **Every action is in the command palette** (Ctrl+K), with its shortcut shown on the right.
- **Shortcuts are visible:** in menus, tooltips and the Keyboard shortcuts sheet (Ctrl+/). A shortcut that isn't listed there doesn't exist.
- **Focus is always visible** after keyboard use: the 2 px accent ring from §4. Mouse clicks don't show it.
- **No dead ends:** Esc always closes or backs out of the current layer, and focus returns to where it came from.
- **Tab order follows reading order,** mirrored in RTL.
- **Typing in the list starts a search;** Enter opens the selected item; Ctrl+C / Ctrl+B copy password / username, exactly as in KeePassXC, so existing habits keep working.

## 23. The door: rules all three apps share (added v2.0)

This section is what a person building one app needs from the other two. The interactive design it comes from has 250
screens and states; the build order is in the project's build plan. Where an older section differs, this one wins.

**The idea.** Qafl means lock, and its first letter ق carries two dots. The dots are lock pins, the bolt slides over them,
and everything that belongs to locking looks like that lock: the logo, the unlock screen, the main button.

**Say it once**
1. **One filled green per screen.** It is the bolt-shaped main button. Everything else is a quiet filled button or words.
2. **Groups, not cards.** Rows that belong together are one block cut by thin gaps. No outlines, no divider lines.
3. **A row is the button.** Clicking a field copies it; the copy icon only shows that. Dragging still selects text.
4. **Tell it beside the logo.** Saved, merged, offline, syncing, copied, about to lock: one short message at a time slides
   out of the logo, the more important one wins, and nothing covers the page. It never takes the focus.
5. **The logo is the lock.** Pressing it locks. Open, about to lock and locked look different without reading a word.
6. **The door is deep green in both themes.** Unlock, first run and the locked state use `door.*`, never the accent.
   Where there is something to choose or fill in, the door stands beside the page and holds the lock and one sentence (first
   run, a new vault, import); in a narrow window it lies above the page. The bars of the window follow it.
7. **A sentence first.** Every settings page and every empty page starts by saying in one plain sentence what it is.
8. **Amber means "yours to look at", red means "you will lose something".** Nothing else is amber or red.

**Numbers**

| | Windows | Browser | Phone |
|---|---|---|---|
| Group: outside / inside corner, gap | 14 / 5, 2px | 14 / 5, 2px | 22 / 7, 3dp |
| Main button | 34px, bolt 9 → 20 | 34 or 38px, bolt 9 → 20 | 54dp, bolt 12 → round |
| Quiet button and field | 34px, radius 10 | 34px, radius 10 | 54dp, radius 16 |
| Letter tile | octagon, 24% cut | octagon, 24% cut | octagon, 24% cut |
| Groups sit on | `bg.surface-alt` on the page | the surface that is not the page's | `card` on `screen` |
| Motion | §14 | §14 | §14 |

**Where it lives**

| | Windows | Browser | Phone |
|---|---|---|---|
| Colours | `QaflTokens.h` | `src/shared/tokens.css` | `ui/theme/QaflTheme.kt` |
| Sizes | `QaflMetrics.h` | `src/shared/tokens.css` | `ui/theme/QaflMetrics.kt` |
| Fonts | `QaflType.cpp`, `share/fonts/qafl` | `tokens.css`, `public/fonts` | `ui/theme/QaflType.kt` |
| The mark | `QaflMark.h`, `QaflIsland.h` | `mark()` in `src/shared` | `ui/components/QaflMark.kt`, `Crest.kt` |
| Groups | `QaflRows.h` | grids with a 2px gap in `popup.css`, `options.css` | `GroupCard`, `groupedRow` in `Common.kt`, `ItemRow.kt` |
| Shapes | `Painter::boltPath`, `Painter::drawPlace` | `--radius-bolt` | `boltShape()`, `TileShape` |

A colour, a font file, the logo's numbers and a word that all three show change in **all three apps in one pull request**.
Everything else belongs to one app.

**What must stay true**
- The vault is ready before anything moves (§21 budgets), nothing moves with reduced motion or High contrast, and typing a
  master password moves nothing (§14.4).
- A message never adds, shows or hides a widget on Windows: something new under a resting mouse counts as activity and
  would keep the vault open. The island paints its words instead.
- Codes, card numbers, dates, addresses and passwords read left to right inside Arabic.
- Every string exists in English and Arabic; every saved setting keeps its key and its meaning.
- Text pairs 4.5:1, icons and edges that matter 3:1, checked by a test in each app.
