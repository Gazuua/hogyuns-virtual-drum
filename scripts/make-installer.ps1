#Requires -Version 7.0
# 릴리스에 올릴 것 셋을 build/installer에 만든다:
#   HogyunsVirtualDrum-Setup-<버전>.exe    설치 마법사 (처음 설치하는 사람)
#   HogyunsVirtualDrum-Update-<버전>.exe   소리를 뺀 것 (앱 안의 [업데이트]가 받는다)
#   update.json                            앱이 새 버전을 알아보는 파일. 바뀐 점은 installer/notes.txt에서
#
#   pwsh scripts/make-installer.ps1             # 앱을 빌드하고 설치 파일을 만든다
#   pwsh scripts/make-installer.ps1 -NoBuild    # 이미 빌드한 앱으로 만든다
#
# Inno Setup 6이 있어야 한다: winget install JRSoftware.InnoSetup
param(
    [switch]$NoBuild,
    [string]$ProductName = 'HogyunsVirtualDrum'    # 앱이 켜져 있어 덮어쓸 수 없으면 HogyunsVirtualDrumDev
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$out = Join-Path $root 'build\installer'

$iscc = "$env:LOCALAPPDATA\Programs\Inno Setup 6\ISCC.exe", "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe" | Where-Object { Test-Path $_ } | Select-Object -First 1
if (-not $iscc) { throw 'Inno Setup 6이 없습니다. winget install JRSoftware.InnoSetup' }

if (-not $NoBuild) {
    & (Join-Path $PSScriptRoot 'build.ps1') -ProductName $ProductName
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}

$version = [regex]::Match((Get-Content (Join-Path $root 'CMakeLists.txt') -Raw), 'project\(\w+ VERSION ([\d.]+)').Groups[1].Value
$exe = Join-Path $root "build\release\HogyunsVirtualDrum_artefacts\Release\$ProductName.exe"
if (Test-Path "$out\app") { Remove-Item "$out\app" -Recurse -Force }

python -I -X utf8 (Join-Path $root 'tools\stage_installer.py') $exe "$out\app" $version
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

# 이 PC의 사용자 폴더가 적힌 파일은 나눠 주지 않는다 (시험하느라 잠깐 넣은 코드가 실행 파일에 남은 적이 있다).
$home8 = [regex]::Escape($env:USERPROFILE).Replace('\\', '[\\/]+')
foreach ($file in Get-ChildItem "$out\app" -Recurse -File | Where-Object { $_.Extension -notin '.flac', '.wav', '.png' }) {
    $bytes = [IO.File]::ReadAllBytes($file.FullName)
    if ([Text.Encoding]::Latin1.GetString($bytes) -match $home8 -or [Text.Encoding]::Unicode.GetString($bytes) -match $home8) {
        throw "$($file.Name)에 이 PC의 폴더 경로가 들어 있습니다."
    }
}
$sounds = (Get-Content "$out\app\kits\sounds.id" -Raw).Trim()
$script = Join-Path $root 'installer\setup.iss'
& $iscc /Q "/DAppVersion=$version" "/DSoundsId=$sounds" $script
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
& $iscc /Q "/DAppVersion=$version" "/DSoundsId=$sounds" /DSmall $script
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

function Get-Package([string]$name) {
    $file = Get-Item (Join-Path $out $name)
    [ordered]@{ file = $file.Name; size = $file.Length; sha256 = (Get-FileHash $file).Hash.ToLower() }
}

$notes = @(Get-Content (Join-Path $root 'installer\notes.txt') -Encoding utf8 | ForEach-Object { $_.Trim() } | Where-Object { $_ -and -not $_.StartsWith('#') })
$manifest = [ordered]@{
    version = $version
    notes = $notes
    sounds = $sounds
    full = Get-Package "HogyunsVirtualDrum-Setup-$version.exe"
    small = Get-Package "HogyunsVirtualDrum-Update-$version.exe"
}
[IO.File]::WriteAllText((Join-Path $out 'update.json'), (($manifest | ConvertTo-Json) + "`n"))

foreach ($package in $manifest.full, $manifest.small) {
    "Installer: $(Join-Path $out $package.file) ($([math]::Round($package.size / 1MB))MB)"
}
