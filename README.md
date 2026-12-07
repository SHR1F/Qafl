<div align="center">

<img src="docs/design/qafl-logo/qafl-app.svg" alt="Qafl" width="76" height="76" />

# Qafl · قفل

**A calm, modern, zero-knowledge password manager for Windows — built on KeePassXC's KDBX 4 engine, natively designed for English and Arabic (RTL).**

[![License: GPL v2/v3](https://img.shields.io/badge/License-GPL--2.0%20%2F%20GPL--3.0-097B60.svg)](COPYING)
[![Vault Format: KDBX 4](https://img.shields.io/badge/Vault-KDBX%204%20(Argon2id%20%2B%20AES--256%20%2F%20ChaCha20)-1D4ED8.svg)](DESIGN.md)
[![Built with Qt 6 & C++20](https://img.shields.io/badge/Built%20with-Qt%206%20%2F%20C%2B%2B20-41CD52.svg)](INSTALL.md)
[![Languages: EN & Arabic RTL](https://img.shields.io/badge/Languages-English%20%2B%20العربية%20RTL-B45309.svg)](docs/README.ar.md)
[![Zero-Knowledge](https://img.shields.io/badge/Privacy-Zero--Knowledge%20%26%20Offline--First-0F766E.svg)](https://shr1f.github.io/Qafl/privacy.html)

[Website](https://shr1f.github.io/Qafl/) · [Releases](https://github.com/SHR1F/Qafl/releases) · [Privacy Policy](https://shr1f.github.io/Qafl/privacy.html) · [Design Spec](DESIGN.md) · [بالعربية](docs/README.ar.md)

</div>

> [!NOTE]
> Qafl is an independent, open-source fork of [KeePassXC](https://keepassxc.org/) and is not affiliated with or endorsed by the KeePassXC team. Your `.kdbx` vault files stay 100% compatible with KeePassXC, KeePassDX (Android), and Strongbox (iOS). Pre-release Windows builds are currently unsigned; test with a backup copy before relying on pre-release builds for critical vaults.

---

## Interface

<div align="center">
  <img src="docs/screenshots/main-night-dark.png" alt="Qafl Night Dark vault workspace with unified folders, brand icons, and details panel" width="100%" />
</div>

| Warm Light · English | العربية · Right-to-Left |
| :---: | :---: |
| ![Qafl Warm Light vault workspace](docs/screenshots/main-warm-light.png) | ![Qafl Arabic RTL vault workspace](docs/screenshots/main-arabic-warm-light.png) |

| Modern 10-Section Settings · Dark | 111 Built-in Offline Brand Icons |
| :---: | :---: |
| ![Qafl Appearance Settings with theme previews, accent presets, density, and live zoom](docs/screenshots/settings-appearance-dark.png) | ![Qafl built-in offline full-color brand icons gallery](docs/screenshots/brand-gallery-dark.png) |

---

## Key Features

- **Zero-Lag Unlock & Native Performance:** Asynchronous off-UI-thread Argon2id vault unlock, DPR-cached Mashrabiya lattice surfaces, and 60 FPS motion-gated micro-interactions (automatically honoring Windows reduced-motion settings).
- **Modern Vault Workspace:** Clean 3-pane desktop shell with Home, All items, Favorites, Safety Check, Pinned Searches, Browser & passkeys, unified color-coded folders, 1Password-grade click/hover-to-copy rows, collapsible Notes/Attachments/History cards, and `Ctrl+K` Command Palette with live TOTP codes.
- **111 Built-in Full-Color Offline Brand Icons:** Recognizes popular domains locally on-device with zero network requests (optional website logo fetching is off by default), plus crisp letter tiles for private/intranet entries.
- **Personalization & Accessibility:** Live Interface Zoom (`85%–150%`, `Ctrl++` / `Ctrl+-` / `Ctrl+0`), `Comfortable` and `Compact` density modes, 4 WCAG AA verified Accent presets (`Teal`, `Blue`, `Indigo`, `Slate`), Warm/Cool neutral surfaces, AAA High Contrast Light/Dark themes, and 10-section instant-apply Settings with live search.
- **100% Native Arabic (RTL) & English (LTR):** First-class Arabic translations audited in CI (`scripts/i18n_audit.py`), full RTL mirroring (directional icons, balanced centered settings, trailing-edge toggle switches, isolated LTR passwords/URLs/TOTP codes), and bundled IBM Plex Sans / IBM Plex Sans Arabic / IBM Plex Mono typography.
- **Browser & Passkeys Hub + Offline QR 2FA Auto-Scanner:** Native KeePassXC-Browser extension integration (encrypted local X25519 + XSalsa20-Poly1305 channel), live Passkey management, and offline `ZXing`-powered QR 2FA enrollment — auto-detects `otpauth://` QR codes straight off your screen, clipboard, or image file completely in RAM with immediate pixel-buffer scrubbing.
- **Zero-Knowledge Hybrid Local + Cloud Sync & Rolling Backups:**
  - **Flexible Storage Modes:** Switch freely anytime between **Local only**, **Cloud + Local (Recommended)**, and **Cloud only** (encrypted temporary cache wiped on lock/close).
  - **4 Sync Backends:** Instant 1-click Synced Folders (local OneDrive, Dropbox, Google Drive for Desktop, iCloud Drive, and Syncthing desktop folders with Windows Cloud Files pin checks), direct Google Drive (`drive.file` visible `Qafl/` folder) and Dropbox via OAuth 2.0 + PKCE with Windows DPAPI encrypted token storage, and self-hosted WebDAV / Nextcloud.
  - **Conflict-Safe 3-Way Merging & Rolling Backups:** Every save writes atomically locally first, keeps rolling timestamped `.qafl-backups/` (with non-destructive *Restore as a copy*), and merges concurrent edits via entry-level timestamps without losing password history.

---

## Security & Privacy Guarantees

- **Zero-Knowledge by Architecture:** Qafl has no backend servers, no user accounts, no analytics, and no telemetry. Master passwords, key files, and plaintext entries never leave your device.
- **Proven Cryptography:** Standard KDBX 4 format (`AES-256` or `ChaCha20`, `Argon2id` KDF, `HMAC-SHA-256`) powered by Botan 3.
- **Protected Credentials:** Cloud OAuth tokens and WebDAV app passwords are encrypted with Windows DPAPI (`CryptProtectData`), never written to `qafl.ini`, logs, or `.kdbx` custom data.
- **Optional Network Features Only:** Online HIBP breach checks use k-anonymity (5-character SHA-1 prefix only) and run strictly on demand. Full details are published in our [Privacy Policy](https://shr1f.github.io/Qafl/privacy.html).

---

## Building from Source (Windows · MSYS2 UCRT64)

### 1. Install MSYS2 UCRT64 Dependencies

```bash
pacman -S --needed \
  mingw-w64-ucrt-x86_64-toolchain \
  mingw-w64-ucrt-x86_64-cmake \
  mingw-w64-ucrt-x86_64-ninja \
  mingw-w64-ucrt-x86_64-qt6-base \
  mingw-w64-ucrt-x86_64-qt6-svg \
  mingw-w64-ucrt-x86_64-qt6-tools \
  mingw-w64-ucrt-x86_64-botan \
  mingw-w64-ucrt-x86_64-libgcrypt \
  mingw-w64-ucrt-x86_64-minizip \
  mingw-w64-ucrt-x86_64-qrencode \
  mingw-w64-ucrt-x86_64-zxing-cpp \
  mingw-w64-ucrt-x86_64-zlib
```

### 2. Optional: Enable 1-Click Bundled OAuth Credentials

To compile with your own desktop OAuth Client IDs (so Settings hides the custom credential fields behind a collapsed disclosure):

```bash
cp cmake/QaflOAuthConfig.cmake.example cmake/QaflOAuthConfig.cmake
# Edit cmake/QaflOAuthConfig.cmake (gitignored, never committed)
```

### 3. Configure, Build & Test

```bash
cmake -S . -B build -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DWITH_TESTS=ON \
  -DWITH_GUI_TESTS=ON \
  -DKPXC_FEATURE_DOCS=OFF

cmake --build build --parallel
ctest --test-dir build --output-on-failure
python scripts/i18n_audit.py --check-qm build
```

For MSVC + vcpkg CI builds, see [`.github/workflows/qafl-build-windows.yml`](.github/workflows/qafl-build-windows.yml) and [`INSTALL.md`](INSTALL.md).

---

## Contributing & Reporting Issues

- Read [`.github/CONTRIBUTING.md`](.github/CONTRIBUTING.md) and the [Design Specification](DESIGN.md).
- Report bugs or suggest features via [GitHub Issues](https://github.com/SHR1F/Qafl/issues) in **English or Arabic** (never attach real vaults, passwords, or recovery codes).
- Report security vulnerabilities privately per [`SECURITY.md`](SECURITY.md).

---

## Credits & License

Qafl is built on [KeePassXC](https://keepassxc.org/). We are grateful to the KeePassXC team and all upstream contributors for their cryptographic engine, KDBX 4 implementation, and browser integration protocol.

Licensed under the GNU General Public License v2 or v3. See [`COPYING`](COPYING) for full license terms and third-party notices (including Lucide icons, IBM Plex fonts, and ZXing-C++).
