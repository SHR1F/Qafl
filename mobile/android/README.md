# Qafl for Android

The Android app: Kotlin and Jetpack Compose on top of the Rust core in
`../qafl-core`, reached through the UniFFI bindings in `../qafl-ffi`. The
design is `docs/design/MOBILE.md` (v0.2) and its mockups.

- Package `app.qafl` (debug builds install as `app.qafl.debug`, so they sit
  beside a release build).
- minSdk 28, target 35, 64-bit only (arm64-v8a and x86_64).
- Minimal network permissions: `INTERNET` and `REQUEST_INSTALL_PACKAGES` are
  used only to check GitHub for Qafl updates and install updates verified
  against the Qafl release key. `ACCESS_NETWORK_STATE` stays removed, and CI
  checks the APK's requested permissions.
- Debug builds only in this repository: there is no release signing config.

## What you need

| Tool | Version |
| --- | --- |
| JDK | 17 |
| Android SDK | platform 35, build-tools 35 (Android Studio installs these) |
| Android NDK | 27 or newer (Android Studio: SDK Manager, SDK Tools, NDK) |
| Rust | 1.100.1 or newer, with `rustup target add aarch64-linux-android x86_64-linux-android` |
| cargo-ndk | `cargo install cargo-ndk --version 4.1.2 --locked` |

Point `ANDROID_HOME` at the SDK and `ANDROID_NDK_HOME` at the NDK folder
(for example `%LOCALAPPDATA%\Android\Sdk\ndk\27.2.12479018` on Windows).

## Build and test

From `mobile/android`:

```sh
./gradlew testDebugUnitTest       # JVM tests: bindings, contrast, screenshots
./gradlew assembleDebug           # app/build/outputs/apk/debug/app-debug.apk
./gradlew connectedDebugAndroidTest   # on a phone or emulator
```

On Windows use `gradlew.bat` in place of `./gradlew`.

The build runs Rust itself:

1. `cargoHost` builds `qafl-ffi` for your computer. UniFFI reads it to write
   the Kotlin bindings (`app.qafl.core`), and the JVM tests load it.
2. `cargoNdk` builds `libqafl_ffi.so` for both phone ABIs.
3. `copyFonts` copies Qafl's own fonts (made by `docs/design/build_fonts.py`)
   and their OFL licence, unmodified from `share/fonts/qafl`.

## Screenshots

Every screen has a Roborazzi test that captures it in light and dark,
English and Arabic, at font scale 1.0 and 2.0. To write the images:

```sh
./gradlew testDebugUnitTest -Proborazzi.test.record=true
```

They land in `app/src/test/screenshots/`. CI uploads them as the
`qafl-android-screenshots` artifact, next to the `qafl-android-debug-apk`.
