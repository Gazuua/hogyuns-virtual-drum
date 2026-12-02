#Requires -Version 7.0
# external/JUCE에 scripts/juce-patches의 수정을 붙인다. 이미 붙어 있으면 넘어간다.
# fetch-juce.ps1과 build.ps1이 부르므로 따로 돌릴 일은 없다.
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$juce = Join-Path $root 'external\JUCE'

if (-not (Test-Path (Join-Path $juce '.git'))) {
    'external/JUCE not found. Run scripts/fetch-juce.ps1 first.'
    exit 1
}

foreach ($patch in Get-ChildItem (Join-Path $PSScriptRoot 'juce-patches') -Filter *.patch | Sort-Object Name) {
    # 거꾸로 붙여지면 이미 붙어 있는 것이다.
    git -C $juce apply --reverse --check $patch.FullName 2>$null
    if ($LASTEXITCODE -eq 0) { continue }

    git -C $juce apply $patch.FullName
    if ($LASTEXITCODE -ne 0) { throw "could not apply $($patch.Name) to external/JUCE" }
    "JUCE patch applied: $($patch.Name)"
}

exit 0
