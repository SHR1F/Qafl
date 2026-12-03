# Qafl CI screenshots: launch the built app in light, dark and Arabic RTL and capture the main screens.
# Runs on the GitHub Windows runner against the staged (installed) app. Uses only the demo database
# (share/demo.kdbx, password "secret") and a throwaway config, never real data.
#
# Usage: screenshots.ps1 -App <path\to\Qafl.exe> -DemoDb <path\to\demo.kdbx> -OutDir <dir> [-BeforeDir <dir>]
param(
    [Parameter(Mandatory)] [string] $App,
    [Parameter(Mandatory)] [string] $DemoDb,
    [Parameter(Mandatory)] [string] $OutDir,
    [string] $BeforeDir,
    [string[]] $Screen,
    [int] $WindowWidth = 1000,
    [int] $WindowHeight = 700
)
$ErrorActionPreference = 'Stop'

Add-Type -AssemblyName System.Drawing
Add-Type @'
using System;
using System.Runtime.InteropServices;
public static class QaflWin {
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int Left, Top, Right, Bottom; }
    [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
    [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
    [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int cmd);
    [DllImport("user32.dll")] public static extern bool MoveWindow(IntPtr h, int x, int y, int w, int hgt, bool repaint);
    [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
    [DllImport("dwmapi.dll")] public static extern int DwmGetWindowAttribute(IntPtr h, int attr, out RECT r, int size);
    [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
}
'@

# Font report: which Segoe families exist on this machine, and the Windows UI font that Qt picks up
# as its default (the system "message font"). Qafl wants Segoe UI Variable; Windows Server may lack it.
$fontLines = @()
$families = (New-Object System.Drawing.Text.InstalledFontCollection).Families | ForEach-Object Name
$fontLines += "OS: $([Environment]::OSVersion.VersionString)"
$fontLines += "Segoe families installed: $((($families | Where-Object { $_ -like 'Segoe UI*' }) -join ', '))"
$fontLines += "Segoe UI Variable installed: $([bool]($families | Where-Object { $_ -like 'Segoe UI Variable*' }))"
$fontLines += "Windows UI message font (Qt default): $([System.Drawing.SystemFonts]::MessageBoxFont.Name) $([System.Drawing.SystemFonts]::MessageBoxFont.SizeInPoints)pt"
$fontLines += "Arabic-capable fallback present (Segoe UI / Tahoma): $([bool]($families -contains 'Segoe UI')) / $([bool]($families -contains 'Tahoma'))"
$fontLines | ForEach-Object { Write-Host $_ }

New-Item -ItemType Directory -Force $OutDir | Out-Null
$tempRoot = if ($env:RUNNER_TEMP) { $env:RUNNER_TEMP } else { [IO.Path]::GetTempPath() }
$work = Join-Path $tempRoot ('qafl-shots-' + [guid]::NewGuid())
New-Item -ItemType Directory -Force $work | Out-Null

# A copy of the demo database, so nothing in the checkout is ever modified.
$db = Join-Path $work 'demo.kdbx'
Copy-Item $DemoDb $db -Force

$themes = @(
    @{ Name = 'light'; Theme = 'light'; Lang = 'en_US'; Args = @() },
    @{ Name = 'dark';  Theme = 'dark';  Lang = 'en_US'; Args = @() },
    @{ Name = 'rtl';   Theme = 'light'; Lang = 'ar';    Args = @('-reverse') }
)

# Each screen starts a fresh app instance. Keys use SendKeys syntax (^ = Ctrl, + = Shift).
# Settings, Password Generator and About have no working default shortcut on Windows, so the
# throwaway config above assigns Ctrl+F12 / F11 / F10 (KeePassXC reads custom shortcuts from [Shortcuts]).
$screens = @(
    @{ Name = '01-welcome';           Unlock = $false; OpenDb = $false; Keys = @() },
    @{ Name = '02-unlock';            Unlock = $false; OpenDb = $true;  Keys = @() },
    @{ Name = '03-main';              Unlock = $true;  OpenDb = $true;  Keys = @() },
    @{ Name = '04-entry-selected';    Unlock = $true;  OpenDb = $true;  Keys = @('{DOWN}') },
    @{ Name = '05-entry-edit';        Unlock = $true;  OpenDb = $true;  Keys = @('{DOWN}', '^e') },
    @{ Name = '06-search';            Unlock = $true;  OpenDb = $true;  Keys = @('^f', 'a') },
    @{ Name = '07-app-settings';      Unlock = $false; OpenDb = $false; Keys = @('^{F12}') },
    @{ Name = '08-database-settings'; Unlock = $true;  OpenDb = $true;  Keys = @('^+,') },
    @{ Name = '09-reports';           Unlock = $true;  OpenDb = $true;  Keys = @('^+r') },
    @{ Name = '10-password-generator';Unlock = $false; OpenDb = $false; Keys = @('^{F11}') },
    @{ Name = '11-about';             Unlock = $false; OpenDb = $false; Keys = @('^{F10}') },
    # Menus are captured through the native Qt fixture, which can verify the visible popup.
    # One Esc on the unlock screen shows the 3-second "Press ESC again" warning banner.
    @{ Name = '13-warning-banner';    Unlock = $false; OpenDb = $true;  Keys = @('{ESC}') },
    @{ Name = '14-home';              Unlock = $true;  OpenDb = $true;  Keys = @(); OpenTo = 'home' }
)
if ($Screen) {
    $screens = @($screens | Where-Object { $_.Name -in $Screen })
    if ($screens.Count -ne $Screen.Count) { throw 'Unknown or duplicate screenshot name.' }
}

$wsh = New-Object -ComObject WScript.Shell
$results = @()

function Get-MainWindow([System.Diagnostics.Process] $p) {
    for ($i = 0; $i -lt 60; $i++) {
        $p.Refresh()
        if ($p.HasExited) { throw "app exited early (code $($p.ExitCode))" }
        if ($p.MainWindowHandle -ne [IntPtr]::Zero) { return $p.MainWindowHandle }
        Start-Sleep -Milliseconds 500
    }
    throw 'main window did not appear'
}

function Save-Window([IntPtr] $h, [string] $file) {
    $r = New-Object QaflWin+RECT
    # DWMWA_EXTENDED_FRAME_BOUNDS = 9 (excludes the invisible resize border)
    if ([QaflWin]::DwmGetWindowAttribute($h, 9, [ref] $r, 16) -ne 0) { [QaflWin]::GetWindowRect($h, [ref] $r) | Out-Null }
    $w = $r.Right - $r.Left; $hgt = $r.Bottom - $r.Top
    if ($w -le 0 -or $hgt -le 0) { throw "bad window size ${w}x${hgt}" }
    $bmp = New-Object System.Drawing.Bitmap $w, $hgt
    $g = [System.Drawing.Graphics]::FromImage($bmp)
    $g.CopyFromScreen($r.Left, $r.Top, 0, 0, $bmp.Size)
    $bmp.Save($file, [System.Drawing.Imaging.ImageFormat]::Png)
    $g.Dispose(); $bmp.Dispose()
}

foreach ($t in $themes) {
    $cfgDir = Join-Path $work $t.Name
    New-Item -ItemType Directory -Force $cfgDir | Out-Null
    $cfg = Join-Path $cfgDir 'keepassxc.ini'
    $local = Join-Path $cfgDir 'keepassxc-local.ini'
    @"
[General]
UpdateCheckMessageShown=true
RememberLastDatabases=false
OpenPreviousDatabasesOnStartup=false

[GUI]
ApplicationTheme=$($t.Theme)
Language=$($t.Lang)
CheckForUpdates=false
ShowTrayIcon=false
ShowExpiredEntriesOnDatabaseUnlock=false

[Shortcuts]
actionSettings=Ctrl+F12
actionPasswordGenerator=Ctrl+F11
actionAbout=Ctrl+F10
"@ | Set-Content -Encoding utf8 $cfg
    if (Test-Path $local) { Remove-Item $local }

    foreach ($s in $screens) {
        $name = "$($t.Name)-$($s.Name)"
        $file = Join-Path $OutDir "$name.png"
        $p = $null
        try {
            $openTo = if ($s.OpenTo) { $s.OpenTo } else { 'all' }
            # Qafl stores this separately from the upstream global configuration.
            @"
[Home]
OpenTo=$openTo
[MainWindow]
FetchSiteLogos=false
"@ | Set-Content -Encoding utf8 (Join-Path $cfgDir 'qafl.ini')
            $argList = @('--config', "`"$cfg`"", '--localconfig', "`"$local`"", '--allow-screencapture') + $t.Args
            if ($s.Unlock) { $argList += '--pw-stdin' }
            if ($s.OpenDb) { $argList += "`"$db`"" }

            $psi = New-Object System.Diagnostics.ProcessStartInfo
            $psi.FileName = $App
            $psi.Arguments = ($argList -join ' ')
            $psi.UseShellExecute = $false
            $psi.RedirectStandardInput = $s.Unlock
            # Motion off: a screenshot must never catch a half-finished fade (DESIGN.md section 14).
            $psi.EnvironmentVariables["QAFL_NO_MOTION"] = "1"
            if ($t.Env) { foreach ($k in $t.Env.Keys) { $psi.EnvironmentVariables[$k] = $t.Env[$k] } }
            $p = [System.Diagnostics.Process]::Start($psi)
            if ($s.Unlock) { $p.StandardInput.WriteLine('secret'); $p.StandardInput.Close() }

            $h = Get-MainWindow $p
            [QaflWin]::ShowWindow($h, 9) | Out-Null          # SW_RESTORE
            [QaflWin]::MoveWindow($h, 10, 10, $WindowWidth, $WindowHeight, $true) | Out-Null
            [QaflWin]::SetForegroundWindow($h) | Out-Null
            Start-Sleep -Seconds 3

            foreach ($k in $s.Keys) {
                $owner = 0
                [QaflWin]::GetWindowThreadProcessId([QaflWin]::GetForegroundWindow(), [ref] $owner) | Out-Null
                if ($owner -ne $p.Id) { throw 'Qafl lost focus before the next keystroke.' }
                $wsh.SendKeys($k)
                Start-Sleep -Milliseconds 1200
            }
            Start-Sleep -Seconds 1

            # Capture only a foreground window belonging to this disposable instance.
            $fg = [QaflWin]::GetForegroundWindow()
            $fgPid = 0
            [QaflWin]::GetWindowThreadProcessId($fg, [ref] $fgPid) | Out-Null
            if ($fgPid -ne $p.Id) { throw 'Qafl lost focus before capture.' }
            Save-Window $fg $file
            $results += "OK      $name"
        } catch {
            $results += "FAILED  $name : $($_.Exception.Message)"
        } finally {
            if ($p -and -not $p.HasExited) { $p.Kill(); $p.WaitForExit(5000) | Out-Null }
            Start-Sleep -Milliseconds 500
        }
    }
}

# Before/after: when docs/screenshots/before/<same name>.png exists, write a labelled side-by-side image.
if ($BeforeDir -and (Test-Path $BeforeDir)) {
    $cmpDir = Join-Path $OutDir 'compare'
    New-Item -ItemType Directory -Force $cmpDir | Out-Null
    $font = New-Object System.Drawing.Font 'Segoe UI', 14, ([System.Drawing.FontStyle]::Bold)
    foreach ($after in Get-ChildItem $OutDir -Filter *.png) {
        $beforeFile = Join-Path $BeforeDir $after.Name
        if (-not (Test-Path $beforeFile)) { continue }
        $a = [System.Drawing.Image]::FromFile($beforeFile)
        $b = [System.Drawing.Image]::FromFile($after.FullName)
        if ($a.Size -ne $b.Size) { $a.Dispose(); $b.Dispose(); continue }
        $label = 32; $gap = 16
        $img = New-Object System.Drawing.Bitmap ($a.Width + $gap + $b.Width), ([math]::Max($a.Height, $b.Height) + $label)
        $g = [System.Drawing.Graphics]::FromImage($img)
        $g.Clear([System.Drawing.Color]::White)
        $g.DrawString('Before', $font, [System.Drawing.Brushes]::Black, 4, 4)
        $g.DrawString('After', $font, [System.Drawing.Brushes]::Black, ($a.Width + $gap + 4), 4)
        $g.DrawImage($a, 0, $label, $a.Width, $a.Height)
        $g.DrawImage($b, ($a.Width + $gap), $label, $b.Width, $b.Height)
        $img.Save((Join-Path $cmpDir $after.Name), [System.Drawing.Imaging.ImageFormat]::Png)
        $g.Dispose(); $img.Dispose(); $a.Dispose(); $b.Dispose()
    }
    Write-Host "Before/after images: $((Get-ChildItem $cmpDir -Filter *.png).Count)"
}

$results | ForEach-Object { Write-Host $_ }
($fontLines + '' + $results) | Set-Content -Encoding utf8 (Join-Path $OutDir 'screenshots.txt')
$ok = @($results | Where-Object { $_ -like 'OK*' }).Count
Write-Host "$ok of $($results.Count) screenshots captured"
if ($ok -eq 0) { throw 'no screenshots captured' }
