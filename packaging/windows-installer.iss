; The installer for Windows: iscc /DVersion=2.0.0 /DSource=<folder with the program> windows-installer.iss
; It installs for the current user only, so Windows does not ask for the password of an administrator.
#ifndef Version
  #error Say which version it is: /DVersion=2.0.0
#endif
#ifndef Source
  #error Say where the program is: /DSource=C:\folder
#endif

[Setup]
; Never change this: by it Windows knows that a new version replaces the old one.
AppId={{6E0B7A52-3C1D-4B9E-9A64-2F5D8C70E1B3}
AppName=Dornix Jukebox
AppVersion={#Version}
AppVerName=Dornix Jukebox {#Version}
AppPublisher=Dornix
AppPublisherURL=https://github.com/mapletale/dj
VersionInfoVersion={#Version}
DefaultDirName={localappdata}\Programs\Dornix Jukebox
DisableDirPage=yes
DisableProgramGroupPage=yes
DisableReadyPage=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.17763
CloseApplications=yes
RestartApplications=no
SetupIconFile=..\assets\icon\icon.ico
UninstallDisplayIcon={app}\dornix-jukebox.exe
UninstallDisplayName=Dornix Jukebox
WizardStyle=modern
Compression=lzma2/max
SolidCompression=yes
OutputBaseFilename=dornix-jukebox-windows

[Languages]
Name: "en"; MessagesFile: "compiler:Default.isl"
Name: "ru"; MessagesFile: "compiler:Languages\Russian.isl"

[InstallDelete]
; A new version may come with other libraries. Those of the old one must not stay beside them.
Type: files; Name: "{app}\*.dll"

[Files]
Source: "{#Source}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\Dornix Jukebox"; Filename: "{app}\dornix-jukebox.exe"
Name: "{autodesktop}\Dornix Jukebox"; Filename: "{app}\dornix-jukebox.exe"

[Run]
Filename: "{app}\dornix-jukebox.exe"; Description: "{cm:LaunchProgram,Dornix Jukebox}"; Flags: nowait postinstall skipifsilent
