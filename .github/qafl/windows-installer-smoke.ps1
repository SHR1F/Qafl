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
    $entry = Get-QaflUninstallEntry
    $exe = Join-Path $target 'Qafl.exe'
    foreach ($file in 'Qafl.exe','keepassxc-proxy.exe','platforms\qwindows.dll','share\licenses\COPYING','share\licenses\LICENSE.GPL-2','share\licenses\LICENSE.GPL-3') {
        if (!(Test-Path (Join-Path $target $file))) { throw "Package is missing $file." }
    }
    if (!$entry.DisplayIcon -or !(Test-Path $shortcut)) { throw 'Missing uninstall icon or Start menu shortcut.' }
    $link = (New-Object -ComObject WScript.Shell).CreateShortcut($shortcut)
    if ($link.TargetPath -ne $exe) { throw "Unexpected shortcut target: $($link.TargetPath)" }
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
} finally {
    Invoke-Msi ('/x "{0}" /qn /norestart /l*v "{1}\uninstall.log"' -f $msi,$log)
}
if ((Test-Path (Join-Path $target 'Qafl.exe')) -or (Test-Path $shortcut) -or (Get-QaflUninstallEntry)) {
    throw 'Uninstall left Qafl application files, a shortcut, or an uninstall entry.'
}
Write-Host 'Passed Qafl MSI install, first-run help, and uninstall.'
