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

Use an elevated PowerShell session on a test machine without an existing Qafl installation. The
MSI installs per machine and can upgrade an earlier Qafl package. Start in `build-installer` and
pass the path to the MSI you built.

```powershell
$msi = (Resolve-Path '.\Qafl-2.8.0-snapshot-x86_64.msi').Path
$smoke = Join-Path ([IO.Path]::GetTempPath()) ("Qafl-MSI-" + [guid]::NewGuid())
New-Item -ItemType Directory -Path $smoke | Out-Null
$target = Join-Path $smoke 'app'
$reg = @('HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\*',
         'HKLM:\SOFTWARE\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall\*')
$shortcut = Join-Path ([Environment]::GetFolderPath('CommonPrograms')) 'Qafl\Qafl.lnk'
if ((Get-Process Qafl -ErrorAction SilentlyContinue) -or (Test-Path $shortcut) -or
    (Get-ItemProperty $reg -ErrorAction SilentlyContinue | Where-Object DisplayName -eq Qafl)) {
    throw 'Use a machine without an existing Qafl installation or running Qafl process.'
}

$argsInstall = "/i `"$msi`" /qn /norestart /l*v `"$smoke\install.log`" " +
               "INSTALL_ROOT=`"$target`" AUTOSTARTPROGRAM=0 ADDTOPATH=0 LAUNCHAPPONEXIT=0"
$install = Start-Process msiexec.exe -ArgumentList $argsInstall -Wait -PassThru
if ($install.ExitCode -ne 0) { throw "Install exited $($install.ExitCode). See $smoke\install.log." }

try {
    $entry = Get-ItemProperty $reg -ErrorAction SilentlyContinue | Where-Object DisplayName -eq Qafl
    if (-not $entry.DisplayIcon -or -not (Test-Path $shortcut)) { throw 'Missing Qafl uninstall icon or shortcut.' }
    $exe = Join-Path $target 'Qafl.exe'
    $shortcutTarget = (New-Object -ComObject WScript.Shell).CreateShortcut($shortcut).TargetPath
    if ($shortcutTarget -ne $exe) { throw "The Qafl Start-menu shortcut targets $shortcutTarget." }
    foreach ($file in 'Qafl.exe', 'keepassxc-proxy.exe', 'share\licenses\COPYING',
                     'share\licenses\LICENSE.GPL-2', 'share\licenses\LICENSE.GPL-3') {
        if (-not (Test-Path (Join-Path $target $file))) { throw "Missing file $file." }
    }

    $env:QT_COMMAND_LINE_PARSER_NO_GUI_MESSAGE_BOXES = '1'
    $start = [Diagnostics.ProcessStartInfo]::new($exe, '--help')
    $start.WorkingDirectory = $target
    $start.UseShellExecute = $false
    $start.RedirectStandardOutput = $true
    $app = [Diagnostics.Process]::Start($start)
    $output = $app.StandardOutput.ReadToEndAsync()
    if (-not $app.WaitForExit(30000)) { $app.Kill(); throw 'Qafl --help timed out.' }
    $output.GetAwaiter().GetResult() | Set-Content "$smoke\help.txt"
    if ($app.ExitCode -ne 0 -or -not (Select-String -Path "$smoke\help.txt" `
        -Pattern '^Qafl - cross-platform password manager' -Quiet)) {
        throw "Qafl --help failed. See $smoke\help.txt."
    }
} finally {
    $remove = Start-Process msiexec.exe -ArgumentList "/x `"$msi`" /qn /norestart /l*v `"$smoke\uninstall.log`"" `
        -Wait -PassThru
    if ($remove.ExitCode -ne 0) { throw "Uninstall exited $($remove.ExitCode). See $smoke\uninstall.log." }
    if ((Test-Path (Join-Path $target 'Qafl.exe')) -or (Test-Path $shortcut) -or
        (Get-ItemProperty $reg -ErrorAction SilentlyContinue | Where-Object DisplayName -eq Qafl)) {
        throw 'Uninstall left Qafl application files, a shortcut, or an uninstall entry.'
    }
}
```

Keep the installer logs and help output in the smoke directory. To review the visible branding,
open the MSI interactively on the test machine and inspect the icon, wizard artwork and Qafl license
heading before cancelling Setup.
