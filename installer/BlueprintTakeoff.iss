; Inno Setup script for BlueprintTakeoff.
; Builds a single Setup .exe that installs the self-contained bundle in dist\,
; adds Start Menu + (optional) desktop shortcuts, and registers an uninstaller.
; Compile with:  "C:\Program Files (x86)\Inno Setup 6\ISCC.exe" BlueprintTakeoff.iss

#define MyAppName "BlueprintTakeoff"
#define MyAppVersion "2.0"
#define MyAppPublisher "TCB Metalworks"
#define MyAppExeName "BlueprintTakeoff.exe"

[Setup]
AppId={{B1A7E0D2-9C4F-4E8A-9B2D-7F3C6A1E5D40}
AppName={#MyAppName}
AppVersion={#MyAppVersion}
AppPublisher={#MyAppPublisher}
DefaultDirName={autopf}\{#MyAppName}
DefaultGroupName={#MyAppName}
DisableProgramGroupPage=yes
OutputDir=C:\Users\thirt\quoting\dist
OutputBaseFilename=BlueprintTakeoff-v{#MyAppVersion}-setup
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
; Per-machine install needs admin; this is the familiar Program Files experience.
PrivilegesRequired=admin
UninstallDisplayName={#MyAppName} {#MyAppVersion}

[Languages]
Name: "english"; MessagesFile: "compiler:Default.isl"

[Tasks]
Name: "desktopicon"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"

[Files]
Source: "C:\Users\thirt\quoting\dist\BlueprintTakeoff\*"; DestDir: "{app}"; Flags: recursesubdirs createallsubdirs ignoreversion

[Icons]
Name: "{group}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"
Name: "{group}\Uninstall {#MyAppName}"; Filename: "{uninstallexe}"
Name: "{autodesktop}\{#MyAppName}"; Filename: "{app}\{#MyAppExeName}"; Tasks: desktopicon

[Run]
Filename: "{app}\{#MyAppExeName}"; Description: "{cm:LaunchProgram,{#MyAppName}}"; Flags: nowait postinstall skipifsilent
