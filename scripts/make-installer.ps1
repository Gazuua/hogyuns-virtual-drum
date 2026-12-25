#Requires -Version 7.0
# 설치 마법사를 만든다: build/installer/HogyunsVirtualDrum-Setup-<버전>.exe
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

python -I -X utf8 (Join-Path $root 'tools\stage_installer.py') $exe "$out\app"
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

& $iscc /Q "/DAppVersion=$version" (Join-Path $root 'installer\setup.iss')
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

$made = Get-Item "$out\HogyunsVirtualDrum-Setup-$version.exe"
"Installer: $($made.FullName) ($([math]::Round($made.Length / 1MB))MB)"
