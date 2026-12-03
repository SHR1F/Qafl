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

# Windows Installer registers its primary icon separately from the Uninstall key.
Add-Type @'
using System.Runtime.InteropServices;
using System.Text;
public static class QaflInstalledProduct {
    [DllImport("msi.dll", CharSet = CharSet.Unicode, ExactSpelling = true)]
    public static extern uint MsiGetProductInfoW(
        string product, string property, StringBuilder value, ref uint length);
}
'@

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

    [uint32]$length = 32768
    $icon = [Text.StringBuilder]::new($length)
    $status = [QaflInstalledProduct]::MsiGetProductInfoW($productCode, 'ProductIcon', $icon, [ref]$length)
    $iconPath = $icon.ToString()
    if ($status -ne 0 -or [IO.Path]::GetFileName($iconPath) -ne 'ProductIcon.ico') {
        throw "Windows Installer did not register ProductIcon.ico for $productCode (code $status, value '$iconPath')."
    }
    if (![IO.Path]::IsPathRooted($iconPath)) {
        $iconPath = Join-Path $env:WINDIR "Installer\$productCode\$iconPath"
    }
    if (!(Test-Path -LiteralPath $iconPath -PathType Leaf)) { throw "Registered MSI icon is missing at $iconPath." }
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

    $probe = [Diagnostics.ProcessStartInfo]::new($exe)
    $probe.WorkingDirectory = $target
    $probe.UseShellExecute = $false
    $probe.ArgumentList.Add('--config')
    $probe.ArgumentList.Add((Join-Path $log 'smoke-global.ini'))
    $probe.ArgumentList.Add('--localconfig')
    $probe.ArgumentList.Add((Join-Path $log 'smoke-local.ini'))
    $app = [Diagnostics.Process]::Start($probe)
    try {
        $deadline = [Diagnostics.Stopwatch]::StartNew()
        while (!$app.HasExited -and $app.MainWindowHandle -eq [IntPtr]::Zero -and $deadline.Elapsed.TotalSeconds -lt 20) {
            Start-Sleep -Milliseconds 200
            $app.Refresh()
        }
        if ($app.HasExited -or $app.MainWindowHandle -eq [IntPtr]::Zero) { throw 'Installed Qafl did not open its main window.' }
        if (!$app.CloseMainWindow() -or !$app.WaitForExit(10000) -or $app.ExitCode -ne 0) {
            throw 'Installed Qafl did not close cleanly after first launch.'
        }
    } finally {
        if (!$app.HasExited) { $app.Kill($true); $app.WaitForExit() }
        $app.Dispose()
    }
    (Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash | Set-Content (Join-Path $log 'installed-app-sha256.txt')
} finally {
    Invoke-Msi ('/x "{0}" /qn /norestart /l*v "{1}\uninstall.log"' -f $msi,$log)
}
if ((Test-Path (Join-Path $target 'Qafl.exe')) -or (Test-Path $shortcut) -or (Get-QaflUninstallEntry)) {
    throw 'Uninstall left Qafl application files, a shortcut, or an uninstall entry.'
}
Write-Host 'Passed Qafl MSI install, shortcut and icon registration, first GUI launch, and uninstall.'
