#ifndef MyAppVersion
  #define MyAppVersion "1.2.3"
#endif

[Setup]
AppId={{7A4E5D2B-4E1A-4D7E-9A55-2F2B9B7B8C11}
AppName=CrossMouse
AppVersion={#MyAppVersion}
AppPublisher=CrossMouse
DefaultDirName={autopf}\CrossMouse
DefaultGroupName=CrossMouse
DisableProgramGroupPage=yes
OutputDir=.
OutputBaseFilename=CrossMouse-Setup
SetupIconFile=..\assets\crossmouse.ico
UninstallDisplayIcon={app}\crossmouse.exe
Compression=lzma2
SolidCompression=yes
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
CloseApplications=yes

[Tasks]
Name: "autostart"; Description: "Launch CrossMouse Tray UI at Windows sign-in"; GroupDescription: "Additional options:"

[Files]
Source: "..\crossmouse.exe"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{group}\CrossMouse"; Filename: "{app}\crossmouse.exe"
Name: "{group}\Uninstall CrossMouse"; Filename: "{uninstallexe}"

[Registry]
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "CrossMouse"; ValueData: """{app}\crossmouse.exe"""; Flags: uninsdeletevalue; Tasks: autostart

[Run]
Filename: "{app}\crossmouse.exe"; Parameters: "--install-service"; Flags: runhidden waituntilterminated; StatusMsg: "Installing CrossMouse background service..."
Filename: "{app}\crossmouse.exe"; Description: "Open CrossMouse"; Flags: nowait postinstall skipifsilent

[UninstallRun]
Filename: "{app}\crossmouse.exe"; Parameters: "--uninstall-service"; Flags: runhidden waituntilterminated; RunOnceId: "UninstallCrossMouseService"

[Code]
function PrepareToInstall(var NeedsRestart: Boolean): String;
var
  ResultCode: Integer;
begin
  Exec(ExpandConstant('{sys}\sc.exe'), 'stop CrossMouseService', '', SW_HIDE, ewWaitUntilTerminated, ResultCode);
  Sleep(600);
  Result := '';
end;
