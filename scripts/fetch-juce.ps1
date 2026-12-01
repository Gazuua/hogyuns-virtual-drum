# JUCE를 고정 버전으로 external/JUCE 에 내려받고, scripts/juce-patches의 수정을 붙인다.
# 이미 받아 두었으면 수정만 확인한다.
param(
    [string]$Tag = '9.0.6'
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$target = Join-Path $root 'external\JUCE'

if (Test-Path (Join-Path $target 'CMakeLists.txt')) {
    "JUCE already present: $target"
}
else {
    New-Item -ItemType Directory -Force (Join-Path $root 'external') | Out-Null
    git clone --depth 1 --branch $Tag https://github.com/juce-framework/JUCE.git $target
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}

& (Join-Path $PSScriptRoot 'patch-juce.ps1')
exit $LASTEXITCODE
