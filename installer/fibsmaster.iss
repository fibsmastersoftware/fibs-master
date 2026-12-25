; The Windows installer. Built by  build.ps1 -Installer  (Inno Setup 6, https://jrsoftware.org/isinfo.php).
; It installs for the current user, without administrator rights, unless the user chooses everybody on the PC.
; The program needs nothing but Windows itself: the C++ runtime is linked in.
#ifndef AppVersion
  #error Run build.ps1 -Installer
#endif

[Setup]
AppId={{6E0B5D0C-6B0A-4C0E-9E0B-7C2C4B1F5A31}
AppName=FIBS Master
AppVersion={#AppVersion}
AppVerName=FIBS Master {#AppVersion}
AppPublisher=FIBSMaster
AppCopyright=Copyright (C) 2026 FIBSMaster. GNU GPL v3.
VersionInfoVersion={#AppVersion}
DefaultDirName={autopf}\FIBS Master
DefaultGroupName=FIBS Master
DisableProgramGroupPage=yes
DisableWelcomePage=no
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.17763
OutputDir=..\dist
OutputBaseFilename=FIBSMaster-{#AppVersion}-setup
SetupIconFile=..\assets\fibsmaster.ico
UninstallDisplayIcon={app}\FIBSMaster.exe
WizardStyle=modern
Compression=lzma2/max
SolidCompression=yes

[Messages]
WelcomeLabel2=This will install [name/ver] on your computer.%n%nIt is free software under the GNU General Public License, version 3. Nothing else has to be downloaded.

[Tasks]
Name: desktopicon; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"

[Files]
Source: "{#BuildDir}\FIBSMaster.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\third_party\gnubg-nn\nngnubg.weights"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\LICENSE"; DestDir: "{app}"; DestName: "LICENSE.txt"; Flags: ignoreversion
Source: "..\THIRD-PARTY.md"; DestDir: "{app}"; DestName: "THIRD-PARTY.txt"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\FIBS Master"; Filename: "{app}\FIBSMaster.exe"
Name: "{autodesktop}\FIBS Master"; Filename: "{app}\FIBSMaster.exe"; Tasks: desktopicon

[Run]
Filename: "{app}\FIBSMaster.exe"; Description: "{cm:LaunchProgram,FIBS Master}"; Flags: nowait postinstall skipifsilent
; (settings, results and matches in %APPDATA%\FIBSMaster stay when the program is uninstalled)
