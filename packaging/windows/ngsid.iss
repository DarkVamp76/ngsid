; ngSid for Windows: Inno Setup script (per-user install, no admin rights).
; Built by the release workflow:  iscc /DAppVersion=0.10.0 /DSrcDir=<unpacked ZIP>\ngSid /DOutDir=<dist> packaging\windows\ngsid.iss
#ifndef AppVersion
  #define AppVersion "0.0.0"
#endif
#ifndef SrcDir
  #define SrcDir "..\..\build\win\zip\ngSid"
#endif
#ifndef OutDir
  #define OutDir "..\..\dist"
#endif

[Setup]
AppId={{A2C47E19-5D3B-4F86-9E21-7C0B5D8A3F62}
AppName=ngSid
AppVersion={#AppVersion}
AppVerName=ngSid {#AppVersion}
AppPublisher=DarkVamp
AppPublisherURL=https://ngsid.org/
AppSupportURL=https://github.com/DarkVamp76/ngsid/issues
AppUpdatesURL=https://github.com/DarkVamp76/ngsid/releases
DefaultDirName={autopf}\ngSid
DefaultGroupName=ngSid
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.18362
LicenseFile={#SrcDir}\LICENSE.txt
SetupIconFile=ngsid.ico
UninstallDisplayIcon={app}\ngSid.exe
OutputDir={#OutDir}
OutputBaseFilename=ngSid-windows-x64-setup
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
ChangesAssociations=yes
CloseApplications=yes

[Tasks]
Name: assoc; Description: "Open SID files (.sid) with ngSid"; GroupDescription: "File types:"
Name: desktopicon; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "{#SrcDir}\ngSid.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#SrcDir}\SDL2.dll"; DestDir: "{app}"; Flags: ignoreversion
Source: "{#SrcDir}\*.txt"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\ngSid"; Filename: "{app}\ngSid.exe"
Name: "{autodesktop}\ngSid"; Filename: "{app}\ngSid.exe"; Tasks: desktopicon

[Registry]
; the program and its file type
Root: HKA; Subkey: "Software\Classes\ngSid.Tune"; ValueType: string; ValueName: ""; ValueData: "C64 SID music (ngSid)"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\ngSid.Tune\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\ngSid.exe,0"
Root: HKA; Subkey: "Software\Classes\ngSid.Tune\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\ngSid.exe"" ""%1"""
Root: HKA; Subkey: "Software\Classes\Applications\ngSid.exe"; ValueType: string; ValueName: "FriendlyAppName"; ValueData: "ngSid"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\Applications\ngSid.exe\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\ngSid.exe"" ""%1"""
Root: HKA; Subkey: "Software\Classes\Applications\ngSid.exe\SupportedTypes"; ValueType: string; ValueName: ".sid"; ValueData: ""
; .sid
Root: HKA; Subkey: "Software\Classes\.sid\OpenWithProgids"; ValueType: string; ValueName: "ngSid.Tune"; ValueData: ""; Flags: uninsdeletevalue; Tasks: assoc
Root: HKA; Subkey: "Software\Classes\.sid"; ValueType: string; ValueName: ""; ValueData: "ngSid.Tune"; Flags: uninsdeletevalue; Tasks: assoc
; links from the web player: ngsid://MUSICIANS/...
Root: HKA; Subkey: "Software\Classes\ngsid"; ValueType: string; ValueName: ""; ValueData: "URL:ngSid"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\ngsid"; ValueType: string; ValueName: "URL Protocol"; ValueData: ""
Root: HKA; Subkey: "Software\Classes\ngsid\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\ngSid.exe,0"
Root: HKA; Subkey: "Software\Classes\ngsid\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\ngSid.exe"" ""%1"""

[Run]
Filename: "{app}\ngSid.exe"; Description: "{cm:LaunchProgram,ngSid}"; Flags: nowait postinstall skipifsilent
