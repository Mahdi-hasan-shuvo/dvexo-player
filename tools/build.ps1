# One-command build: fetch pinned deps, bootstrap vcpkg, configure, build, test.
#   powershell -ExecutionPolicy Bypass -File tools\build.ps1 [-Config release|debug] [-NoTests]
param(
    [ValidateSet('debug', 'release')][string]$Config = 'release',
    [switch]$NoTests
)
$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
Set-Location $root

# 1. MSVC developer environment (x64).
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vs) { throw 'MSVC x64 build tools not found (install VS 2022 Build Tools, C++ workload).' }
if (-not $env:VCToolsInstallDir) {
    $envDump = cmd /c "`"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && set"
    foreach ($line in $envDump) { if ($line -match '^([^=]+)=(.*)$') { Set-Item "env:$($matches[1])" $matches[2] } }
}

# 2. Pinned, checksum-verified binaries (libmpv).
python tools\fetch_deps.py
if ($LASTEXITCODE) { throw 'fetch_deps failed' }

# 3. vcpkg (official repo, pinned by builtin-baseline in vcpkg.json).
if (-not (Test-Path .deps\vcpkg\vcpkg.exe)) {
    git clone --filter=blob:none https://github.com/microsoft/vcpkg.git .deps\vcpkg
    & .deps\vcpkg\bootstrap-vcpkg.bat -disableMetrics
}

# 4. Configure, build, test.
cmake --preset $Config
if ($LASTEXITCODE) { throw 'configure failed' }
cmake --build --preset $Config
if ($LASTEXITCODE) { throw 'build failed' }
if (-not $NoTests) {
    ctest --preset $Config
    if ($LASTEXITCODE) { throw 'tests failed' }
}
Write-Host "Built: build\$Config\bin\player.exe"
