# Configure and build FORMA.  Usage:  powershell -File tools\build.ps1 [-Preset release] [-Clean]
param(
    [string]$Preset = 'release',
    [switch]$Clean
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'env.ps1')
$root = Split-Path -Parent $PSScriptRoot
Push-Location $root
try {
    if ($Clean -and (Test-Path "build\$Preset")) { Remove-Item -Recurse -Force "build\$Preset" }
    cmake --preset $Preset
    if ($LASTEXITCODE -ne 0) { throw "CMake configure failed" }
    cmake --build --preset $Preset
    if ($LASTEXITCODE -ne 0) { throw "Build failed" }
} finally {
    Pop-Location
}
