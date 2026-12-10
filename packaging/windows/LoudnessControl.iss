[Setup]
AppId=com.JaimeShirazi.LoudnessControl
AppName=Loudness Control
AppVersion={#ReleaseVersion}
AppPublisher=Jaime Shirazi
AppPublisherURL=https://jaimeshirazi.com
VersionInfoVersion={#ReleaseVersion}
DefaultDirName={autopf}\Loudness Control\Installer
DisableDirPage=yes
UsePreviousAppDir=no
DisableProgramGroupPage=yes
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
LicenseFile={#PayloadRoot}\Notices\LoudnessControl-Notices.txt
CloseApplications=yes
CloseApplicationsFilter=*.exe,*.vst3,*.aaxplugin
RestartApplications=no
WizardStyle=modern dark
SetupIconFile=..\..\Resources\Branding\Setup.ico
WizardSmallImageFile=..\..\Resources\Branding\InstallerHeader.png
WizardImageFile=..\..\Resources\Branding\AppIcon.png
#ifdef SignInno
SignTool=LoudnessControlPublisher
SignedUninstaller=yes
#endif

[Types]
Name: "full"; Description: "All formats"
Name: "custom"; Description: "Choose formats"; Flags: iscustom

[Components]
Name: "vst3"; Description: "VST3"; Types: full
#ifdef WithAAX
Name: "aax"; Description: "AAX (Pro Tools)"; Types: full
#endif
Name: "standalone"; Description: "Standalone app"; Types: full

[Dirs]
Name: "{code:Vst3Dir}\LoudnessControl.vst3"; Components: vst3; Attribs: system
#ifdef WithAAX
Name: "{commoncf64}\Avid\Audio\Plug-Ins\LoudnessControl.aaxplugin"; Components: aax; Attribs: system
#endif

[Files]
Source: "{#PayloadRoot}\VST3\LoudnessControl.vst3\*"; DestDir: "{code:Vst3Dir}\LoudnessControl.vst3"; Components: vst3; Excludes: "\desktop.ini"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#PayloadRoot}\VST3\LoudnessControl.vst3\desktop.ini"; DestDir: "{code:Vst3Dir}\LoudnessControl.vst3"; Components: vst3; Attribs: hidden system; Flags: ignoreversion
#ifdef WithAAX
Source: "{#PayloadRoot}\AAX\LoudnessControl.aaxplugin\*"; DestDir: "{commoncf64}\Avid\Audio\Plug-Ins\LoudnessControl.aaxplugin"; Components: aax; Excludes: "\desktop.ini"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#PayloadRoot}\AAX\LoudnessControl.aaxplugin\desktop.ini"; DestDir: "{commoncf64}\Avid\Audio\Plug-Ins\LoudnessControl.aaxplugin"; Components: aax; Attribs: hidden system; Flags: ignoreversion
#endif
Source: "{#PayloadRoot}\Standalone\LoudnessControl.exe"; DestDir: "{code:StandaloneDir}"; Components: standalone; Flags: ignoreversion
Source: "{#PayloadRoot}\Notices\LoudnessControl-Notices.txt"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{commonprograms}\Loudness Control"; Filename: "{code:StandaloneDir}\LoudnessControl.exe"; Components: standalone

[Code]
const
  Vst3Name = 'LoudnessControl.vst3';
  Vst3Binary = '\Contents\x86_64-win\LoudnessControl.vst3';
  StandaloneName = 'LoudnessControl.exe';

var
  Vst3Page, StandalonePage: TInputDirWizardPage;
  OldVst3Dir, OldStandaloneDir, Vst3Backup, StandaloneBackup: String;
  InstallCommitted: Boolean;

function Vst3Dir(Param: String): String;
begin
  Result := RemoveBackslashUnlessRoot(Vst3Page.Values[0]);
end;

function StandaloneDir(Param: String): String;
begin
  Result := RemoveBackslashUnlessRoot(StandalonePage.Values[0]);
end;

procedure InitializeWizard;
var
  Installed: String;
  LogoWidth, LogoLeft: Integer;
begin
  LogoWidth := ScaleX(171);
  LogoLeft := WizardForm.MainPanel.ClientWidth - LogoWidth;
  WizardForm.WizardSmallBitmapImage.SetBounds(LogoLeft, 0, LogoWidth, WizardForm.MainPanel.ClientHeight);
  WizardForm.PageNameLabel.Width := LogoLeft - WizardForm.PageNameLabel.Left - ScaleX(8);
  WizardForm.PageDescriptionLabel.Width := LogoLeft - WizardForm.PageDescriptionLabel.Left - ScaleX(8);

  OldVst3Dir := GetPreviousData('Vst3Dir', '');
  OldStandaloneDir := GetPreviousData('StandaloneDir', '');
  Vst3Page := CreateInputDirPage(wpSelectComponents, 'VST3 folder',
    'Choose where to install the VST3 plug-in.',
    'Some hosts only scan the standard Common Files\VST3 folder.', False, '');
  Vst3Page.Add('');
  Vst3Page.Values[0] := GetPreviousData('Vst3Dir', ExpandConstant('{commoncf64}\VST3'));
  StandalonePage := CreateInputDirPage(Vst3Page.ID, 'Standalone app folder',
    'Choose where to install the standalone app.', '', False, '');
  StandalonePage.Add('');
  StandalonePage.Values[0] := GetPreviousData('StandaloneDir', ExpandConstant('{autopf}\Loudness Control'));

  if (GetPreviousData('InstalledBefore', '') = 'yes') and
    (ExpandConstant('{param:COMPONENTS|}{param:TYPE|}{param:LOADINF|}') = '') then
  begin
    Installed := '';
    if (OldVst3Dir <> '') and FileExists(AddBackslash(OldVst3Dir) + Vst3Name + Vst3Binary) then
      Installed := 'vst3,';
    if (OldStandaloneDir <> '') and FileExists(AddBackslash(OldStandaloneDir) + StandaloneName) then
      Installed := Installed + 'standalone,';
#ifdef WithAAX
    if FileExists(ExpandConstant('{commoncf64}\Avid\Audio\Plug-Ins\LoudnessControl.aaxplugin\Contents\x64\LoudnessControl.aaxplugin')) then
      Installed := Installed + 'aax,';
#endif
    if Installed <> '' then WizardSelectComponents(Copy(Installed, 1, Length(Installed) - 1));
  end;
end;

function ShouldSkipPage(PageID: Integer): Boolean;
begin
  Result := ((PageID = Vst3Page.ID) and not WizardIsComponentSelected('vst3')) or
    ((PageID = StandalonePage.ID) and not WizardIsComponentSelected('standalone'));
end;

function NextButtonClick(PageID: Integer): Boolean;
begin
  Result := True;
  if PageID = wpSelectComponents then
  begin
    Result := WizardSelectedComponents(False) <> '';
    if not Result then MsgBox('Select at least one format to install.', mbInformation, MB_OK);
  end;
end;

procedure RegisterPreviousData(PreviousDataKey: Integer);
begin
  SetPreviousData(PreviousDataKey, 'InstalledBefore', 'yes');
  if WizardIsComponentSelected('vst3') then
    SetPreviousData(PreviousDataKey, 'Vst3Dir', Vst3Dir(''))
  else if OldVst3Dir <> '' then
    SetPreviousData(PreviousDataKey, 'Vst3Dir', OldVst3Dir);
  if WizardIsComponentSelected('standalone') then
    SetPreviousData(PreviousDataKey, 'StandaloneDir', StandaloneDir(''))
  else if OldStandaloneDir <> '' then
    SetPreviousData(PreviousDataKey, 'StandaloneDir', OldStandaloneDir);
end;

function IsMoving(const OldDir, NewDir: String): Boolean;
begin
  Result := (OldDir <> '') and (CompareText(ExpandFileName(OldDir), ExpandFileName(NewDir)) <> 0);
end;

procedure RegisterExtraCloseApplicationsResources;
begin
  if WizardIsComponentSelected('vst3') and IsMoving(OldVst3Dir, Vst3Dir('')) then
    RegisterExtraCloseApplicationsResource(True, AddBackslash(OldVst3Dir) + Vst3Name + Vst3Binary);
  if WizardIsComponentSelected('standalone') and IsMoving(OldStandaloneDir, StandaloneDir('')) then
    RegisterExtraCloseApplicationsResource(True, AddBackslash(OldStandaloneDir) + StandaloneName);
end;

procedure MoveAside(const OldPath: String; var Backup: String);
var
  Candidate: String;
begin
  if not (FileExists(OldPath) or DirExists(OldPath)) then Exit;
  Candidate := OldPath + '.old-' + GetDateTimeString('yyyymmddhhnnss', '', '');
  while not RenameFile(OldPath, Candidate) do
  begin
    if WizardSilent or (MsgBox('Close Loudness Control and any audio hosts using it, then retry.' + #13#10 +
      OldPath, mbError, MB_RETRYCANCEL) <> IDRETRY) then
      RaiseException('Could not move the previous Loudness Control installation: ' + OldPath);
  end;
  Backup := Candidate;
end;

procedure CurStepChanged(CurStep: TSetupStep);
begin
  if CurStep = ssInstall then
  begin
    if WizardIsComponentSelected('vst3') and IsMoving(OldVst3Dir, Vst3Dir('')) then
      MoveAside(AddBackslash(OldVst3Dir) + Vst3Name, Vst3Backup);
    if WizardIsComponentSelected('standalone') and IsMoving(OldStandaloneDir, StandaloneDir('')) then
      MoveAside(AddBackslash(OldStandaloneDir) + StandaloneName, StandaloneBackup);
  end;
  if CurStep = ssPostInstall then
  begin
    InstallCommitted := True;
    if Vst3Backup <> '' then DelTree(Vst3Backup, True, True, True);
    if StandaloneBackup <> '' then DeleteFile(StandaloneBackup);
  end;
end;

procedure DeinitializeSetup;
begin
  if InstallCommitted then Exit;
  if (Vst3Backup <> '') and not RenameFile(Vst3Backup, AddBackslash(OldVst3Dir) + Vst3Name) then
    MsgBox('Restore the previous VST3 bundle from ' + Vst3Backup, mbError, MB_OK);
  if (StandaloneBackup <> '') and not RenameFile(StandaloneBackup, AddBackslash(OldStandaloneDir) + StandaloneName) then
    MsgBox('Restore the previous standalone app from ' + StandaloneBackup, mbError, MB_OK);
end;
