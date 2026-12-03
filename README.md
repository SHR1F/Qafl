# Qafl

Qafl (قفل, “lock”) is an open-source desktop password manager with a redesigned interface for KeePass-compatible `.kdbx` vaults. [Based on KeePassXC](https://github.com/keepassxreboot/keepassxc), with thanks to the KeePassXC team and contributors.

**Enable browser integration in only one app (KeePassXC or Qafl).** Both apps use the same browser extension connection. If you use both apps, give them different global Auto-Type shortcuts and avoid adding the same keys to the same SSH agent twice.

> [!WARNING]
> **Qafl (قفل) — work in progress, not ready for use.**
> This is an **unofficial**, AI-assisted UI redesign fork of [KeePassXC](https://github.com/keepassxreboot/keepassxc). It is not affiliated with or endorsed by the KeePassXC team.
> There are no releases yet. To manage your passwords today, use [official KeePassXC](https://keepassxc.org).
> Design plan: [DESIGN.md](DESIGN.md). Everything below this notice is the original KeePassXC README.
>
> The Sponsor button supports the original KeePassXC team.

## Installing the 0.1 beta on Windows (when it is released)

The beta installer and portable zip are **not code-signed yet** (signing comes with v1.0 through a free open-source signing program). Because of that, Windows shows a warning:

1. **Download only from this repository's Releases page.** Compare the file's SHA-256 checksum with the one in the release notes (PowerShell: `Get-FileHash .\Qafl-*.msi`).
2. When **"Windows protected your PC"** (Microsoft Defender SmartScreen) appears, click **More info**, check that the app name is Qafl, then click **Run anyway**.
3. If **Smart App Control** is turned on (Windows 11), it blocks unsigned apps and offers no "Run anyway". Please wait for the signed v1.0 instead of turning Smart App Control off just for Qafl.

**Beta: keep a backup of your vault.** Your vault is a normal `.kdbx` file and still opens in KeePassXC.

Report bugs in [Issues](../../issues) (Arabic or English; never paste passwords or vault files). Ideas and questions go to [Discussions](../../discussions).

## How Qafl keeps you safe

Qafl uses KeePassXC's encrypted KDBX format. It can open a local vault offline without a Qafl account. Keep a separate backup and try the beta with sample entries before trusting it with a real vault.

Some features do go online. Fetch site logos can contact websites, and you can switch it off in General settings. Browser integration can share approved entries with the connected browser extension; leave it disabled if you don't need it.

## KeePassXC upstream reference

[![OpenSSF Best Practices](https://bestpractices.coreinfrastructure.org/projects/6326/badge)](https://bestpractices.coreinfrastructure.org/projects/6326)
[![TeamCity Build Status](https://ci.keepassxc.org/app/rest/builds/buildType:\(project:KeepassXC\)/statusIcon)](https://ci.keepassxc.org/?guest=1)
[![codecov](https://codecov.io/gh/keepassxreboot/keepassxc/branch/develop/graph/badge.svg)](https://codecov.io/gh/keepassxreboot/keepassxc)
[![GitHub release](https://img.shields.io/github/release/keepassxreboot/keepassxc)](https://github.com/keepassxreboot/keepassxc/releases/)

[![Matrix community channel](https://img.shields.io/matrix/keepassxc:matrix.org?label=Community%20channel)](https://app.element.io/#/room/#keepassxc:mozilla.org)
[![Matrix development channel](https://img.shields.io/matrix/keepassxc-dev:matrix.org?label=Development%20channel)](https://app.element.io/#/room/#keepassxc-dev:mozilla.org)

[KeePassXC](https://keepassxc.org) is a modern, secure, and open-source password manager that stores and manages your most sensitive information. You can run KeePassXC on Windows, macOS, and Linux systems. KeePassXC is for people with extremely high demands of secure personal data management. It saves many different types of information, such as usernames, passwords, URLs, attachments, and notes in an offline, encrypted file that can be stored in any location, including private and public cloud solutions. For easy identification and management, user-defined titles and icons can be specified for entries. In addition, entries are sorted into customizable groups. An integrated search function allows you to use advanced patterns to easily find any entry in your database. A customizable, fast, and easy-to-use password generator utility allows you to create passwords with any combination of characters or easy to remember passphrases.

## Quick Start

The [QuickStart Guide](https://keepassxc.org/docs/KeePassXC_GettingStarted.html) gets you started using KeePassXC on your Windows, macOS, or Linux computer using pre-compiled binaries from the [downloads page](https://keepassxc.org/download). Additionally, individual Linux distributions may ship their own versions, so please check your distribution's package list to see if KeePassXC is available. Detailed documentation is available in the [User Guide](https://keepassxc.org/docs/KeePassXC_UserGuide.html).

## Features List

KeePassXC has numerous features for novice and power users alike. Our goal is to create an application that can be used by anyone while still offering advanced features to those that need them.

### Core Features

* Create, open, and save databases in the KDBX format (KeePass-compatible with KDBX4 and KDBX3)
* All information is encrypted at rest and never exposed outside the program
* Store sensitive information in entries that are organized by groups
* Password generator
* Search for entries
* TOTP storage and generation
* YubiKey/OnlyKey challenge-response support
* Auto-Type passwords into applications
* Browser integration with Google Chrome, Mozilla Firefox, Microsoft Edge, Chromium, Vivaldi, Brave, and Tor-Browser
* Support for passkeys using the browser integration
* Entry icon download
* Import databases from CSV, 1Password, Bitwarden, Proton Pass, and KeePass1 formats

### Advanced
* Database reports (password health, HIBP, and statistics)
* Database export to CSV, XML, and HTML formats
* TOTP storage and generation
* Field references between entries
* File attachments and custom attributes
* Entry history and data restoration
* Command line interface (keepassxc-cli)
* SSH Agent integration
* FreeDesktop.org Secret Service (replace Gnome keyring, etc.)
* Additional encryption choices: Twofish and ChaCha20

For a full list of changes, read the [CHANGELOG](CHANGELOG.md) document. \
For a full list of keyboard shortcuts, see [KeyboardShortcuts.adoc](./docs/topics/KeyboardShortcuts.adoc)

## Building KeePassXC

Detailed instructions are available in the [Build and Install](./INSTALL.md) page and in the [Wiki](https://github.com/keepassxreboot/keepassxc/wiki/Building-KeePassXC).

## Contributing

We are always looking for suggestions on how to improve KeePassXC. If you find any bugs or have an idea for a new feature, please let us know by opening a report in the [issue tracker](https://github.com/keepassxreboot/keepassxc/issues) on GitHub, or join us on [Matrix community channel](https://matrix.to/#/!zUxwGnFkUyycpxeHeM:matrix.org?via=matrix.org) or [Matrix development channel](https://matrix.to/#/!RhJPJPGwQIFVQeXqZa:matrix.org?via=matrix.org), or on IRC in [Libera.Chat](https://web.libera.chat/) channels #keepassxc and #keepassxc-dev.

You may directly contribute your own code by submitting a pull request. Please read the [CONTRIBUTING](.github/CONTRIBUTING.md) document for further information.

Contributors are required to adhere to the project's [Code of Conduct](CODE-OF-CONDUCT.md).

## Generative AI

Generative AI is fast becoming a first-party feature in most development environments, including GitHub itself. If the majority of a code submission is made using Generative AI (e.g., agent-based or vibe coding) then **we will document that in the pull request.** All code submissions go through a rigorous review process regardless of the development workflow or submitter.

## License

KeePassXC code is licensed under GPL-2 or GPL-3. Additional licensing for third-party files is detailed in [COPYING](./COPYING).
