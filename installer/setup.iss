; 설치 마법사 (Inno Setup 6). scripts/make-installer.ps1이 부른다.
; 관리자 권한 없이 사용자 폴더에 설치한다: 앱이 제 폴더에 녹음, 악보, 로그를 쓰므로 Program Files에는 둘 수 없다.

#ifndef AppVersion
  #define AppVersion "0.0.0"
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
OutputBaseFilename=HogyunsVirtualDrum-Setup-{#AppVersion}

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
; 이미 압축된 소리라 그대로 담는다
Source: "..\build\installer\app\kits\default\samples\*"; DestDir: "{app}\kits\default\samples"; Flags: ignoreversion recursesubdirs nocompression
; 다시 설치해도 고쳐 둔 킷, 키 배열, 설정은 덮어쓰지 않는다
Source: "..\build\installer\app\kits\kit.json"; DestDir: "{app}\kits"; Flags: onlyifdoesntexist recursesubdirs
Source: "..\build\installer\app\keymaps\*"; DestDir: "{app}\keymaps"; Flags: onlyifdoesntexist
Source: "..\build\installer\settings.json"; DestDir: "{userappdata}\HogyunsVirtualDrum"; Flags: onlyifdoesntexist uninsneveruninstall

[Icons]
Name: "{autoprograms}\{#AppName}"; Filename: "{app}\HogyunsVirtualDrum.exe"; WorkingDir: "{app}"
Name: "{autoprograms}\{#AppName} 사용 설명서"; Filename: "{app}\docs\manual.html"
Name: "{autodesktop}\{#AppName}"; Filename: "{app}\HogyunsVirtualDrum.exe"; WorkingDir: "{app}"; Tasks: desktopicon

[Run]
Filename: "{app}\HogyunsVirtualDrum.exe"; Description: "지금 시작하기"; WorkingDir: "{app}"; Flags: nowait postinstall skipifsilent
Filename: "{app}\docs\manual.html"; Description: "사용 설명서 보기"; Flags: shellexec postinstall skipifsilent unchecked

[Code]
procedure CurUninstallStepChanged (CurUninstallStep: TUninstallStep);
begin
  if (CurUninstallStep = usPostUninstall) and not UninstallSilent() and DirExists (ExpandConstant ('{app}')) then
    MsgBox ('녹음, 악보, 영상은 지우지 않고 남겨 두었습니다.' + #13#10#13#10 + ExpandConstant ('{app}'), mbInformation, MB_OK);
end;
