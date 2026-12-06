#Requires -Version 7.0
# 코어 자동 테스트를 빌드해 돌린다.
# 코어만 담은 콘솔 프로그램(hvd_core_tests)이라 JUCE와 앱 전체를 빌드·링크하지 않는다.
# 본 프로그램의 `--coretests <보고서>`도 같은 검사다 (자체 검사가 부른다).
#
#   pwsh scripts/test.ps1
#   pwsh scripts/test.ps1 -Config Debug     # assert를 켠 Debug 빌드로 (JUCE는 빌드하지 않는다)
param(
    [ValidateSet('Release', 'Debug', 'RelWithDebInfo')]
    [string]$Config = 'Release',
    [string]$ProductName = 'HogyunsVirtualDrum',   # 빌드 폴더의 설정을 바꾸지 않게 build.ps1에 그대로 넘긴다
    [switch]$Low                                   # 낮은 우선순위로 빌드
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot

& (Join-Path $PSScriptRoot 'build.ps1') -Config $Config -ProductName $ProductName -Target hvd_core_tests -Low:$Low
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

$exe = Join-Path $root "build\$($Config.ToLower())\hvd_core_tests.exe"
[Console]::OutputEncoding = [Text.Encoding]::UTF8
& $exe
exit $LASTEXITCODE
