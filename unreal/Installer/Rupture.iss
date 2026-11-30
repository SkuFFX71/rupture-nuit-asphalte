; Distribution installer; compile only after runtime smoke test.
#ifndef GameDir
#error GameDir must identify the validated Windows package
#endif
#ifndef OutputFolder
#error OutputFolder must identify the installer destination
#endif
[Setup]
AppId={{39CFD1C4-501E-482C-B9F7-8E4194901D06}
AppName=Rupture
AppVersion=0.7
AppPublisher=Rupture
DefaultDirName={code:ChooseGameDir}
DefaultGroupName=Rupture
DisableProgramGroupPage=yes
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
OutputDir={#OutputFolder}
OutputBaseFilename=Rupture_Installation
Compression=lzma2
SolidCompression=yes
WizardStyle=modern
UninstallDisplayIcon={app}\RupturePC.exe
SetupLogging=yes
[Languages]
Name: "french"; MessagesFile: "compiler:Languages\French.isl"
[Tasks]
Name: "desktopicon"; Description: "Créer un raccourci sur le bureau"; Flags: checkedonce
[Files]
Source: "{#GameDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs
[Icons]
Name: "{autoprograms}\Rupture"; Filename: "{app}\RupturePC.exe"; WorkingDir: "{app}"
Name: "{autodesktop}\Rupture"; Filename: "{app}\RupturePC.exe"; WorkingDir: "{app}"; Tasks: desktopicon
[Run]
Filename: "{app}\Engine\Extras\Redist\en-us\UEPrereqSetup_x64.exe"; Parameters: "/quiet /norestart"; Description: "Installer les composants nécessaires de Windows"; Flags: skipifdoesntexist waituntilterminated; Check: ShouldInstallPrereqs
Filename: "{app}\RupturePC.exe"; WorkingDir: "{app}"; Description: "Jouer à Rupture"; Flags: nowait postinstall skipifsilent
[Code]
function ChooseGameDir(Param: String): String;
begin
  if DirExists('D:\') then
    Result := 'D:\Jeux\Rupture'
  else
    Result := ExpandConstant('{localappdata}\Rupture\Jeu');
end;
function ShouldInstallPrereqs(): Boolean;
begin
  if WizardSilent then begin Result := False; Exit; end;
  Result := MsgBox('Installer les composants Windows nécessaires (Visual C++ et DirectX) ?', mbConfirmation, MB_YESNO) = IDYES;
end;
