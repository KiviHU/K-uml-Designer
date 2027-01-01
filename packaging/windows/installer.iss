; The installation wizard for Windows, for Inno Setup 6.5.2 or newer:
;
;   ISCC /DStage=<folder made by cmake --install> /DVersion=<x.y.z> /O<output folder> installer.iss
;
; Inno Setup notes every file it installs, and its uninstaller removes only those.

#define Name "K-uml Designer"
#define Program "k-uml-designer.exe"
#define FileType "KumlDesigner.Project"

[Setup]
; Never change the id: it is how a newer version finds the older one.
AppId={{7D0C3A52-6F0E-4B57-9C1B-2A4E8D5F9B36}
AppName={#Name}
AppVersion={#Version}
AppVerName={#Name} {#Version}
VersionInfoVersion={#Version}
; A 64-bit program in the 32-bit folder, on purpose: this is the default that was
; asked for. The user can choose any other.
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
DefaultDirName={commonpf32}\K-uml-Designer
DisableDirPage=no
DisableWelcomePage=no
DisableProgramGroupPage=yes
PrivilegesRequired=admin
MinVersion=10.0
ChangesAssociations=yes
WizardStyle=modern
WizardImageFile=installer-side.png
SetupIconFile=..\..\assets\icons\k-uml-designer.ico
UninstallDisplayIcon={app}\{#Program}
OutputBaseFilename=k-uml-designer-{#Version}-windows-setup
Compression=lzma2
SolidCompression=yes

[Languages]
Name: "en"; MessagesFile: "compiler:Default.isl"
Name: "de"; MessagesFile: "compiler:Languages\German.isl"
Name: "hu"; MessagesFile: "compiler:Languages\Hungarian.isl"

[Tasks]
Name: "desktop"; Description: "{cm:CreateDesktopIcon}"; GroupDescription: "{cm:AdditionalIcons}"
Name: "filetype"; Description: "{cm:AssocFileExtension,{#Name},.kuml}"

[Files]
Source: "{#Stage}\*"; DestDir: "{app}"; Flags: recursesubdirs ignoreversion

[Icons]
Name: "{autoprograms}\{#Name}"; Filename: "{app}\{#Program}"
Name: "{autodesktop}\{#Name}"; Filename: "{app}\{#Program}"; Tasks: desktop

[Registry]
Root: HKA; Subkey: "Software\Classes\.kuml"; ValueType: string; ValueData: "{#FileType}"; Flags: uninsdeletevalue uninsdeletekeyifempty; Tasks: filetype
Root: HKA; Subkey: "Software\Classes\{#FileType}"; ValueType: string; ValueData: "{#Name}"; Flags: uninsdeletekey; Tasks: filetype
Root: HKA; Subkey: "Software\Classes\{#FileType}\DefaultIcon"; ValueType: string; ValueData: """{app}\{#Program}"",0"; Tasks: filetype
Root: HKA; Subkey: "Software\Classes\{#FileType}\shell\open\command"; ValueType: string; ValueData: """{app}\{#Program}"" ""%1"""; Tasks: filetype

[Run]
; Runs as the user, not as the administrator that installs.
Filename: "{app}\{#Program}"; Description: "{cm:LaunchProgram,{#Name}}"; Flags: nowait postinstall skipifsilent
