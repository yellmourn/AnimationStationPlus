; The installer. Built by .github/workflows/build-windows.yml
; An older copy is updated right away, the same version can be repaired or uninstalled, a newer one is left alone.

#ifndef AppVersion
  #define AppVersion "0.4.0"
#endif
#ifndef SourceDir
  #define SourceDir "..\dist\AnimationStationPlus"
#endif
; Raise it when the meaning of agreement.txt changes: then people who update are asked again.
#define AgreementVersion "1"
#define Id "{8D0F4B6E-52C7-4E0A-9B1D-7A35C2E96F14}"

[Setup]
AppId={{#Id}
AppName=AnimationStationPlus
AppVersion={#AppVersion}
AppPublisher=AnimationStationPlus
AppPublisherURL=https://github.com/yellmourn/AnimationStationPlus
DefaultDirName={autopf}\AnimationStationPlus
DisableProgramGroupPage=yes
DisableWelcomePage=no
UsePreviousAppDir=yes
; For the current user only, so no administrator prompt is needed.
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0.17763
OutputDir=..\dist
OutputBaseFilename=AnimationStationPlus-Setup-{#AppVersion}
SetupIconFile=..\resources\app.ico
UninstallDisplayIcon={app}\AnimationStationPlus.exe
Compression=lzma2/max
SolidCompression=yes
WizardStyle=modern
CloseApplications=yes
ChangesAssociations=yes

[Tasks]
Name: "desktopicon"; Description: "Create a &desktop shortcut"

[InstallDelete]
; Files of the version before that this one may no longer have
Type: filesandordirs; Name: "{app}\ffmpeg"
Type: filesandordirs; Name: "{app}\lips"

[Files]
Source: "agreement.txt"; Flags: dontcopy
Source: "{#SourceDir}\*"; DestDir: "{app}"; Flags: ignoreversion recursesubdirs createallsubdirs

[Icons]
Name: "{autoprograms}\AnimationStationPlus"; Filename: "{app}\AnimationStationPlus.exe"
Name: "{autodesktop}\AnimationStationPlus"; Filename: "{app}\AnimationStationPlus.exe"; Tasks: desktopicon

[Registry]
Root: HKA; Subkey: "Software\Classes\.asplus"; ValueType: string; ValueName: ""; ValueData: "AnimationStationPlus.Project"; Flags: uninsdeletevalue
Root: HKA; Subkey: "Software\Classes\AnimationStationPlus.Project"; ValueType: string; ValueName: ""; ValueData: "AnimationStationPlus project"; Flags: uninsdeletekey
Root: HKA; Subkey: "Software\Classes\AnimationStationPlus.Project\DefaultIcon"; ValueType: string; ValueName: ""; ValueData: "{app}\AnimationStationPlus.exe,0"
Root: HKA; Subkey: "Software\Classes\AnimationStationPlus.Project\shell\open\command"; ValueType: string; ValueName: ""; ValueData: """{app}\AnimationStationPlus.exe"" ""%1"""
Root: HKA; Subkey: "Software\AnimationStationPlus\Setup"; ValueType: string; ValueName: "Agreement"; ValueData: "{#AgreementVersion}"; Flags: uninsdeletekey

[Run]
Filename: "{app}\AnimationStationPlus.exe"; Description: "Start AnimationStationPlus"; Flags: nowait postinstall skipifsilent

[Code]
var
  AgreementPage: TOutputMsgMemoWizardPage;
  AgreeBox, AdultBox: TNewCheckBox;
  Direct: Boolean; { update or repair: no pages }

function HasParam(const Name: String): Boolean;
var
  i: Integer;
begin
  Result := False;
  for i := 1 to ParamCount do
    if CompareText(ParamStr(i), Name) = 0 then
      Result := True;
end;

function AgreedBefore: Boolean;
var
  V: String;
begin
  Result := RegQueryStringValue(HKA, 'Software\AnimationStationPlus\Setup', 'Agreement', V) and (V = '{#AgreementVersion}');
end;

function InitializeSetup: Boolean;
var
  Key, Old, Remove: String;
  Mine, Theirs: Int64;
  Order, Code: Integer;
begin
  Result := True;
  Key := 'Software\Microsoft\Windows\CurrentVersion\Uninstall\' + '{#Id}_is1';
  if RegQueryStringValue(HKA, Key, 'DisplayVersion', Old) and StrToVersion(Old, Theirs) and StrToVersion('{#AppVersion}', Mine) then
  begin
    Order := ComparePackedVersion(Theirs, Mine);
    if Order > 0 then
    begin
      SuppressibleMsgBox('AnimationStationPlus ' + Old + ' is already on this PC. It is newer than this installer ({#AppVersion}), so nothing was changed.',
        mbInformation, MB_OK, IDOK);
      Result := False;
      Exit;
    end;
    Direct := True;
    if (Order = 0) and not WizardSilent then
    begin
      case TaskDialogMsgBox('AnimationStationPlus {#AppVersion} is already installed',
        'Repair puts all of the program''s files back. Your projects and settings stay as they are either way.',
        mbConfirmation, MB_YESNOCANCEL, ['&Repair', '&Uninstall'], 0) of
        IDYES: ;
        IDNO:
          begin
            if RegQueryStringValue(HKA, Key, 'UninstallString', Remove) then
              Exec(RemoveQuotes(Remove), '', '', SW_SHOW, ewNoWait, Code);
            Result := False;
            Exit;
          end;
      else
        begin
          Result := False;
          Exit;
        end;
      end;
    end;
  end;
  { Without windows nobody sees the agreement: whoever starts it that way has to say so. }
  if WizardSilent and not AgreedBefore and not HasParam('/IAGREE') then
  begin
    Log('Not installed: the user agreement has to be accepted.');
    Result := False;
  end;
end;

function Agreed: Boolean;
begin
  Result := AgreeBox.Checked and AdultBox.Checked;
end;

procedure BoxClick(Sender: TObject);
begin
  if WizardForm.CurPageID = AgreementPage.ID then
    WizardForm.NextButton.Enabled := Agreed;
end;

function AddBox(const Text: String; Top: Integer): TNewCheckBox;
begin
  Result := TNewCheckBox.Create(AgreementPage);
  Result.Parent := AgreementPage.Surface;
  Result.SetBounds(0, Top, AgreementPage.SurfaceWidth, ScaleY(20));
  Result.Anchors := [akLeft, akRight, akBottom];
  Result.Caption := Text;
  Result.OnClick := @BoxClick;
end;

procedure InitializeWizard;
var
  Text: AnsiString;
begin
  ExtractTemporaryFile('agreement.txt');
  if not LoadStringFromFile(ExpandConstant('{tmp}\agreement.txt'), Text) then
    RaiseException('The user agreement could not be read.');
  AgreementPage := CreateOutputMsgMemoPage(wpWelcome, 'User agreement', 'Please read this before you install AnimationStationPlus.',
    'Setup installs nothing until you have agreed.', Text);
  AgreementPage.RichEditViewer.Height := AgreementPage.SurfaceHeight - AgreementPage.RichEditViewer.Top - ScaleY(56);
  AgreeBox := AddBox('I have read this agreement and I agree to it.', AgreementPage.SurfaceHeight - ScaleY(48));
  AdultBox := AddBox('I am at least 18 years old.', AgreementPage.SurfaceHeight - ScaleY(24));
end;

function ShouldSkipPage(PageID: Integer): Boolean;
begin
  if PageID = AgreementPage.ID then
    Result := AgreedBefore or WizardSilent
  else
    Result := Direct and (PageID <> wpFinished);
end;

procedure CurPageChanged(CurPageID: Integer);
begin
  if CurPageID = AgreementPage.ID then
    WizardForm.NextButton.Enabled := Agreed;
end;

function NextButtonClick(CurPageID: Integer): Boolean;
begin
  Result := (CurPageID <> AgreementPage.ID) or WizardSilent or Agreed;
end;
