# Qafl fast local loop (Phase 0.5): build with MSYS2 UCRT64 and optionally run the app or the tests.
# GitHub CI (MSVC) stays the final check; this is only for quick design iteration on your PC.
#
#   .github\qafl\local-build.ps1              build only (incremental: only changed files)
#   .github\qafl\local-build.ps1 -Run         build, then open the app (light theme)
#   .github\qafl\local-build.ps1 -Run -Theme dark      or -Theme rtl  (Arabic, right-to-left)
#   .github\qafl\local-build.ps1 -Test        build, then run all tests
#
# The app always runs with a throwaway settings folder and a copy of share\demo.kdbx
# (password "secret"), so it never touches your real KeePassXC settings or databases.
# Known local-only difference: testcli/testNonAscii fails with MinGW (non-English command-line
# text becomes "??"); it passes on GitHub's MSVC build.
param(
    [switch] $Run,
    [ValidateSet('light', 'dark', 'rtl')] [string] $Theme = 'light',
    [switch] $Test,
    [string] $Msys = 'C:\msys64'
)
$ErrorActionPreference = 'Stop'
$repo  = (Resolve-Path "$PSScriptRoot\..\..").Path
$build = Join-Path (Split-Path $repo) 'build-msys'      # next to the repo, never inside it
$bash  = Join-Path $Msys 'usr\bin\bash.exe'
if (-not (Test-Path $bash)) { throw "MSYS2 not found at $Msys" }

function ConvertTo-MsysPath([string] $p) { '/' + $p.Substring(0, 1).ToLower() + ($p.Substring(2) -replace '\\', '/') }
$r = ConvertTo-MsysPath $repo; $b = ConvertTo-MsysPath $build
$env:MSYSTEM = 'UCRT64'; $env:CHERE_INVOKING = '1'

if (-not (Test-Path "$build\build.ninja")) {
    # MSYS2 ships OpenSSL 4 (libssl-4-x64.dll); upstream's install step looks for the -3 names.
    # Passing the paths here keeps upstream build files untouched.
    & $bash -lc "cmake -S '$r' -B '$b' -G Ninja -DCMAKE_BUILD_TYPE=Release -DWITH_TESTS=ON -DWITH_GUI_TESTS=ON -DKPXC_FEATURE_DOCS=OFF -DOPENSSL_DLL=`$(cygpath -m /ucrt64/bin/libssl-4-x64.dll) -DCRYPTO_DLL=`$(cygpath -m /ucrt64/bin/libcrypto-4-x64.dll)"
    if ($LASTEXITCODE) { throw 'configure failed' }
}
$t = [Diagnostics.Stopwatch]::StartNew()
& $bash -lc "cmake --build '$b' --parallel"
if ($LASTEXITCODE) { throw 'build failed' }
Write-Host "Build OK in $([int]$t.Elapsed.TotalSeconds)s"

if ($Test) {
    & $bash -lc "ctest --test-dir '$b' --timeout 600 -j4 --output-on-failure"
}

if ($Run) {
    $work = Join-Path $env:TEMP "qafl-local-$Theme"
    New-Item -ItemType Directory -Force $work | Out-Null
    Copy-Item "$repo\share\demo.kdbx" "$work\demo.kdbx" -Force
    $lang = if ($Theme -eq 'rtl') { 'ar' } else { 'en_US' }
    $appTheme = if ($Theme -eq 'dark') { 'dark' } else { 'light' }
    @"
[General]
UpdateCheckMessageShown=true
RememberLastDatabases=false

[GUI]
ApplicationTheme=$appTheme
Language=$lang
CheckForUpdates=false
ShowTrayIcon=false
ShowExpiredEntriesOnDatabaseUnlock=false
"@ | Set-Content -Encoding utf8 "$work\keepassxc.ini"
    $env:PATH = "$Msys\ucrt64\bin;$env:PATH"
    $appArgs = @('--config', "`"$work\keepassxc.ini`"", '--localconfig', "`"$work\keepassxc-local.ini`"", '--allow-screencapture')
    if ($Theme -eq 'rtl') { $appArgs += '-reverse' }
    $appArgs += "`"$work\demo.kdbx`""
    Start-Process "$build\src\KeePassXC.exe" -ArgumentList $appArgs
    Write-Host 'App started with demo.kdbx (password: secret).'
}
