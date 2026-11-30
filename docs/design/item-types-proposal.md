# Batch 13 proposal: item types + recovery codes (needs owner approval)

This decides how new data is **stored in the vault**, so it is hard to change later. Nothing is built until it's approved.

## Goal
Item types (Login, Card, Identity, Secure Note, API key, Wi-Fi, SSH key) with their own fields and icons, plus recovery codes in Login items. Vaults must open and stay usable in KeePassXC, KeePassDX and Strongbox, and must not lose data if edited there.

## Recommended storage (simple and readable everywhere)

| What | Stored as | Why |
|---|---|---|
| The item's **type** | A hidden entry *custom data* key `Qafl.Type` = `card` / `identity` / … (KDBX 4). Missing = Login. | Invisible in other apps (no clutter); KeePassXC already stores its own markers this way. KDBX 3.1 vaults: fall back to a normal field `Qafl Type`. |
| Type fields | **Normal custom fields with plain English names**: `Card number`, `Cardholder`, `Expiry`, `CVV`, `PIN`, `Network name (SSID)`, `Wi-Fi password`, `API key`, `API secret`, … | Other apps show them as ordinary fields, so nothing is hidden or lost. Names stay English in the file; Qafl shows translated labels (Arabic in the Arabic UI). |
| **Sensitive** fields | The same fields with KeePass's **protected** flag on (masked, encrypted in memory) | Exactly like passwords, as approved. Sensitive list: card number, CVV, PIN, API secret, Wi-Fi password, passport / ID / licence numbers, security answers. |
| **Recovery codes** | One protected field `Recovery codes`, one code per line; a used code is stored as `✓ ` + code | Still readable and copyable in any other app (the ✓ means something there too). Qafl shows checkboxes, crosses used ones out, "6 of 10 left", and warns at 2 or fewer. |
| SSH key | KeePassXC's existing SSH Agent format (attachment + its settings) | Keeps KeePassXC's SSH agent working; nothing new. |

Every change goes through the normal entry edit path, so history and "modified" behave as usual.

## Alternative (not recommended)
**KeePassDX / KPEntryTemplates format** (`_etm_` fields + a "Templates" group of template entries in the vault). Pro: KeePassDX would show the same typed form. Con: adds a "Templates" group and many hidden `_etm_` fields to every vault, KeePassXC and Strongbox show them as clutter, and the format is underspecified. We can add an *import* of `_etm_` templates later without changing our storage.

## Safety (owner rule: secrets get extra review + their own tests)
- Sensitive fields are masked by default and follow the existing hide-password settings; copy only through the existing copy path (clipboard clear timer unchanged).
- Tests: every sensitive field is stored protected; never appears in search, the Ctrl+K palette, logs or tooltips; round-trip save → reopen in a fresh process keeps type, fields and protection; editing in "KeePassXC mode" (classic) loses nothing.
- No new network calls; no secret ever leaves the existing clipboard/auto-type paths.

## Questions for the owner
1. Approve the **recommended storage** (custom data type marker + plain English fields + protected flag)? Or prefer the KeePassDX template format?
2. Recovery codes as **one protected multi-line field with `✓ ` for used codes**? (Alternative: one field per code, `Recovery code 1…10`, with the used list in hidden custom data. More structured, but uglier in other apps.)
3. Low-codes warning threshold: **2 or fewer** left (as in the roadmap)?
