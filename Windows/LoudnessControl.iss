#ifdef SignedAaxRoot
  #define AaxLabel "AAX"
  #define AaxPayloadRoot SignedAaxRoot
#else
  #define AaxLabel "Unsigned AAX (requires developer build)"
  #define AaxPayloadRoot PayloadRoot + "\AAX"
#endif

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
DisableReadyPage=yes
PrivilegesRequired=admin
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
InfoBeforeFile={#NoticesFile}
CloseApplications=yes
CloseApplicationsFilter=*.exe,*.vst3,*.aaxplugin
RestartApplications=no
SolidCompression=yes
WizardStyle=modern dark
SetupIconFile=..\Resources\Branding\Setup.ico
WizardSmallImageFile=..\Resources\Branding\InstallerHeader.png
WizardImageFile=..\Resources\Branding\AppIcon.png

[Types]
Name: "full"; Description: "All formats"
Name: "custom"; Description: "Choose formats"; Flags: iscustom

[Components]
Name: "vst3"; Description: "VST3"; Types: full
Name: "aax"; Description: "{#AaxLabel}"; Types: full
Name: "standalone"; Description: "Standalone app"; Types: full

[Dirs]
Name: "{code:Vst3Dir}\LoudnessControl.vst3"; Components: vst3; Attribs: system
Name: "{code:AaxDir}\LoudnessControl.aaxplugin"; Components: aax; Attribs: system

[Files]
Source: "{#PayloadRoot}\VST3\LoudnessControl.vst3\*"; DestDir: "{code:Vst3Dir}\LoudnessControl.vst3"; Components: vst3; Excludes: "\desktop.ini"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#PayloadRoot}\VST3\LoudnessControl.vst3\desktop.ini"; DestDir: "{code:Vst3Dir}\LoudnessControl.vst3"; Components: vst3; Attribs: hidden system; Flags: ignoreversion
Source: "{#AaxPayloadRoot}\LoudnessControl.aaxplugin\*"; DestDir: "{code:AaxDir}\LoudnessControl.aaxplugin"; Components: aax; Excludes: "\desktop.ini"; Flags: ignoreversion recursesubdirs createallsubdirs
Source: "{#AaxPayloadRoot}\LoudnessControl.aaxplugin\desktop.ini"; DestDir: "{code:AaxDir}\LoudnessControl.aaxplugin"; Components: aax; Attribs: hidden system; Flags: ignoreversion
Source: "{#PayloadRoot}\Standalone\LoudnessControl.exe"; DestDir: "{code:StandaloneDir}"; Components: standalone; Flags: ignoreversion
Source: "{#NoticesFile}"; DestDir: "{app}"; Flags: ignoreversion

[Icons]
Name: "{commonprograms}\Loudness Control"; Filename: "{code:StandaloneDir}\LoudnessControl.exe"; Components: standalone

[Code]
const
  Vst3Name = 'LoudnessControl.vst3';
  Vst3Binary = '\Contents\x86_64-win\LoudnessControl.vst3';
  StandaloneName = 'LoudnessControl.exe';
  Vst3Format = 0;
  StandaloneFormat = 1;
  AaxFormat = 2;
  AaxName = 'LoudnessControl.aaxplugin';
  AaxBinary = '\Contents\x64\LoudnessControl.aaxplugin';
  DefaultAaxDir = '{commoncf64}\Avid\Audio\Plug-Ins';

type
  TInstallFormat = record
    Component: String;
    Toggle: TNewCheckBox;
    Path: TNewPathEdit;
    Browse: TNewButton;
  end;

var
  OptionsPage: TWizardPage;
  Formats: array of TInstallFormat;
  OldVst3Dir, OldStandaloneDir, Vst3Backup, StandaloneBackup: String;
  OldAaxDir, AaxBackup: String;
  InstallCommitted: Boolean;

function FormatDir(Index: Integer): String;
begin
  Result := RemoveBackslashUnlessRoot(Trim(Formats[Index].Path.Text));
end;

function Vst3Dir(Param: String): String;
begin
  Result := FormatDir(Vst3Format);
end;

function StandaloneDir(Param: String): String;
begin
  Result := FormatDir(StandaloneFormat);
end;

function AaxDir(Param: String): String;
begin
  Result := FormatDir(AaxFormat);
end;

procedure UpdatePathControls(Index: Integer);
begin
  Formats[Index].Path.Enabled := Formats[Index].Toggle.Checked;
  Formats[Index].Browse.Enabled := Formats[Index].Toggle.Checked;
end;

procedure FormatToggled(Sender: TObject);
var
  Index: Integer;
begin
  Index := TNewCheckBox(Sender).Tag;
  if Formats[Index].Toggle.Checked <> WizardIsComponentSelected(Formats[Index].Component) then
  begin
    if Formats[Index].Toggle.Checked then
      WizardSelectComponents(Formats[Index].Component)
    else
      WizardSelectComponents('!' + Formats[Index].Component);
  end;
  UpdatePathControls(Index);
end;

procedure BrowseFormatFolder(Sender: TObject);
var
  Index: Integer;
  Directory: String;
begin
  Index := TNewButton(Sender).Tag;
  Directory := FormatDir(Index);
  if BrowseForFolder(SetupMessage(msgBrowseDialogLabel), Directory, False) then
    Formats[Index].Path.Text := Directory;
end;

procedure AddFormat(Index: Integer; const Component, Caption, Directory: String);
var
  Top, Indent, BrowseWidth, BrowseLeft: Integer;
begin
  Top := ScaleY(56 * Index);
  Indent := ScaleX(16);
  BrowseWidth := WizardForm.NextButton.Width;
  BrowseLeft := OptionsPage.SurfaceWidth - BrowseWidth;
  Formats[Index].Component := Component;

  Formats[Index].Toggle := TNewCheckBox.Create(OptionsPage);
  Formats[Index].Toggle.Parent := OptionsPage.Surface;
  Formats[Index].Toggle.SetBounds(0, Top, OptionsPage.SurfaceWidth, ScaleY(18));
  Formats[Index].Toggle.Caption := Caption;
  Formats[Index].Toggle.Tag := Index;
  Formats[Index].Toggle.OnClick := @FormatToggled;

  Formats[Index].Path := TNewPathEdit.Create(OptionsPage);
  Formats[Index].Path.Parent := OptionsPage.Surface;
  Formats[Index].Path.SetBounds(Indent, Top + ScaleY(21), BrowseLeft - Indent - ScaleX(8), WizardForm.DirEdit.Height);
  Formats[Index].Path.Anchors := [akLeft, akTop, akRight];
  Formats[Index].Path.Text := Directory;

  Formats[Index].Browse := TNewButton.Create(OptionsPage);
  Formats[Index].Browse.Parent := OptionsPage.Surface;
  Formats[Index].Browse.SetBounds(BrowseLeft, Top + ScaleY(20), BrowseWidth, WizardForm.NextButton.Height);
  Formats[Index].Browse.Anchors := [akTop, akRight];
  Formats[Index].Browse.Caption := SetupMessage(msgButtonBrowse);
  Formats[Index].Browse.Tag := Index;
  Formats[Index].Browse.OnClick := @BrowseFormatFolder;
  UpdatePathControls(Index);
end;

procedure FitSidebarIcon(Image: TBitmapImage);
var
  Size: Integer;
begin
  { AppIcon.png is square. Center it in the existing image area. }
  Size := Image.Width;
  if Image.Height < Size then Size := Image.Height;
  Image.Anchors := [akLeft, akTop];
  Image.SetBounds(Image.Left + (Image.Width - Size) div 2,
    Image.Top + (Image.Height - Size) div 2, Size, Size);
end;

procedure InitializeWizard;
var
  InstalledBefore: Boolean;
  LogoWidth, LogoLeft: Integer;
begin
  LogoWidth := ScaleX(171);
  LogoLeft := WizardForm.MainPanel.ClientWidth - LogoWidth;
  WizardForm.WizardSmallBitmapImage.SetBounds(LogoLeft, 0, LogoWidth, WizardForm.MainPanel.ClientHeight);
  WizardForm.PageNameLabel.Width := LogoLeft - WizardForm.PageNameLabel.Left - ScaleX(8);
  WizardForm.PageDescriptionLabel.Width := LogoLeft - WizardForm.PageDescriptionLabel.Left - ScaleX(8);
  FitSidebarIcon(WizardForm.WizardBitmapImage);
  FitSidebarIcon(WizardForm.WizardBitmapImage2);

  InstalledBefore := GetPreviousData('InstalledBefore', '') = 'yes';
  OldVst3Dir := GetPreviousData('Vst3Dir', '');
  OldStandaloneDir := GetPreviousData('StandaloneDir', '');
  OldAaxDir := GetPreviousData('AaxDir', '');
  if (OldAaxDir = '') and InstalledBefore then OldAaxDir := ExpandConstant(DefaultAaxDir);

  OptionsPage := CreateCustomPage(wpSelectComponents, 'Installation options',
    'Choose what to install and where.');
  SetArrayLength(Formats, 3);
  AddFormat(Vst3Format, 'vst3', 'VST3',
    GetPreviousData('Vst3Dir', ExpandConstant('{commoncf64}\VST3')));
  AddFormat(StandaloneFormat, 'standalone', 'Standalone app',
    GetPreviousData('StandaloneDir', ExpandConstant('{autopf}\Loudness Control')));
  AddFormat(AaxFormat, 'aax', '{#AaxLabel}',
    GetPreviousData('AaxDir', ExpandConstant(DefaultAaxDir)));

  if InstalledBefore and
    (ExpandConstant('{param:COMPONENTS|}{param:TYPE|}{param:LOADINF|}') = '') then
  begin
    if (OldVst3Dir <> '') and FileExists(AddBackslash(OldVst3Dir) + Vst3Name + Vst3Binary) then
      WizardSelectComponents('vst3');
    if (OldStandaloneDir <> '') and FileExists(AddBackslash(OldStandaloneDir) + StandaloneName) then
      WizardSelectComponents('standalone');
    if FileExists(AddBackslash(OldAaxDir) + AaxName + AaxBinary) then
      WizardSelectComponents('aax');
  end;
end;

function ShouldSkipPage(PageID: Integer): Boolean;
begin
  Result := PageID = wpSelectComponents;
end;

procedure CurPageChanged(PageID: Integer);
var
  Index: Integer;
begin
  if PageID = OptionsPage.ID then
  begin
    for Index := 0 to GetArrayLength(Formats) - 1 do
    begin
      Formats[Index].Toggle.Checked := WizardIsComponentSelected(Formats[Index].Component);
      UpdatePathControls(Index);
    end;
  end;

  if (PageID = OptionsPage.ID) or (PageID = wpReady) then
    WizardForm.NextButton.Caption := SetupMessage(msgButtonInstall)
  else if PageID = wpFinished then
    WizardForm.NextButton.Caption := SetupMessage(msgButtonFinish)
  else
    WizardForm.NextButton.Caption := SetupMessage(msgButtonNext);
end;

function ValidateFormatPath(Index: Integer): Boolean;
var
  Directory, Drive: String;
  Position: Integer;
begin
  Directory := FormatDir(Index);
  StringChangeEx(Directory, '/', '\', True);
  Drive := ExtractFileDrive(Directory);
  if Copy(Drive, 1, 2) = '\\' then
    Result := Pos('\', Copy(Drive, 3, Length(Drive))) > 0
  else
    Result := (Length(Drive) = 2) and (Copy(Directory, 2, 2) = ':\') and
      (Pos(UpperCase(Copy(Drive, 1, 1)), 'ABCDEFGHIJKLMNOPQRSTUVWXYZ') > 0);

  for Position := 1 to Length(Directory) do
    if (Pos(Directory[Position], '<>"|?*') > 0) or (Ord(Directory[Position]) < 32) or
      ((Directory[Position] = ':') and (Position <> 2)) then Result := False;
  Result := Result and not FileExists(Directory);
  if Result then
    Formats[Index].Path.Text := RemoveBackslashUnlessRoot(ExpandFileName(Directory))
  else
  begin
    SuppressibleMsgBox('Enter a valid installation folder for ' + Formats[Index].Toggle.Caption + '.',
      mbError, MB_OK, IDOK);
    if not WizardSilent then WizardForm.ActiveControl := Formats[Index].Path;
  end;
end;

function NextButtonClick(PageID: Integer): Boolean;
var
  Index: Integer;
begin
  Result := True;
  if PageID <> OptionsPage.ID then Exit;

  Result := WizardSelectedComponents(False) <> '';
  if not Result then
    SuppressibleMsgBox('Select at least one format to install.', mbInformation, MB_OK, IDOK);
  for Index := 0 to GetArrayLength(Formats) - 1 do
    if Result and WizardIsComponentSelected(Formats[Index].Component) then
      Result := ValidateFormatPath(Index);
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
  if WizardIsComponentSelected('aax') then
    SetPreviousData(PreviousDataKey, 'AaxDir', AaxDir(''))
  else if OldAaxDir <> '' then
    SetPreviousData(PreviousDataKey, 'AaxDir', OldAaxDir);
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
  if WizardIsComponentSelected('aax') and IsMoving(OldAaxDir, AaxDir('')) then
    RegisterExtraCloseApplicationsResource(True, AddBackslash(OldAaxDir) + AaxName + AaxBinary);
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
    if WizardIsComponentSelected('aax') and IsMoving(OldAaxDir, AaxDir('')) then
      MoveAside(AddBackslash(OldAaxDir) + AaxName, AaxBackup);
  end;
  if CurStep = ssPostInstall then
  begin
    InstallCommitted := True;
    if Vst3Backup <> '' then DelTree(Vst3Backup, True, True, True);
    if StandaloneBackup <> '' then DeleteFile(StandaloneBackup);
    if AaxBackup <> '' then DelTree(AaxBackup, True, True, True);
  end;
end;

procedure DeinitializeSetup;
begin
  if InstallCommitted then Exit;
  if (Vst3Backup <> '') and not RenameFile(Vst3Backup, AddBackslash(OldVst3Dir) + Vst3Name) then
    MsgBox('Restore the previous VST3 bundle from ' + Vst3Backup, mbError, MB_OK);
  if (StandaloneBackup <> '') and not RenameFile(StandaloneBackup, AddBackslash(OldStandaloneDir) + StandaloneName) then
    MsgBox('Restore the previous standalone app from ' + StandaloneBackup, mbError, MB_OK);
  if (AaxBackup <> '') and not RenameFile(AaxBackup, AddBackslash(OldAaxDir) + AaxName) then
    MsgBox('Restore the previous AAX bundle from ' + AaxBackup, mbError, MB_OK);
end;
