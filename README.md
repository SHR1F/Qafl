# Qafl · قفل

**A Windows-first password manager for local KeePass vaults, with a redesigned interface in English and Arabic.**

[See the interface](#interface) · [Windows testing status](#windows-testing-status) · [Design](DESIGN.md) · [بالعربي](docs/README.ar.md)

> [!WARNING]
> Qafl is an unofficial, AI-assisted fork of [KeePassXC](https://github.com/keepassxreboot/keepassxc), not affiliated with or endorsed by its team. Qafl is in development. There is no public release yet, and test builds are unsigned. Use a disposable vault with made-up entries, not your real passwords. For day-to-day use today, use [official KeePassXC](https://keepassxc.org/download).

## Interface

![Qafl Home in dark mode, showing the vault sidebar, search, and a safety summary for a demo vault](docs/screenshots/current/qafl-home-dark.png)

| First launch · Light | Settings · العربية |
| :---: | :---: |
| ![Light-theme Qafl welcome screen](docs/screenshots/current/qafl-welcome-light.png) | ![Qafl settings in Arabic with a right-to-left layout](docs/screenshots/current/qafl-settings-arabic.png) |

These are Windows screenshots with demo data, not concept art. The screenshots are from the [development build](https://github.com/SHR1F/Qafl/actions/runs/47080857914); they illustrate the interface, not release readiness.

## What Qafl changes

- **Vault navigation:** Home, All items, Favorites, and Safety check, with a separate details panel.
- **English and Arabic:** Right-to-left layouts when Arabic is selected, plus light and dark themes.
- **Local vaults:** Qafl uses the encrypted KeePass `.kdbx` format from KeePassXC. A local vault can be used without a Qafl account.

## Windows testing status

Windows is the first target. Follow progress in [GitHub Actions](https://github.com/SHR1F/Qafl/actions/workflows/qafl-ci.yml) and check [Releases](https://github.com/SHR1F/Qafl/releases) for public releases. CI artifacts are for testing and may expire. Don't disable Windows or antivirus protections to run one.

For a first test, create a new disposable vault, add a made-up login, search for it, then lock and reopen the vault. Leave your existing vault untouched. If you also use KeePassXC, leave browser integration disabled in Qafl during testing: the apps use the same extension connection.

## Build, contribute, and report bugs

- Read the [design specification](DESIGN.md) and [roadmap](docs/design/ROADMAP.md) for Qafl-specific decisions.
- See [build prerequisites](INSTALL.md) and the [Windows CI workflow](.github/workflows/qafl-build-windows.yml) for the current Windows build.
- Report a Qafl UI bug in [Issues](https://github.com/SHR1F/Qafl/issues), in Arabic or English. Include your Windows version, build or commit, and steps using demo data. Never include passwords, recovery codes, or vault files.

## Credits and license

Qafl builds on KeePassXC. Thanks to the KeePassXC team and everyone who contributed upstream. The repository's Sponsor link supports the original KeePassXC team. The code is licensed under GPL version 2 or 3; see [COPYING](COPYING) for the license and third-party notices.
