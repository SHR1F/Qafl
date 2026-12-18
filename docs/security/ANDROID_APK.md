# Installing and checking the Qafl Android app

Qafl for Android is distributed as a signed APK on the [GitHub releases page](https://github.com/SHR1F/Qafl/releases), not through Google Play. It needs Android 9 or later.

## Install

1. On your phone, open the latest release and download `Qafl-Android-<version>.apk`.
2. Open the file. Android asks once whether your browser or file manager may install apps; allow it, then tap **Install**.

## Update

Qafl connects to GitHub only to check for and download Qafl updates — never for vault data, sync, or analytics. It checks at most once every 24 hours on start, or when you tap **Settings › About › Check for updates**.

Before installing, Qafl downloads the release's `SHA256SUMS.txt` and `SHA256SUMS.txt.sig` alongside `Qafl-Android-<version>.apk`, verifies the Ed25519 signature against the embedded Qafl release public key (`docs/security/qafl-release-key.pem`), verifies the APK's SHA-256 digest, and verifies that the APK's signing certificate matches the installed app with a higher version code. If any check fails, the files are deleted and nothing is installed.

You can still download an APK manually and install it over the old one: your settings stay. Android accepts an update only when it is signed with the same key as the installed app. If it refuses one, don't uninstall Qafl to get around it: check the APK first.

## Check that an APK is genuine

The APK is listed in the release's `SHA256SUMS.txt`, which is signed with the Qafl release key (the release notes have the commands).

You can also check the APK's own signing certificate with `apksigner` from the Android SDK build tools:

```
apksigner verify --print-certs Qafl-Android-<version>.apk
```

The certificate SHA-256 digest must be:

```
5b32e11947567bd2a91363d05794dc7f132478d93b0aa0b84eeda81de6ac85c6
```

The release build stops if an APK is signed with any other key or requests unexpected permissions. Network access (`INTERNET`) is used only to check for and download verified Qafl updates from GitHub.
