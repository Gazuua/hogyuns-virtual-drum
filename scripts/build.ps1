#Requires -Version 7.0
# 빌드 스크립트: Visual Studio 개발 환경을 불러온 뒤 CMake + Ninja로 빌드한다.
#
#   pwsh scripts/build.ps1                  # Release 빌드
#   pwsh scripts/build.ps1 -Config Debug    # Debug 빌드
#   pwsh scripts/build.ps1 -Run             # 빌드 후 실행
#   pwsh scripts/build.ps1 -Clean           # 빌드 폴더를 지우고 다시 빌드 (*_previous.exe는 남긴다)
#   pwsh scripts/build.ps1 -ProductName HogyunsVirtualDrumDev
#                                           # 프로그램이 켜져 있을 때: 다른 이름의 실행 파일로 빌드
#   pwsh scripts/build.ps1 -Target hvd_core_tests
#                                           # 한 대상만 빌드 (scripts/test.ps1이 쓴다)
#   pwsh scripts/build.ps1 -Low             # 낮은 우선순위로 빌드 (드럼을 치는 중에 빌드할 때)
#
# JUCE의 보조 도구(juceaide)는 쓰지 않는다. CMakeLists.txt가 JUCE 모듈을 직접 컴파일한다.
param(
    [ValidateSet('Release', 'Debug', 'RelWithDebInfo')]
    [string]$Config = 'Release',
    [string]$ProductName = 'HogyunsVirtualDrum',
    [string]$Target,
    [switch]$Run,
    [switch]$Clean,
    [switch]$Low
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot

# 컴파일러들은 이 프로세스의 우선순위를 물려받는다.
if ($Low) {
    [System.Diagnostics.Process]::GetCurrentProcess().PriorityClass = 'BelowNormal'
}

# 이미 개발자 셸 안이면 다시 불러오지 않는다.
if (-not $env:VSCMD_VER) {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (-not (Test-Path $vswhere)) {
        throw 'vswhere.exe not found. Install Visual Studio Build Tools with the C++ workload.'
    }

    $vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $vs) {
        throw 'No Visual Studio installation with the C++ build tools was found.'
    }

    # 개발자 셸이 시작하면서 vswhere를 찾으므로 PATH에 넣어 둔다.
    $env:PATH = (Split-Path $vswhere) + ';' + $env:PATH

    Import-Module (Join-Path $vs 'Common7\Tools\Microsoft.VisualStudio.DevShell.dll')
    Enter-VsDevShell -VsInstallPath $vs -SkipAutomaticLocation -DevCmdArguments '-arch=x64 -host_arch=x64' | Out-Null
}

$buildDir = Join-Path $root (Join-Path 'build' $Config.ToLower())

# JUCE에 얹는 수정(scripts/juce-patches)이 빠져 있으면 붙인다.
if (Test-Path (Join-Path $root 'external\JUCE\.git')) {
    & (Join-Path $PSScriptRoot 'patch-juce.ps1')
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
}

# 되돌림용으로 남겨 둔 지난 실행 파일(*_previous.exe)은 지우지 않는다.
if ($Clean -and (Test-Path $buildDir)) {
    $artefacts = Join-Path $buildDir 'HogyunsVirtualDrum_artefacts'
    Get-ChildItem $buildDir -Force | Where-Object { $_.FullName -ne $artefacts } | Remove-Item -Recurse -Force

    if (Test-Path $artefacts) {
        Get-ChildItem $artefacts -Recurse -File -Force | Where-Object { $_.Name -notlike '*_previous.exe' } | Remove-Item -Force
        Get-ChildItem $artefacts -Recurse -File -Filter '*_previous.exe' | ForEach-Object { "Kept: $($_.FullName)" }
    }
}

cmake -S $root -B $buildDir -G Ninja "-DCMAKE_BUILD_TYPE=$Config" "-DHVD_PRODUCT_NAME=$ProductName"
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

if ($Target) {
    cmake --build $buildDir --target $Target
    if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
    "Built: $Target"
    exit 0
}

cmake --build $buildDir
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

$exe = Join-Path $buildDir "HogyunsVirtualDrum_artefacts\$Config\$ProductName.exe"
"Built: $exe"

if ($Run) {
    Start-Process -FilePath $exe
}
