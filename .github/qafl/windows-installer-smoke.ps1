# SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only
# Test on the disposable GitHub-hosted runner, never the developer's PC.
[CmdletBinding()]
param([Parameter(Mandatory)][string]$Msi)
$ErrorActionPreference = 'Stop'
if ($env:RUNNER_ENVIRONMENT -ne 'github-hosted') { throw 'Use a disposable GitHub-hosted Windows runner.' }
$msi = (Resolve-Path -LiteralPath $Msi).Path
$log = (New-Item -ItemType Directory -Force 'ci-logs/installer').FullName
$target = Join-Path $env:RUNNER_TEMP ("qafl-msi-" + [guid]::NewGuid())
$registries = @('HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\*',
                'HKLM:\SOFTWARE\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall\*')
$shortcut = Join-Path ([Environment]::GetFolderPath('CommonPrograms')) 'Qafl\Qafl.lnk'

function Get-QaflUninstallEntry {
    Get-ItemProperty $registries -ErrorAction SilentlyContinue | Where-Object DisplayName -eq 'Qafl'
}
if ((Get-QaflUninstallEntry) -or (Test-Path $shortcut) -or (Get-Process Qafl -ErrorAction SilentlyContinue)) {
    throw 'Qafl is already installed or open; use a clean runner.'
}
function Invoke-Msi([string]$arguments) {
    $p = Start-Process msiexec.exe -WindowStyle Hidden -ArgumentList $arguments -PassThru
    if (!$p.WaitForExit(180000)) { $p.Kill(); throw 'Windows Installer timed out.' }
    if ($p.ExitCode -ne 0) { throw "Windows Installer exited $($p.ExitCode); check ci-logs/installer." }
}
Invoke-Msi ('/i "{0}" /qn /norestart /l*v "{1}\install.log" INSTALL_ROOT="{2}" AUTOSTARTPROGRAM=0 ADDTOPATH=0 LAUNCHAPPONEXIT=0' -f $msi,$log,$target)
try {
    $entries = @(Get-QaflUninstallEntry)
    if ($entries.Count -ne 1) { throw "Expected one registered Qafl uninstall entry, found $($entries.Count)." }
    $productCode = $entries[0].PSChildName
    $exe = Join-Path $target 'Qafl.exe'
    foreach ($file in 'Qafl.exe','keepassxc-proxy.exe','platforms\qwindows.dll','share\licenses\COPYING','share\licenses\LICENSE.GPL-2','share\licenses\LICENSE.GPL-3') {
        if (!(Test-Path (Join-Path $target $file))) { throw "Package is missing $file." }
    }
    if (!(Test-Path -LiteralPath $shortcut -PathType Leaf)) { throw "Missing Start menu shortcut at $shortcut." }
    $link = (New-Object -ComObject WScript.Shell).CreateShortcut($shortcut)
    if ($link.TargetPath -ne $exe) { throw "Unexpected shortcut target: $($link.TargetPath)" }
    Write-Host "Start menu shortcut points to $exe."

    # Per-machine products store registered icons under Windows\Installer\{ProductCode}.
    # Verify both the MSI property used during installation and the cached artwork.
    if (!(Select-String -LiteralPath (Join-Path $log 'install.log') -SimpleMatch 'Property(S): ARPPRODUCTICON = ProductIcon.ico' -Quiet)) {
        throw 'Windows Installer did not identify ProductIcon.ico as the Add/Remove Programs icon.'
    }
    $iconPath = Join-Path $env:WINDIR "Installer\$productCode\ProductIcon.ico"
    if (!(Test-Path -LiteralPath $iconPath -PathType Leaf)) { throw "Registered MSI icon is missing at $iconPath." }
    $expectedIcon = Join-Path $PSScriptRoot '../../docs/design/qafl-logo/qafl.ico'
    if ((Get-FileHash -LiteralPath $iconPath -Algorithm SHA256).Hash -ne (Get-FileHash -LiteralPath $expectedIcon -Algorithm SHA256).Hash) {
        throw "The registered MSI icon at $iconPath does not match the approved Qafl logo."
    }
    Write-Host "Windows Installer registered the Add/Remove Programs icon at $iconPath."

    $env:QT_COMMAND_LINE_PARSER_NO_GUI_MESSAGE_BOXES = '1'
    $env:QT_QPA_PLATFORM = 'windows'
    Remove-Item Env:QT_PLUGIN_PATH -ErrorAction SilentlyContinue
    $probe = [Diagnostics.ProcessStartInfo]::new($exe, '--help')
    $probe.WorkingDirectory = $target
    $probe.UseShellExecute = $false
    $probe.CreateNoWindow = $true
    $probe.RedirectStandardOutput = $true
    $app = [Diagnostics.Process]::Start($probe)
    $out = $app.StandardOutput.ReadToEndAsync()
    if (!$app.WaitForExit(20000)) { $app.Kill($true); $app.WaitForExit(); throw 'Installed Qafl did not start.' }
    $text = $out.GetAwaiter().GetResult()
    $text | Set-Content (Join-Path $log 'first-run.txt')
    if ($app.ExitCode -ne 0 -or $text -notmatch '(?m)^Qafl - cross-platform password manager') {
        throw 'First-run Qafl help probe failed.'
    }
    Write-Host 'Installed Qafl produced its help output.'

    # Explicit MinimizeOnClose=false so CloseMainWindow() exits cleanly instead of hiding to the Qafl background tray default.
    $smokeGlobal = Join-Path $log 'smoke-global.ini'
    "[GUI]`r`nMinimizeOnClose=false`r`n" | Set-Content -LiteralPath $smokeGlobal -Encoding ascii
    $probe = [Diagnostics.ProcessStartInfo]::new($exe)
    $probe.WorkingDirectory = $target
    $probe.UseShellExecute = $false
    $probe.ArgumentList.Add('--config')
    $probe.ArgumentList.Add($smokeGlobal)
    $probe.ArgumentList.Add('--localconfig')
    $probe.ArgumentList.Add((Join-Path $log 'smoke-local.ini'))
    # On a fresh GitHub-hosted runner, Qafl's first font engine load took 8 to 21 s, while later
    # launches on the same runner (tests, screenshots) start quickly, most likely because the
    # runner's disk is still cold. Read the system fonts once first, timed and without Qafl, so the
    # window check below measures Qafl's start-up rather than the runner's first disk reads.
    $fontWarmup = [Diagnostics.Stopwatch]::StartNew()
    $fontBytes = 0L
    foreach ($font in Get-ChildItem -LiteralPath (Join-Path $env:WINDIR 'Fonts') -File -ErrorAction SilentlyContinue) {
        try { $fontBytes += [IO.File]::ReadAllBytes($font.FullName).LongLength } catch { }
    }
    Write-Host ("Read {0:N0} MB of system fonts in {1:N1} s before the first launch." -f ($fontBytes / 1MB), $fontWarmup.Elapsed.TotalSeconds)
    # Keep the app's own start-up timings (QAFL_TRACE) so a slow first window shows where the time
    # went: inside Qafl's start-up, or before main() ran at all. They hold timings only, no vault data.
    $probe.Environment['QAFL_TRACE'] = '1'
    $probe.Environment['QT_FORCE_STDERR_LOGGING'] = '1'
    $probe.RedirectStandardError = $true
    $guiLog = Join-Path $log 'first-gui-launch.txt'
    $deadline = [Diagnostics.Stopwatch]::StartNew()
    $app = [Diagnostics.Process]::Start($probe)
    $err = $app.StandardError.ReadToEndAsync()
    try {
        while (!$app.HasExited -and $app.MainWindowHandle -eq [IntPtr]::Zero -and $deadline.Elapsed.TotalSeconds -lt 20) {
            Start-Sleep -Milliseconds 200
            $app.Refresh()
        }
        $waited = [math]::Round($deadline.Elapsed.TotalSeconds, 1)
        if ($app.HasExited) { throw "Installed Qafl exited with code $($app.ExitCode) after $waited s without opening its main window." }
        if ($app.MainWindowHandle -eq [IntPtr]::Zero) { throw "Installed Qafl did not open its main window within $waited s." }
        Write-Host "Installed Qafl opened its main window '$($app.MainWindowTitle)' after $waited s."
        if (!$app.CloseMainWindow() -or !$app.WaitForExit(10000) -or $app.ExitCode -ne 0) {
            throw 'Installed Qafl did not close cleanly after first launch.'
        }
    } finally {
        if (!$app.HasExited) { $app.Kill($true); $app.WaitForExit() }
        $app.Dispose()
        try {
            if ($err.Wait(5000)) {
                $err.Result | Set-Content -LiteralPath $guiLog
                $trace = @($err.Result -split "`r?`n" | Where-Object { $_ -match '\[qafl-trace\]' })
                if ($trace.Count -eq 0) {
                    Write-Host 'Qafl wrote no start-up timings to its log.'
                } else {
                    Write-Host 'Start-up timings Qafl wrote on its first launch (the full log is in ci-logs/installer):'
                    $trace | ForEach-Object { Write-Host "  $_" }
                }
            }
        } catch {
            Write-Host "Could not read Qafl's start-up log: $($_.Exception.Message)"
        }
    }
    (Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash | Set-Content (Join-Path $log 'installed-app-sha256.txt')
} finally {
    Invoke-Msi ('/x "{0}" /qn /norestart /l*v "{1}\uninstall.log"' -f $msi,$log)
}
if ((Test-Path (Join-Path $target 'Qafl.exe')) -or (Test-Path $shortcut) -or (Get-QaflUninstallEntry)) {
    throw 'Uninstall left Qafl application files, a shortcut, or an uninstall entry.'
}
Write-Host 'Passed Qafl MSI install, shortcut and icon registration, first GUI launch, and uninstall.'
