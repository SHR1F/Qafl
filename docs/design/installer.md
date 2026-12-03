# Qafl Windows installer

Qafl uses CPack and WiX 3 for the Windows MSI. The same Windows build can produce a portable ZIP.
Build in MSYS2 UCRT64 with the project's Qt 6 and library dependencies already installed. Put
WiX 3's `candle.exe` and `light.exe` on `PATH`, or set `WIX` to the WiX installation directory.

## Build and package

From PowerShell, set `$env:MSYSTEM = 'UCRT64'` and open `C:/msys64/usr/bin/bash.exe -l`.
Set QAFL_SOURCE to the absolute path of the Qafl checkout (in MSYS2 path form). Run the following in that shell. The explicit CA bundle uses the local MSYS2 package and avoids
a configure-time download. If the prefix differs, point `SSL_CA_BUNDLE` at its local CA bundle.

```bash
cd "$(dirname "$QAFL_SOURCE")"
mkdir -p build-installer
cd build-installer
cmake -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCRYPTO_DLL=C:/msys64/ucrt64/bin/libcrypto-4-x64.dll \
  -DOPENSSL_DLL=C:/msys64/ucrt64/bin/libssl-4-x64.dll \
  -DSSL_CA_BUNDLE=C:/msys64/ucrt64/etc/ssl/certs/ca-bundle.crt \
  -DKPXC_FEATURE_BROWSER=ON -DKPXC_FEATURE_DOCS=OFF \
  -DKPXC_FEATURE_FDOSECRETS=ON -DKPXC_FEATURE_NETWORK=ON \
  -DKPXC_FEATURE_SSHAGENT=ON -DKPXC_FEATURE_UPDATES=OFF \
  -DWITH_GUI_TESTS=ON -DWITH_TESTS=ON -DWITH_X11=ON "$QAFL_SOURCE"
ninja

cpack -G WIX
# Optional portable artifact
cpack -G ZIP
```

Reconfigure older build directories before packaging to pick up this configuration.

Look for `Qafl-<version>-<architecture>.msi` in `build-installer`. The package configuration
adds the Qafl license introduction and bundles KeePassXC credits and both original GPL texts
under `share/licenses`. With offline docs disabled, Setup creates the Qafl Start-menu entry
without the two offline help shortcuts. The MSI uses the Qafl product and upgrade identities,
icon, artwork and Apps & Features name from the Windows packaging assets. Browser integration
keeps `keepassxc-proxy.exe` and the existing native-messaging identifiers.

Run the GUI gate from `build-installer`.

```bash
(
  cd tests/gui
  export PATH=/c/msys64/ucrt64/bin:$PATH QAFL_NO_MOTION=1
  failed=0
  for suite in testqafl*.exe testgui.exe; do
    "./$suite" -platform offscreen || failed=1
  done
  exit "$failed"
)
```

## Verify the MSI

The [Windows workflow](../../.github/workflows/qafl-build-windows.yml) runs the
[installer smoke test](../../.github/qafl/windows-installer-smoke.ps1) on a disposable hosted runner.
It checks the installed files, the common Start Menu shortcut and its target, and the icon registered
by Windows Installer for Add/Remove Programs. It starts the GUI with disposable settings, then
uninstalls Qafl and checks for leftover files, shortcuts and registration. Check `ci-logs/installer`
in the failed job's log artifact when diagnosing a failure.

After the gate passes, the workflow publishes unsigned test artifacts with `COMMIT.txt` and
`SHA256SUMS.txt`. The portable ZIP includes `.portable`, which makes Qafl keep its settings alongside
the executable. CI compares the Qafl executable inside the ZIP to the executable it launched from
the MSI. Use the test artifacts with disposable vaults.
