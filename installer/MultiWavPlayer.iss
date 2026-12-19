; Inno Setup script for MultiWav Player.
; Build: ISCC.exe installer\MultiWavPlayer.iss   (after building the Release configuration)
; Output: installer\Output\MultiWavPlayer-Setup-<version>.exe

#define AppName "MultiWav Player"
#define AppVersion "1.0.1"
#define AppExeName "MultiWavPlayer.exe"

[Setup]
AppId={{6C1F3A52-8E0B-4C7D-9A41-2B5E7D3F9C10}
AppName={#AppName}
AppVersion={#AppVersion}
AppPublisher=gelias
DefaultDirName={autopf}\MultiWav Player
DefaultGroupName={#AppName}
DisableProgramGroupPage=yes
; Per-user install: no administrator rights needed (installs to %LOCALAPPDATA%\Programs).
PrivilegesRequired=lowest
PrivilegesRequiredOverridesAllowed=dialog
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir=Output
OutputBaseFilename=MultiWavPlayer-Setup-{#AppVersion}
SetupIconFile=..\resources\app.ico
UninstallDisplayIcon={app}\{#AppExeName}
Compression=lzma2/ultra64
SolidCompression=yes
WizardStyle=modern
ChangesAssociations=yes

[Tasks]
Name: "desktopicon"; Description: "Create a &desktop shortcut"; Flags: unchecked
Name: "openwith"; Description: "Add to the ""Open with"" menu for WAV files (does not change your default player)"

[Files]
Source: "..\build\Release\{#AppExeName}"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{autoprograms}\{#AppName}"; Filename: "{app}\{#AppExeName}"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\{#AppExeName}"; Tasks: desktopicon

[Registry]
; Makes the player appear in Explorer's "Open with" menu for .wav/.bwf/.rf64 files, without becoming the default.
; OpenWithProgids is what Windows 10/11 use for the "Open with" submenu.
Root: HKA; Subkey: "Software\Classes\MultiWavPlayer.AudioFile"; ValueType: string; ValueData: "Multi-track WAV file"; Flags: uninsdeletekey; Tasks: openwith
Root: HKA; Subkey: "Software\Classes\MultiWavPlayer.AudioFile\DefaultIcon"; ValueType: string; ValueData: """{app}\{#AppExeName}"",0"; Tasks: openwith
Root: HKA; Subkey: "Software\Classes\MultiWavPlayer.AudioFile\shell\open\command"; ValueType: string; ValueData: """{app}\{#AppExeName}"" ""%1"""; Tasks: openwith
Root: HKA; Subkey: "Software\Classes\.wav\OpenWithProgids"; ValueType: string; ValueName: "MultiWavPlayer.AudioFile"; ValueData: ""; Flags: uninsdeletevalue; Tasks: openwith
Root: HKA; Subkey: "Software\Classes\.bwf\OpenWithProgids"; ValueType: string; ValueName: "MultiWavPlayer.AudioFile"; ValueData: ""; Flags: uninsdeletevalue; Tasks: openwith
Root: HKA; Subkey: "Software\Classes\.rf64\OpenWithProgids"; ValueType: string; ValueName: "MultiWavPlayer.AudioFile"; ValueData: ""; Flags: uninsdeletevalue; Tasks: openwith
; Older method, used by the "Choose another app" dialog.
Root: HKA; Subkey: "Software\Classes\Applications\{#AppExeName}"; ValueType: string; ValueName: "FriendlyAppName"; ValueData: "{#AppName}"; Flags: uninsdeletekey; Tasks: openwith
Root: HKA; Subkey: "Software\Classes\Applications\{#AppExeName}\shell\open\command"; ValueType: string; ValueData: """{app}\{#AppExeName}"" ""%1"""; Tasks: openwith
Root: HKA; Subkey: "Software\Classes\Applications\{#AppExeName}\SupportedTypes"; ValueType: string; ValueName: ".wav"; ValueData: ""; Tasks: openwith
Root: HKA; Subkey: "Software\Classes\Applications\{#AppExeName}\SupportedTypes"; ValueType: string; ValueName: ".bwf"; ValueData: ""; Tasks: openwith
Root: HKA; Subkey: "Software\Classes\Applications\{#AppExeName}\SupportedTypes"; ValueType: string; ValueName: ".rf64"; ValueData: ""; Tasks: openwith
Root: HKA; Subkey: "Software\Classes\.wav\OpenWithList\{#AppExeName}"; ValueType: none; Flags: uninsdeletekey; Tasks: openwith
Root: HKA; Subkey: "Software\Classes\.bwf\OpenWithList\{#AppExeName}"; ValueType: none; Flags: uninsdeletekey; Tasks: openwith
Root: HKA; Subkey: "Software\Classes\.rf64\OpenWithList\{#AppExeName}"; ValueType: none; Flags: uninsdeletekey; Tasks: openwith

[Run]
Filename: "{app}\{#AppExeName}"; Description: "Launch {#AppName}"; Flags: nowait postinstall skipifsilent
