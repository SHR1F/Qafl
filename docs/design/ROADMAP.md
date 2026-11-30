# Qafl roadmap (approved by the owner 2026-11-30)

**Positioning:** the most beautiful, easiest and smartest password manager that is free, open-source, offline-first, needs no account, and is great in Arabic. Vaults stay KeePassXC-compatible (`.kdbx`, open in KeePassXC, KeePassDX, Strongbox).

## Rules for all new code
- **Core locked, rest free.** `src/crypto`, `src/format`, `src/keys`, the `.kdbx` format and browser-integration security stay KeePassXC's code. Everything above is ours to design and build. New data (item types, favorites…) is stored as normal entry fields/attributes so files stay compatible. A core change is only ever an explicit owner exception.
- **Secrets:** anything that shows, copies, exports or sends a secret gets extra review and its own tests. Secrets are never logged.
- **Offline:** smart features work offline. **No new network calls** without the owner's OK.
- Every batch: all tests green, screenshots in light, dark and Arabic; Codex codes, Claude designs, reviews and commits.

## 0. Finish current follow-ups (now)
| Batch | What |
|---|---|
| 8b | Card fixes: one copy icon (username/password/URL), × close, collapsible "Searches and Tags", plain password row, "Auto-Type". |
| 9 | Arabic auto-mirroring: RTL layout when the UI language is RTL (small, upstreamable). |
| 10 | Legacy icons: outline versions (approved map) + "Classic" switch. |
| 11 | **Rebrand to Qafl + coexistence** (approved logo; own config folder with one-time import from KeePassXC, own installer UpgradeCode, `Qafl.kdbx` ProgId, own single-instance lock). From here on everything says Qafl and runs next to KeePassXC. |

## 1. Premium feel
| Batch | What |
|---|---|
| 12 | **Letter tiles** (rule approved 2026-11-30): shown for entries using the default icon #0 with no custom/website icon; setting "Letter tiles: Default-icon entries / Always / Never"; custom icons always win; groups never. Always 2 letters: one word = first two letters ("GitHub" → "Gi"), two+ words = initials ("Cedar Health" → "CH"), same for Arabic; empty title keeps the key icon; stable soft color per name (8 colors, contrast-checked); date section headers as an optional sort; favorites (stored as a tag). |
| 13 | **Item types:** Login, Card, Identity, Secure Note, API key, Wi-Fi, SSH key. Type-specific fields and icons, stored as attributes. **Sensitive fields** (card number, CVV, PIN, API secret, Wi-Fi password, …) are **protected, masked attributes**, exactly like passwords. **Recovery codes** as a first-class Login field: each code is a protected attribute with a "used" checkbox, used codes are crossed out, a "6 of 10 left" counter, and a warning when 2 or fewer are left. |
| 14 | **Quick search palette (Ctrl+K, in-app only, no global system hotkey):** fuzzy search across items and actions, copy from the keyboard. |
| 15 | **New Item flow:** pick a type, then a clean form with live strength; replaces the old entry dialog in the Qafl theme. **"Add more" field menu:** text, URL, email, date, phone, one-time password (KeePassXC's existing TOTP setup), security questions, section, attach file (existing attachments). **Security questions:** the question is plain text; the answer is generated randomly (existing generator) and stored as a protected, masked attribute. |
| 16 | **"Sign in with <other item>":** link a login to e.g. the Google item using KeePassXC's existing entry references. The card shows the linked item's title and icon; clicking jumps there. Only the title is shown; the linked item's secrets are never shown or copied through the link. |
| 17 | **Onboarding + unlock/welcome:** create a vault in under a minute with the same safe defaults as upstream (existing guardrail test); **set up and explain automatic backups** (KeePassXC's existing backup option); a calm unlock card and recent vaults. **Printable emergency sheet** (print or PDF, offline): where the vault is, where the backups are, whether a key file is used, and what to do if the PC is lost. **No secrets are ever printed** (a test proves it). |
| 18 | **Fast upstream security sync** (before any public build): weekly merges from KeePassXC and an automatic alert within 6 hours of an upstream security release, so no beta user ever runs a version missing an upstream security fix. |

**→ Public 0.x beta** after batch 18: test builds for real users and a feedback channel. This also builds the release history that code signing needs.

## 2. Smart (all offline)
| Batch | What |
|---|---|
| 19 | **Watchtower page:** weak, reused, old and expiring passwords, entries without 2FA, logins with few recovery codes left. Built on KeePassXC's existing health checks; the existing breach check stays opt-in as today. |
| 20 | **2FA hints:** a bundled offline list of sites that support 2FA (source and license checked first); "This site supports 2FA" hint in the card and in Watchtower. The list updates only with app releases. |
| 21 | **Guided imports** from 1Password, Bitwarden and Chrome (KeePassXC's importers underneath), plus a cleanup step: duplicates, weak and reused passwords, empty entries. **After import:** warn that the export file contains plaintext passwords and help the user delete it (they confirm; the file goes to the Recycle Bin). |
| 22 | **Account safety summary in the card:** password strength, 2FA saved, recovery codes saved, password age. Plus polished dialogs: generator, settings, reports and entry editor. |

**→ Motion polish pass (batch 23)** once the main screens are built: one pass over all transitions, tested by the owner in daily use. All motion code stays in `src/gui/styles/qafl/` and respects Windows "animations off".

## 3. Trust
| Batch | What |
|---|---|
| 24 | **Perfect Arabic + English:** full string review by a native reader, RTL audit of every screen, Arabic-friendly fonts and numerals. |
| 25 | **"How Qafl keeps you safe" page** in the app and README: offline, no account, KeePassXC crypto, what is and isn't sent anywhere. (Upstream security sync moved to batch 18.) |

## 4. Ship v1.0
Windows installer and portable zip, **code-signed through SignPath Foundation's free OSS signing**. Its requirements: automated CI builds, MFA on the accounts, and a prior public release, which the 0.x beta provides. Also release notes, a website/README with screenshots, and a feedback channel.

## 5. Later
Mobile story: start by documenting the KeePassDX (Android) and Strongbox (iOS) workflows with the same vault. macOS and Linux builds. Browser extension polish (KeePassXC-Browser stays compatible).
