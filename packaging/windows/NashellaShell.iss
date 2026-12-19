#ifndef AppVersion
  #error AppVersion must be supplied by the build
#endif
#ifndef StageDir
  #error StageDir must be an absolute deployment directory
#endif
#ifndef OutputDir
  #error OutputDir must be supplied
#endif

[Setup]
AppId={{658AA198-41B7-4C4C-8CFD-24CDDCC72411}
AppName=Nashella
AppVersion={#AppVersion}
AppPublisher=sykia
AppPublisherURL=https://github.com/sykia
AppSupportURL=https://github.com/sykia/Nashella-shell/issues
AppUpdatesURL=https://github.com/sykia/Nashella-shell/releases
DefaultDirName={autopf}\Nashella
DefaultGroupName=Nashella
PrivilegesRequired=admin
UsePreviousAppDir=no
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
; Keep setup runnable on Windows 10-derived Server hosts used for unattended
; package verification. The application itself remains supported on Windows 11.
MinVersion=10.0
OutputDir={#OutputDir}
OutputBaseFilename=NashellaShell-{#AppVersion}-windows-x64-setup
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
DisableProgramGroupPage=yes
CloseApplications=yes
RestartApplications=no
SetupLogging=yes
UninstallDisplayIcon={app}\NashellaShell.exe
#ifdef SignedRelease
SignTool=release
SignedUninstaller=yes
#endif

[Files]
Source: "{#StageDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{group}\Nashella"; Filename: "{app}\NashellaShell.exe"
Name: "{group}\Restore taskbar appearance"; Filename: "{app}\NashellaShell.exe"; Parameters: "--restore-taskbar-style"
Name: "{group}\Uninstall Nashella"; Filename: "{uninstallexe}"

; Per-user taskbar menu helper; user settings remain outside the installation.
; In-place installation is NOT an atomic updater or a crash rollback mechanism.

[Run]
Filename: "{app}\NashellaMenuHost.exe"; Parameters: "--start"; Flags: nowait runhidden runasoriginaluser
Filename: "{app}\NashellaShell.exe"; Description: "Launch Nashella"; Flags: nowait postinstall skipifsilent unchecked runasoriginaluser


[Registry]
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueType: string; ValueName: "NashellaMenu"; ValueData: """{app}\NashellaMenuHost.exe"" --start"; Flags: uninsdeletevalue
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueName: "NashellaShell"; Flags: uninsdeletevalue
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueName: "UmbrellaShell"; Flags: uninsdeletevalue
Root: HKCU; Subkey: "Software\Microsoft\Windows\CurrentVersion\Run"; ValueName: "UmbrellaMenu"; Flags: uninsdeletevalue

[UninstallRun]
Filename: "{app}\NashellaShell.exe"; Parameters: "--restore-taskbar-style"; Flags: runhidden waituntilterminated; RunOnceId: "RestoreTaskbarAppearance"

[InstallDelete]
Type: filesandordirs; Name: "{app}\update"
Type: filesandordirs; Name: "{app}\stage"

[UninstallDelete]
Type: filesandordirs; Name: "{localappdata}\NashellaShell"; Check: ShouldDeleteUserData
Type: filesandordirs; Name: "{appdata}\NashellaShell"; Check: ShouldDeleteUserData
Type: filesandordirs; Name: "{localappdata}\UmbrellaShell"; Check: ShouldDeleteUserData
Type: filesandordirs; Name: "{appdata}\UmbrellaShell"; Check: ShouldDeleteUserData
Type: files; Name: "{localappdata}\Nashella\startup-status.json"; Check: ShouldDeleteUserData
Type: files; Name: "{localappdata}\Umbrella\startup-status.json"; Check: ShouldDeleteUserData

[Code]
var
  DeleteUserData: Boolean;

function ShouldDeleteUserData(): Boolean;
begin
  Result := DeleteUserData;
end;

function StopNashellaAt(const Directory: String): Boolean;
var
  Helper: String;
  Shell: String;
  ExitCode: Integer;
begin
  Helper := AddBackslash(Directory) + 'NashellaMenuHost.exe';
  Shell := AddBackslash(Directory) + 'NashellaShell.exe';
  Result := True;
  if FileExists(Helper) then
  begin
    { Exit code 2 is the older helper's unsupported-argument result. }
    Result := Exec(Helper, '--quit-settings', '', SW_HIDE, ewWaitUntilTerminated, ExitCode) and ((ExitCode = 0) or (ExitCode = 2));
    if Result then
      Result := Exec(Helper, '--stop', '', SW_HIDE, ewWaitUntilTerminated, ExitCode) and (ExitCode = 0);
  end;
  if Result and FileExists(Shell) then
    Result := Exec(Shell, '--restore-taskbar-style', '', SW_HIDE, ewWaitUntilTerminated, ExitCode) and (ExitCode = 0);
end;

function StopNashellaCopies(): Boolean;
var
  LegacyDirectory: String;
begin
  LegacyDirectory := ExpandConstant('{localappdata}\Programs\Nashella');
  Result := StopNashellaAt(LegacyDirectory);
  if Result and (CompareText(LegacyDirectory, ExpandConstant('{app}')) <> 0) then
    Result := StopNashellaAt(ExpandConstant('{app}'));
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  Result := '';
  if not StopNashellaCopies() then
    Result := 'Nashella could not restore the taskbar and stop its running copies. Sign out of Windows, sign in, and retry the installation.';
end;

function InitializeUninstall(): Boolean;
var
  Response: Integer;
begin
  DeleteUserData := True;
  if DirExists(ExpandConstant('{localappdata}\NashellaShell')) or
     DirExists(ExpandConstant('{appdata}\NashellaShell')) or
     DirExists(ExpandConstant('{localappdata}\UmbrellaShell')) or
     DirExists(ExpandConstant('{appdata}\UmbrellaShell')) then
  begin
    Response := MsgBox('Удалить настройки и данные Nashella?' + #13#10 + #13#10 +
      'Да - удалить данные.' + #13#10 +
      'Нет - сохранить настройки для переустановки.', mbConfirmation, MB_YESNO);
    DeleteUserData := Response = IDYES;
  end;

  Result := StopNashellaCopies();
  if not Result then
    MsgBox('Nashella could not restore the taskbar and stop its running copies. Sign out of Windows, sign in, and retry uninstalling.', mbError, MB_OK);
end;
