; SPDX-License-Identifier: CC0-1.0
#ifndef StageRoot
  #error StageRoot required
#endif
#ifndef SetupIco
  #error SetupIco required
#endif
#ifndef OutputRoot
  #error OutputRoot required
#endif
#ifndef SourceUrl
  #error SourceUrl required
#endif
#ifndef LicenseTxt
  #error LicenseTxt required
#endif

[Setup]
AppId=KritaEX.KritaEX
AppName=KritaEX
AppVersion=0.6
AppPublisher=KritaEX contributors
AppPublisherURL={#SourceUrl}
DefaultDirName={localappdata}\Programs\KritaEX
DefaultGroupName=KritaEX
DisableProgramGroupPage=yes
ArchitecturesAllowed=x64os
ArchitecturesInstallIn64BitMode=x64os
PrivilegesRequired=lowest
SetupIconFile={#SetupIco}
UninstallDisplayIcon={app}\KritaEX.exe
LicenseFile={#LicenseTxt}
OutputDir={#OutputRoot}
OutputBaseFilename=KritaEX-v0.6-Setup
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
CloseApplications=yes
RestartApplications=no

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"
Name: "brazilianportuguese"; MessagesFile: "compiler:Languages\BrazilianPortuguese.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "{#StageRoot}\*"; DestDir: "{app}"; Flags: recursesubdirs createallsubdirs ignoreversion
Source: "{#SetupIco}"; DestDir: "{app}"; DestName: "KritaEX.ico"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\KritaEX"; Filename: "{app}\KritaEX.exe"; WorkingDir: "{app}"; IconFilename: "{app}\KritaEX.ico"
Name: "{autodesktop}\KritaEX"; Filename: "{app}\KritaEX.exe"; WorkingDir: "{app}"; IconFilename: "{app}\KritaEX.ico"; Tasks: desktopicon

[Run]
Filename: "{app}\KritaEX.exe"; Description: "{cm:LaunchProgram,KritaEX}"; WorkingDir: "{app}"; Flags: nowait postinstall skipifsilent unchecked
