; Builds LuxMic-Setup.exe from the staged plugin folder.
#ifndef Version
#define Version "0.0.0"
#endif
#ifndef Stage
#define Stage "..\build\release-staging\obs-dpdfnet"
#endif
[Setup]
AppId={{6B0B5E4A-4C1A-4E3B-9C55-1F0A7D2C9A11}
AppName=LuxMic
AppVersion={#Version}
AppPublisher=simoxygen
DefaultDirName={commonappdata}\obs-studio\plugins\obs-dpdfnet
DisableDirPage=yes
DisableProgramGroupPage=yes
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir=..\build
OutputBaseFilename=LuxMic-Setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
SetupIconFile=..\assets\logo.ico
UninstallDisplayName=LuxMic (OBS noise suppression)
CloseApplications=no
[InstallDelete]
Type: filesandordirs; Name: "{app}\*"
[Files]
Source: "{#Stage}\*"; DestDir: "{app}"; Flags: recursesubdirs createallsubdirs ignoreversion
