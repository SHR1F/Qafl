; SPDX-License-Identifier: GPL-2.0-only OR GPL-3.0-only
; Inno Setup 6 installer script for Qafl (Windows x64)
;
; Usage:
;   ISCC.exe /DMyAppVersion=0.1.0-beta.1 /DSourceDir=path\to\staged /DOutputDir=path\to\out share\windows\qafl-setup.iss

#ifndef MyAppVersion
  #define MyAppVersion "0.1.0-beta.1"
#endif

#ifndef RepoRoot
  #define RepoRoot "..\.."
#endif

#ifndef SourceDir
  #define SourceDir RepoRoot + "\..\build-v2\src"
#endif

#ifndef OutputDir
  #define OutputDir RepoRoot + "\..\build-v2\installer"
#endif

#define MyAppName "Qafl"
#define MyAppPublisher "Qafl"
#define MyAppURL "https://github.com/SHR1F/Qafl"
#define MyAppSupportURL "https://github.com/SHR1F/Qafl/issues"
#define MyAppUpdatesURL "https://github.com/SHR1F/Qafl/releases"
#define MyAppExeName "Qafl.exe"

[Setup]
; Stable AppId so upgrades replace existing installations cleanly in Add/Remove Programs.
AppId={{B3D6A4E1-9C4F-4E2B-8A12-7E5C9F0A1B42}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppVerName={#MyAppName} {#MyAppVersion}
AppPublisher={#MyAppPublisher}
AppPublisherURL={#MyAppURL}
AppSupportURL={#MyAppSupportURL}
AppUpdatesURL={#MyAppUpdatesURL}
DefaultDirName={autopf}\{#MyAppName}
DefaultGroupName={#MyAppName}
AllowNoIcons=yes
; Per-user install by default (no UAC prompt required); users may elevate to All Users via dialog.
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
ChangesAssociations=yes
; Graceful app close/restart for seamless /SILENT in-app Auto-Updater upgrades.
CloseApplications=yes
RestartApplications=yes
CloseApplicationsFilter=*.exe
LicenseFile={#RepoRoot}\LICENSE.GPL-2
SetupIconFile={#RepoRoot}\docs\design\qafl-logo\qafl.ico
UninstallDisplayIcon={app}\{#MyAppExeName}
UninstallDisplayName={#MyAppName}
WizardStyle=modern
WizardImageFile={#RepoRoot}\share\windows\qafl-nsis-wizard.bmp
WizardSmallImageFile={#RepoRoot}\share\windows\qafl-inno-small.bmp
OutputDir={#OutputDir}
OutputBaseFilename=Qafl-Setup-{#MyAppVersion}-x64
Compression=lzma2/ultra64
SolidCompression=yes
MinVersion=10.0.17763

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked
Name: "kdbxassoc"; Description: "Associate .kdbx password vault files with Qafl"; GroupDescription: "File associations:"

[Files]
; Core executables
Source: "{#SourceDir}\Qafl.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#SourceDir}\keepassxc-proxy.exe"; DestDir: "{app}"; Flags: ignoreversion restartreplace skipifsourcedoesntexist

; All deployed Qt6, ZXing, zint, Botan, and compiler runtime DLLs
Source: "{#SourceDir}\*.dll"; DestDir: "{app}"; Flags: ignoreversion

; Qt6 plugins (present across both MSVC/vcpkg and MSYS2 UCRT64 deployments)
Source: "{#SourceDir}\platforms\*"; DestDir: "{app}\platforms"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#SourceDir}\styles\*"; DestDir: "{app}\styles"; Flags: ignoreversion recursesubdirs createallsubdirs skipifsourcedoesntexist
Source: "{#SourceDir}\imageformats\*"; DestDir: "{app}\imageformats"; Flags: ignoreversion recursesubdirs createallsubdirs skipifsourcedoesntexist
Source: "{#SourceDir}\iconengines\*"; DestDir: "{app}\iconengines"; Flags: ignoreversion recursesubdirs createallsubdirs skipifsourcedoesntexist
Source: "{#SourceDir}\tls\*"; DestDir: "{app}\tls"; Flags: ignoreversion recursesubdirs createallsubdirs skipifsourcedoesntexist
Source: "{#SourceDir}\generic\*"; DestDir: "{app}\generic"; Flags: ignoreversion recursesubdirs createallsubdirs skipifsourcedoesntexist
Source: "{#SourceDir}\networkinformation\*"; DestDir: "{app}\networkinformation"; Flags: ignoreversion recursesubdirs createallsubdirs skipifsourcedoesntexist
Source: "{#SourceDir}\translations\*"; DestDir: "{app}\translations"; Flags: ignoreversion recursesubdirs createallsubdirs skipifsourcedoesntexist
Source: "{#SourceDir}\ssl\*"; DestDir: "{app}\ssl"; Flags: ignoreversion recursesubdirs createallsubdirs skipifsourcedoesntexist

; Application data & compiled translations (*.qm)
Source: "{#SourceDir}\share\*"; DestDir: "{app}\share"; Flags: ignoreversion recursesubdirs createallsubdirs skipifsourcedoesntexist

; Licenses and .kdbx document icon
Source: "{#RepoRoot}\COPYING"; DestDir: "{app}\share\licenses"; Flags: ignoreversion
Source: "{#RepoRoot}\LICENSE.GPL-2"; DestDir: "{app}\share\licenses"; Flags: ignoreversion
Source: "{#RepoRoot}\LICENSE.GPL-3"; DestDir: "{app}\share\licenses"; Flags: ignoreversion
Source: "{#RepoRoot}\docs\design\qafl-logo\qafl-kdbx.ico"; DestDir: "{app}\share\icons"; Flags: ignoreversion

[Icons]
Name: "{group}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"
Name: "{group}\{cm:UninstallProgram,{#MyAppName}}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; Tasks: desktopicon

[Registry]
; Per-user (HKCU) or All-Users (HKLM) via HKA depending on chosen install privilege mode.
Root: HKA; Subkey: "Software\Classes\.kdbx"; ValueType: string; ValueName: ""; ValueData: "Qafl.KdbxFile"; Flags: uninsdeletevalue; Tasks: kdbxassoc
Root: HKA; Subkey: "Software\Classes\.kdbx\OpenWithProgids"; ValueType: string; ValueName: "Qafl.KdbxFile"; ValueData: ""; Flags: uninsdeletevalue; Tasks: kdbxassoc
Root: HKA; Subkey: "Software\Classes\Qafl.KdbxFile"; ValueType: string; ValueName: ""; ValueData: "Qafl Password Vault (.kdbx)"; Flags: uninsdeletekey; Tasks: kdbxassoc
Root: HKA; Subkey: "Software\Classes\Qafl.KdbxFile\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\share\icons\qafl-kdbx.ico,0"; Tasks: kdbxassoc
Root: HKA; Subkey: "Software\Classes\Qafl.KdbxFile\shell\open"; ValueType: string; ValueName: ""; ValueData: "Open with Qafl"; Tasks: kdbxassoc
Root: HKA; Subkey: "Software\Classes\Qafl.KdbxFile\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\{#MyAppExeName}"" ""%1"""; Tasks: kdbxassoc

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "{cm:LaunchProgram,{#StringChange(MyAppName, '&', '&&')}}"; Flags: nowait postinstall skipifsilent

[Code]
function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  ResultCode: Integer;
begin
  Result := '';
  // Browser native messaging hosts may keep keepassxc-proxy.exe locked during upgrades.
  Exec(ExpandConstant('{sys}\taskkill.exe'), '/F /IM keepassxc-proxy.exe', '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
  Sleep(200);
end;
