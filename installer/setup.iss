; 설치 마법사 (Inno Setup 6). scripts/make-installer.ps1이 부른다.
; /DSmall을 주면 소리를 뺀 업데이트용 파일을 만든다 (앱 안의 [업데이트]가 받는 것).
; 관리자 권한 없이 사용자 폴더에 설치한다: 앱이 제 폴더에 녹음, 악보, 로그를 쓰므로 Program Files에는 둘 수 없다.

#ifndef AppVersion
  #define AppVersion "0.0.0"
#endif
#ifndef SoundsId
  #define SoundsId ""
#endif
#define AppName "Hogyun's Virtual Drum"
#define Repository "https://github.com/Gazuua/hogyuns-virtual-drum"

[Setup]
AppId={{6D0E5B0B-2C3E-4B7C-9A55-5C1B7C6E2A41}
AppName={#AppName}
AppVersion={#AppVersion}
AppVerName={#AppName} {#AppVersion}
AppPublisher=Gazuua
AppPublisherURL={#Repository}
AppSupportURL={#Repository}
DefaultDirName={localappdata}\Programs\Hogyuns Virtual Drum
PrivilegesRequired=lowest
ArchitecturesAllowed=x64compatible
ArchitecturesInstallIn64BitMode=x64compatible
MinVersion=10.0
DisableWelcomePage=no
DisableProgramGroupPage=yes
DisableReadyPage=yes
WizardStyle=modern
WizardImageFile=wizard.png
WizardSmallImageFile=wizard-small.png
SetupIconFile=..\assets\icon.ico
UninstallDisplayIcon={app}\HogyunsVirtualDrum.exe
UninstallDisplayName={#AppName}
VersionInfoVersion={#AppVersion}
VersionInfoDescription={#AppName} 설치
Compression=lzma2
SolidCompression=no
OutputDir=..\build\installer
#ifdef Small
OutputBaseFilename=HogyunsVirtualDrum-Update-{#AppVersion}
#else
OutputBaseFilename=HogyunsVirtualDrum-Setup-{#AppVersion}
#endif

[Languages]
Name: "korean"; MessagesFile: "compiler:Languages\Korean.isl"

[Messages]
WelcomeLabel1={#AppName} 설치
WelcomeLabel2=키보드와 마우스로 치는 가상 드럼입니다.%n%n관리자 권한 없이 설치되고, 디스크를 450MB쯤 씁니다.%n%n왼손은 키보드, 오른손은 마우스로 치는 키 배열로 시작합니다. 키보드만 쓰려면 앱 아래쪽 상태 줄에서 키 배열을 바꾸세요.
FinishedLabel=설치가 끝났습니다. 헤드폰이나 스피커를 켜고 시작하세요.

[Tasks]
Name: "desktopicon"; Description: "바탕 화면에 바로 가기 만들기"

[Files]
Source: "..\build\installer\app\HogyunsVirtualDrum.exe"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\build\installer\app\*.txt"; DestDir: "{app}"; Flags: ignoreversion
Source: "..\build\installer\app\docs\*"; DestDir: "{app}\docs"; Flags: ignoreversion recursesubdirs
Source: "..\build\installer\app\assets\*"; DestDir: "{app}\assets"; Flags: ignoreversion recursesubdirs
Source: "..\build\installer\app\kits\default\CREDITS.txt"; DestDir: "{app}\kits\default"; Flags: ignoreversion
#ifndef Small
; 이미 압축된 소리라 그대로 담는다. 소리 묶음의 이름표(sounds.id)는 소리를 다 놓은 뒤에 놓는다.
Source: "..\build\installer\app\kits\default\samples\*"; DestDir: "{app}\kits\default\samples"; Flags: ignoreversion recursesubdirs nocompression
Source: "..\build\installer\app\kits\sounds.id"; DestDir: "{app}\kits"; Flags: ignoreversion
#endif
; 사용자가 고친 킷과 키 배열은 두고, 고치지 않은 것만 새 것으로 바꾼다. 설정은 처음에만 넣는다.
Source: "shipped.txt"; Flags: dontcopy
Source: "..\build\installer\app\kits\kit.json"; DestDir: "{app}\kits"; Flags: ignoreversion recursesubdirs; Check: Untouched
Source: "..\build\installer\app\keymaps\*"; DestDir: "{app}\keymaps"; Flags: ignoreversion; Check: Untouched
Source: "..\build\installer\settings.json"; DestDir: "{userappdata}\HogyunsVirtualDrum"; Flags: onlyifdoesntexist uninsneveruninstall

[Icons]
Name: "{autoprograms}\{#AppName}"; Filename: "{app}\HogyunsVirtualDrum.exe"; WorkingDir: "{app}"
Name: "{autoprograms}\{#AppName} 사용 설명서"; Filename: "{app}\docs\manual.html"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\HogyunsVirtualDrum.exe"; WorkingDir: "{app}"; Tasks: desktopicon

[Run]
; 앱 안의 [업데이트]로 온 것이면 끝나고 앱을 다시 켠다
Filename: "{app}\HogyunsVirtualDrum.exe"; WorkingDir: "{app}"; Flags: nowait; Check: IsUpdate
Filename: "{app}\HogyunsVirtualDrum.exe"; Description: "지금 시작하기"; WorkingDir: "{app}"; Flags: nowait postinstall skipifsilent
Filename: "{app}\docs\manual.html"; Description: "사용 설명서 보기"; Flags: shellexec postinstall skipifsilent unchecked

[Code]
var
  Shipped: AnsiString;

function IsUpdate: Boolean;
begin
  Result := ExpandConstant ('{param:UPDATE|0}') = '1';
end;

{ 놓을 자리의 파일이 없거나, 지금까지 나눠 준 것 그대로인지. 그렇지 않으면 사용자가 고친 것이다. }
function Untouched: Boolean;
var
  Target: String;
begin
  Target := ExpandConstant (CurrentFileName);

  if not FileExists (Target) then
  begin
    Result := True;
    Exit;
  end;

  if Shipped = '' then
  begin
    ExtractTemporaryFile ('shipped.txt');
    LoadStringFromFile (ExpandConstant ('{tmp}\shipped.txt'), Shipped);
  end;

  Result := Pos (AnsiString (Lowercase (GetSHA256OfFile (Target))), Shipped) > 0;
end;

{ 켜져 있는 실행 파일은 쓰려고 열 수 없다. }
function AppClosed: Boolean;
var
  Exe: String;
  Stream: TFileStream;
begin
  Result := True;
  Exe := ExpandConstant ('{app}\HogyunsVirtualDrum.exe');

  if not FileExists (Exe) then
    Exit;

  try
    Stream := TFileStream.Create (Exe, fmOpenReadWrite or fmShareExclusive);
    Stream.Free;
  except
    Result := False;
  end;
end;

function PrepareToInstall (var NeedsRestart: Boolean): String;
var
  Waited: Integer;
#ifdef Small
  Sounds: AnsiString;
#endif
begin
  Result := '';

#ifdef Small
  LoadStringFromFile (ExpandConstant ('{app}\kits\sounds.id'), Sounds);

  if Trim (String (Sounds)) <> '{#SoundsId}' then
  begin
    Result := '이 파일은 업데이트용이라 소리가 들어 있지 않습니다. HogyunsVirtualDrum-Setup 파일을 받아 설치하세요.';
    Exit;
  end;
#endif

  { 앱이 저장을 마치고 꺼지기를 기다린다. }
  if IsUpdate then
  begin
    Waited := 0;

    while (not AppClosed) and (Waited < 30000) do
    begin
      Sleep (100);
      Waited := Waited + 100;
    end;
  end;
end;

procedure CurUninstallStepChanged (CurUninstallStep: TUninstallStep);
begin
  if (CurUninstallStep = usPostUninstall) and not UninstallSilent() and DirExists (ExpandConstant ('{app}')) then
    MsgBox ('녹음, 악보, 영상은 지우지 않고 남겨 두었습니다.' + #13#10#13#10 + ExpandConstant ('{app}'), mbInformation, MB_OK);
end;
