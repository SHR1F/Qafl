<div align="center">

<img src="docs/design/qafl-logo/qafl-app.svg" alt="Qafl" width="88" height="88" />

# Qafl · قفل

**A calm, fast password manager for Windows, Android and your browser, in English and Arabic.**
Built on KeePassXC. Your vault is a standard KDBX 4 file that stays on your devices.

[![Latest release](https://img.shields.io/github/v/release/SHR1F/Qafl?label=Download&color=0B7F63)](https://github.com/SHR1F/Qafl/releases/latest)
[![License: GPL v2 or v3](https://img.shields.io/badge/License-GPL--2.0%20%2F%20GPL--3.0-0B7F63.svg)](COPYING)
[![Vault: KDBX 4](https://img.shields.io/badge/Vault-KDBX%204-1D4ED8.svg)](#security-in-plain-words)
[![English and Arabic](https://img.shields.io/badge/Languages-English%20%C2%B7%20%D8%A7%D9%84%D8%B9%D8%B1%D8%A8%D9%8A%D8%A9-B45309.svg)](docs/README.ar.md)

[**Download**](https://github.com/SHR1F/Qafl/releases/latest) · [Website](https://shr1f.github.io/Qafl/) · [What's new](CHANGELOG.md) · [Privacy](https://shr1f.github.io/Qafl/privacy.html) · [بالعربية](docs/README.ar.md)

</div>

<br />

<div align="center">
  <img src="docs/screenshots/desktop/main-dark.png" alt="Qafl for Windows in the dark theme: sidebar, item list, and an item with its one-time code" width="100%" />
</div>

## What is Qafl?

Qafl (قفل, Arabic for "lock") is an open-source password manager with three parts that share one vault:

| | What you get |
|---|---|
| **Windows app** | Your vault, Safety Check, one-time codes, passkeys and Quick Access. The center of Qafl. |
| **Browser extension** | Fills and saves logins in Chrome, Edge, Brave and Firefox, talking only to the Windows app on your PC. |
| **Android app** | Your vault on your phone, with autofill on the keyboard and fingerprint unlock. |

Every part works fully in **English and Arabic**, right to left included.

Qafl is an independent fork of [KeePassXC](https://keepassxc.org/). It is not affiliated with or endorsed by the KeePassXC team. Your `.kdbx` files keep opening in KeePassXC, KeePassDX, Strongbox and other KeePass apps.

## Windows app

- **Home and Safety Check:** a safety score; weak, reused, old and exposed passwords; logins still on `http://` with a one-click switch to https; and items worth adding a one-time code or passkey to.
- **Quick Access:** a keyboard shortcut opens a small search box from anywhere. It lists your recently used items before you type, and copies or fills in one step.
- **Clear item view and editor:** Fill, Open site and Edit come first, any field copies with one click, and every change is kept in history.
- **One-time codes and passkeys:** live codes in their own list, set up by pasting a link or scanning a QR code on your screen, offline.
- **Settings you can find:** grouped by what you are looking for, one sentence per option, with search across every page.
- **Backups and sync:** rolling local backups, plus optional sync through a synced folder (OneDrive, Dropbox, Google Drive, iCloud, Syncthing), Google Drive, Dropbox or WebDAV. Changes from two devices are merged, not overwritten.
- **Your look:** light, dark and high-contrast themes, zoom from 85% to 150%, and three row densities.

| Light · English | العربية · right to left |
| :---: | :---: |
| ![Qafl for Windows in the light theme](docs/screenshots/desktop/main-light.png) | ![Qafl for Windows in Arabic, right to left](docs/screenshots/desktop/main-arabic.png) |

<div align="center">
  <img src="docs/screenshots/desktop/home-dark.png" alt="Qafl Home in the dark theme: what needs attention and recently used items" width="100%" />
</div>

## Browser extension

- **The right account, every time.** When you type or pick an account on a sign-in page, the next step offers only that account's password. If none is saved, it says so instead of offering another account.
- **One click signs you in.** Pick a login and Qafl fills each step and presses Continue and Sign in, once per step. It stops for CAPTCHAs, passkeys, sign-up and payment pages. You can turn it off for all sites or for one.
- **Menu in the field:** your best matches first, full keyboard control, and search across the whole vault.
- **A two-pane popup:** your logins on the left and the selected one on the right, with copy buttons, its one-time code and Open and fill. Search, the generator and a new item sit in the header.
- **No access prompts.** Once the extension is connected, the Windows app never stops you with an "allow access?" window. Logins you mark as denied are still never sent.
- **Locked? It says so.** When Qafl is locked, the popup tells you and unlocks through the Windows app.
- **Save and update:** after a successful sign-in, choose which login to update or save a new one. A suggested strong password is saved right away.
- **One-time codes and passkeys** from your vault, on the page that asks for them.
- **Your language:** Automatic, English or العربية in Settings. The page's language never decides.

| Popup · dark | Popup · Arabic |
| :---: | :---: |
| <img src="docs/screenshots/extension/popup-dark.png" alt="Qafl extension popup in the dark theme: logins on the left, the selected login with its one-time code on the right" width="420" /> | <img src="docs/screenshots/extension/popup-arabic.png" alt="Qafl extension popup in Arabic, right to left" width="420" /> |
| **Menu: only the account you are signing in to** | **Locked: unlock in the Windows app** |
| <img src="docs/screenshots/extension/menu-account-light.png" alt="Qafl menu offering only the account being signed in to" width="320" /> | <img src="docs/screenshots/extension/popup-locked-light.png" alt="Qafl extension popup when Qafl is locked" width="420" /> |

## Android app

- **Fast unlock** with your master password or fingerprint. Your vault shows first, and Safety Check runs after it.
- **Autofill on the keyboard:** up to five matching accounts, best first, always with a way into Qafl. Two-step sign-ins remember the account from the first page, and the one-time code is copied after a fill.
- **Safety Check and one-time codes** in their own tabs, built for vaults with hundreds of items.
- **Shortcuts:** long-press the app icon for search, new item and generator, or add the Qafl tile to Quick Settings.
- **Local vaults, verified in-app updates.** Your vault stays wherever you keep it, such as Google Drive or a synced folder, and keeps access across app updates. Qafl uses the network only to check GitHub for new releases and download updates, verifying each APK against the Qafl release signature and signing certificate before installing.

| Vault | Safety Check | Unlock in Arabic | Autofill in Arabic |
| :---: | :---: | :---: | :---: |
| <img src="docs/screenshots/android/vault-light.png" alt="Qafl for Android, vault tab" width="200" /> | <img src="docs/screenshots/android/safety-light.png" alt="Qafl for Android, Safety Check" width="200" /> | <img src="docs/screenshots/android/unlock-arabic-dark.png" alt="Qafl for Android unlock screen in Arabic" width="200" /> | <img src="docs/screenshots/android/autofill-arabic-dark.png" alt="Qafl for Android autofill sheet in Arabic" width="200" /> |

## Download and install

Everything is on the [**Releases page**](https://github.com/SHR1F/Qafl/releases/latest). Each release has a `SHA256SUMS.txt` signed with the Qafl release key, and its notes show how to check a download.

**Windows 10 or 11 (64-bit)**
1. Download `Qafl-Setup-<version>-x64.exe` and run it. To use Qafl without installing it, take `Qafl-<version>-win64-portable.zip` instead.
2. The installer isn't code-signed yet, so Windows SmartScreen may warn you. Check the file against `SHA256SUMS.txt`, then choose **More info › Run anyway**.
3. Open your existing `.kdbx` file, or create a new vault.

**Browser extension (Chrome, Edge, Brave)**
1. Download `Qafl-Browser-<version>-chromium.zip` and unzip it to a folder you'll keep.
2. Open `chrome://extensions` (or `edge://extensions`), turn on **Developer mode**, choose **Load unpacked** and pick that folder.
3. In the Qafl Windows app, open **Settings › Autofill & browser** and turn on your browser. Then click **Connect** in the extension's popup.

**Firefox:** until the extension is on addons.mozilla.org, `Qafl-Browser-<version>-firefox.zip` loads only as a temporary add-on from `about:debugging`, and Firefox removes it when it restarts.

**Android 9 or later**
1. On your phone, download `Qafl-Android-<version>.apk` and open it. Allow your browser to install apps when Android asks, then tap **Install**.
2. Open your vault file from wherever it lives, for example a synced folder.
3. Qafl checks GitHub for updates and verifies the release signature before installing (**Settings › About › Check for updates**). You can also install a newer APK manually over the old one. [How to check that the APK is genuine](docs/security/ANDROID_APK.md).

## Security in plain words

- **No account, no server, no tracking.** There are no Qafl servers, no sign-up, no analytics and no crash reporter. Your master password and your passwords never leave your devices unencrypted.
- **Standard, proven encryption.** Vaults are KDBX 4 files (AES-256 or ChaCha20, with Argon2 key derivation), the same format KeePassXC uses. Qafl never weakens your key derivation settings to unlock faster.
- **The extension only talks to your own PC.** It reaches the Windows app through the browser's local messaging, over an encrypted channel. Its menu runs in the extension's own frame and accepts a click only when it's fully visible. It asks before filling into a frame from another site, and the page never sees anything beyond the fields being filled.
- **Little network use, all of it visible.** The Windows app checks GitHub for new versions (you can turn this off in Settings), and connects otherwise only for features you turn on: sync, website icons, and the leaked-password check, which sends just the first 5 characters of a password's hash. The Android app connects only to GitHub to check for and download Qafl updates, and verifies the Qafl release signature before installing.
- **Signed releases.** `SHA256SUMS.txt` is signed with the Qafl release key, and the in-app updater refuses anything unsigned. The Android APK is always signed with the same key, whose fingerprint is in [ANDROID_APK.md](docs/security/ANDROID_APK.md).

Found a security problem? Please report it privately as [SECURITY.md](SECURITY.md) describes, not in a public issue.

## Arabic support

Arabic isn't an afterthought. Every screen in all three parts is translated and laid out right to left, with passwords, addresses and codes kept left to right so they read correctly. Qafl uses IBM Plex Sans Arabic, and CI checks that every new string has an Arabic translation. There's a full README in Arabic at [docs/README.ar.md](docs/README.ar.md).

## Build from source

The repository holds all three parts:

| Folder | What's in it |
|---|---|
| `src/`, `share/`, `tests/` | The Windows app (Qt 6, C++) |
| `browser-extension/` | The browser extension (TypeScript, Manifest V3) |
| `mobile/` | The Android app (Kotlin and Jetpack Compose on a Rust core) |

**Windows app.** CI builds with MSVC and vcpkg; see [qafl-build-windows.yml](.github/workflows/qafl-build-windows.yml) and [INSTALL.md](INSTALL.md). With MSYS2 UCRT64:

```bash
pacman -S --needed mingw-w64-ucrt-x86_64-{toolchain,cmake,ninja,qt6-base,qt6-svg,qt6-tools,botan,libgcrypt,minizip,qrencode,zxing-cpp,zlib}

cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DWITH_TESTS=ON -DWITH_GUI_TESTS=ON -DKPXC_FEATURE_DOCS=OFF
cmake --build build --parallel
ctest --test-dir build --output-on-failure
```

**Browser extension** (Node.js):

```bash
cd browser-extension
npm ci
npm run typecheck && npm test
npm run build
```

**Android app** (JDK 17, Android SDK 35, NDK 27 or newer, Rust and cargo-ndk). [mobile/android/README.md](mobile/android/README.md) has the full setup.

```bash
cd mobile/android
./gradlew testDebugUnitTest
./gradlew assembleDebug
```

## Contributing

- Bug reports and ideas are welcome in [GitHub Issues](https://github.com/SHR1F/Qafl/issues), in English or Arabic. Never attach a real vault, password or recovery code.
- Before opening a pull request, read [CONTRIBUTING.md](.github/CONTRIBUTING.md) and the design system in [DESIGN.md](DESIGN.md). Keep each pull request to one topic, add tests, and give every new string an Arabic translation.
- The vault engine (`src/core`, `src/crypto`, `src/format`, `src/keys`, `src/streams` and a few more) stays as close to KeePassXC as possible, and CI guards it. Changes there need a clear reason.

## Credits and license

Qafl stands on [KeePassXC](https://keepassxc.org/), and on KeePassX and KeePass before it. Thank you to the KeePassXC team and every upstream contributor for the vault engine, the KDBX 4 implementation and the browser protocol that Qafl builds on.

Like KeePassXC, Qafl is free software under the GNU General Public License, version 2 or 3. See [COPYING](COPYING) for the full terms and the licenses of bundled parts, including Lucide icons, IBM Plex fonts and ZXing-C++.
