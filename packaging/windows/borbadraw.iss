; BorbaDraw installer for Windows (Inno Setup 6). Built by `make installer-windows` after
; `make package-windows` has filled dist\BorbaDraw with the program and its Qt runtime.
#define AppVersion GetEnv("BORBADRAW_VERSION")
#if AppVersion == ""
  #error BORBADRAW_VERSION is not set: build with `make installer-windows`.
#endif

[Setup]
AppId={{2CD8966F-2977-4D5E-A651-8E7161C2AA1A}
AppName=BorbaDraw
AppVersion={#AppVersion}
AppPublisher=BORBA
AppPublisherURL=https://github.com/AF2B/borba-draw
DefaultDirName={autopf}\BorbaDraw
DefaultGroupName=BorbaDraw
DisableProgramGroupPage=yes
OutputDir=..\..\dist
OutputBaseFilename=BorbaDraw-{#AppVersion}-setup
SetupIconFile=..\..\resources\windows\borbadraw.ico
UninstallDisplayIcon={app}\borbadraw.exe
Compression=lzma2
SolidCompression=yes
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
PrivilegesRequiredOverridesAllowed=dialog
ChangesAssociations=yes
WizardStyle=modern

[Languages]
Name: "brazilianportuguese"; MessagesFile: "compiler:Languages\BrazilianPortuguese.isl"
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"; Flags: unchecked

[Files]
Source: "..\..\dist\BorbaDraw\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\BorbaDraw"; Filename: "{app}\borbadraw.exe"
Name: "{autodesktop}\BorbaDraw"; Filename: "{app}\borbadraw.exe"; Tasks: desktopicon

[Registry]
; .bdraw files open in BorbaDraw and show its icon.
Root: HKA; Subkey: "Software\Classes\.bdraw"; ValueType: string; ValueName: ""; ValueData: "BorbaDraw.Drawing"; Flags: uninsdeletevalue
Root: HKA; Subkey: "Software\Classes\BorbaDraw.Drawing"; ValueType: string; ValueName: ""; ValueData: "BorbaDraw drawing"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\BorbaDraw.Drawing\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\borbadraw.exe,0"
Root: HKA; Subkey: "Software\Classes\BorbaDraw.Drawing\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\borbadraw.exe"" ""%1"""

[Run]
Filename: "{app}\borbadraw.exe"; Description: "{cm:LaunchProgram,BorbaDraw}"; Flags: nowait postinstall skipifsilent
