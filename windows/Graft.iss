#ifndef ReleaseVersion
  #error Run build-installer.ps1 to select the release version
#endif
[Setup]
AppId=Graft.Windows.x64
AppName=Graft
AppVersion={#ReleaseVersion}
AppPublisher=itsasheruwu
AppPublisherURL=https://github.com/itsasheruwu/graft
DefaultDirName={localappdata}\Programs\Graft
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.17763
DisableProgramGroupPage=yes
UninstallDisplayIcon={app}\Graft.exe
SetupIconFile=resources\graft.ico
WizardStyle=modern
OutputDir=dist
OutputBaseFilename=Graft-Setup-x64
Compression=zip/3
SolidCompression=no
RestartApplications=no
[Tasks]
Name: desktopicon; Description: "Create a &desktop shortcut"; Flags: unchecked
[Files]
Source: "dist\vclatest.exe"; Flags: dontcopy nocompression
Source: "dist\WindowsAppRuntimeInstall-x64.exe"; Flags: dontcopy nocompression
Source: "dist\setup-payload\Graft-Windows-x64\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs
[Icons]
Name: "{userprograms}\Graft"; Filename: "{app}\Graft.exe"; WorkingDir: "{app}"
Name: "{userdesktop}\Graft"; Filename: "{app}\Graft.exe"; WorkingDir: "{app}"; Tasks: desktopicon
[Run]
Filename: "{app}\Graft.exe"; WorkingDir: "{app}"; Description: "Launch Graft"; Flags: nowait postinstall skipifsilent
[Code]
function HasVC: Boolean;
var
  Key: String;
  Installed, Minor, Build: Cardinal;
begin
  Key := 'SOFTWARE\Microsoft\VisualStudio\14.0\VC\Runtimes\x64';
  Result := RegQueryDWordValue(HKLM64, Key, 'Installed', Installed) and (Installed = 1)
    and RegQueryDWordValue(HKLM64, Key, 'Minor', Minor)
    and RegQueryDWordValue(HKLM64, Key, 'Bld', Build)
    and ((Minor > 50) or ((Minor = 50) and (Build >= 35719)));
end;

function HasRuntime: Boolean;
var
  Code: Integer;
begin
  Result := Exec(ExpandConstant('{sys}\WindowsPowerShell\v1.0\powershell.exe'),
    '-NoProfile -NonInteractive -Command "if (Get-AppxPackage Microsoft.WindowsAppRuntime.1.8 | Where-Object { $_.Architecture -eq ''X64'' -and [version]$_.Version -ge [version]''8000.806.2252.0'' }) { exit 0 }; exit 1"',
    '', SW_HIDE, ewWaitUntilTerminated, Code) and (Code = 0);
end;

function InstallDependency(FileName, Args, Title: String; var NeedsRestart: Boolean): String;
var
  Code: Integer;
begin
  Result := '';
  Log('Installing ' + Title);
  ExtractTemporaryFile(FileName);
  if not Exec(ExpandConstant('{tmp}\') + FileName, Args, '', SW_SHOW, ewWaitUntilTerminated, Code) then
    Result := Title + ' could not start. ' + SysErrorMessage(Code)
  else if Code = 3010 then NeedsRestart := True
  else if Code <> 0 then Result := Title + ' installation failed (code ' + IntToStr(Code) + ').';
end;

function PrepareToInstall(var NeedsRestart: Boolean): String;
begin
  Result := '';
  if not HasVC then
    Result := InstallDependency('vclatest.exe', '/install /passive /norestart', 'Microsoft Visual C++ x64', NeedsRestart)
  else Log('Visual C++ already installed');
  if Result <> '' then exit;
  if not HasRuntime then
    Result := InstallDependency('WindowsAppRuntimeInstall-x64.exe', '--quiet', 'Windows App Runtime 1.8', NeedsRestart)
  else Log('Windows App Runtime already installed');
end;
