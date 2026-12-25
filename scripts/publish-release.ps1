#Requires -Version 7.0
# scripts/make-installer.ps1이 만든 것을 GitHub 릴리스로 올린다. 올리면 설치한 앱들이 새 버전을 알아본다.
#
#   pwsh scripts/publish-release.ps1
#
# 비공개 초안으로 먼저 올려 GitHub에 있는 파일이 이 PC의 것과 같은지 본 뒤에 공개한다.
# 버전은 CMakeLists.txt, 바뀐 점은 installer/notes.txt에서 온다. 만든 뒤로 커밋이 달라졌으면 올리지 않는다.
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$out = Join-Path $root 'build\installer'
$repository = 'Gazuua/hogyuns-virtual-drum'
$gh = (Get-Command gh -ErrorAction SilentlyContinue)?.Source ?? 'C:\Program Files\GitHub CLI\gh.exe'

$manifest = Get-Content (Join-Path $out 'update.json') -Raw | ConvertFrom-Json
$version = $manifest.version
$tag = "v$version"
$commit = git -C $root rev-parse HEAD
$source = [regex]::Match((Get-Content (Join-Path $root 'CMakeLists.txt') -Raw), 'project\(\w+ VERSION ([\d.]+)').Groups[1].Value

if ($source -ne $version) { throw "CMakeLists.txt는 $source, 만들어 둔 것은 $version. make-installer.ps1을 다시 돌리세요." }
if (git -C $root status --porcelain --untracked-files=no) { throw '커밋하지 않은 변경이 있습니다.' }
if (-not (Select-String -Path (Join-Path $out 'app\읽어보기.txt') -Pattern "\($([regex]::Escape('이 설치본은')) $($commit.Substring(0, 7))" -Quiet)) { throw '설치 파일이 지금 커밋으로 만든 것이 아닙니다. make-installer.ps1을 다시 돌리세요.' }
git -C $root fetch -q origin
if (-not (git -C $root branch -r --contains $commit)) { throw '이 커밋이 GitHub에 없습니다. 먼저 푸시하세요.' }

foreach ($package in $manifest.full, $manifest.small) {
    if ((Get-FileHash (Join-Path $out $package.file)).Hash -ne $package.sha256) { throw "$($package.file)이 update.json과 다릅니다." }
}

$changes = ($manifest.notes | ForEach-Object { "- $_" }) -join "`n"
$text = @"
## 바뀐 점

$changes

## 설치

- **이미 설치했다면** 앱 아래쪽의 **업데이트**를 누르세요 (0.3.0부터). 0.2.0을 쓰고 있다면 이번 한 번만 아래 파일을 받아 그 위에 설치합니다.
- **처음이라면** 아래 **$($manifest.full.file)**($([math]::Round($manifest.full.size / 1MB))MB)를 받아 실행합니다. "Windows의 PC 보호" 창이 뜨면 **추가 정보 → 실행**을 누릅니다. 유료 인증서로 서명하지 않아서 나오는 안내입니다. 관리자 권한은 필요 없습니다.

나머지 파일(Update, update.json)은 앱이 스스로 받는 것이라 받지 않아도 됩니다.

왼손은 키보드, 오른손은 마우스로 치는 키 배열로 시작합니다. 키보드만 쓰려면 앱 아래쪽 상태 줄에서 키 배열을 바꾸세요. 사용법은 함께 설치되는 사용 설명서에 있습니다.

## 필요한 것

- Windows 10 이상 64비트, 디스크 450MB, 유선 이어폰이나 스피커 (블루투스는 소리가 늦습니다)
- 3D 영상 만들기는 OpenGL 4.3을 지원하는 그래픽 카드가 필요하고, RTX 5060에서만 확인했습니다.
- 반주에서 드럼을 빼는 기능은 용량이 큰 도구가 따로 필요해 들어 있지 않습니다.

## 라이선스

프로그램은 AGPL v3이고 소스는 이 저장소에 있습니다. 드럼 소리는 CC0, CC BY, CC BY-SA이며, 만든 사람과 출처는 설치 폴더의 ``kits\default\CREDITS.txt``에 있습니다.
"@
$notesFile = Join-Path $out 'release.md'
[IO.File]::WriteAllText($notesFile, $text)

$files = $manifest.full.file, $manifest.small.file, 'update.json' | ForEach-Object { Join-Path $out $_ }
& $gh release create $tag @files --repo $repository --target $commit --title "Hogyun's Virtual Drum $version" --notes-file $notesFile --draft
if ($LASTEXITCODE -ne 0) { throw '올리지 못했습니다.' }

$uploaded = (& $gh release view $tag --repo $repository --json assets | ConvertFrom-Json).assets
foreach ($file in $files) {
    $there = $uploaded | Where-Object name -eq (Split-Path $file -Leaf)
    if ($there.digest -ne "sha256:$((Get-FileHash $file).Hash.ToLower())") { throw "$(Split-Path $file -Leaf)이 다르게 올라갔습니다. 초안으로 남겨 두었습니다." }
}

& $gh release edit $tag --repo $repository --draft=false --latest
if ($LASTEXITCODE -ne 0) { throw '공개하지 못했습니다. 초안으로 남아 있습니다.' }
"Published: https://github.com/$repository/releases/tag/$tag"
