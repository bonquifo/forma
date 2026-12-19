# Import the MSVC x64 developer environment and FORMA dependency paths into
# the current PowerShell session.  Usage:  . tools\env.ps1
$ErrorActionPreference = 'Stop'
$script:FormaRoot = Split-Path -Parent $PSScriptRoot

if (-not $env:FORMA_MSVC_READY) {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    $vs = & $vswhere -latest -prerelease -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $vs) { throw "Visual Studio with the C++ x64 toolset was not found." }
    $vcvars = Join-Path $vs 'VC\Auxiliary\Build\vcvars64.bat'
    $lines = cmd /c "`"$vcvars`" >nul 2>&1 && set"
    foreach ($l in $lines) {
        $i = $l.IndexOf('=')
        if ($i -gt 0) { Set-Item -Path ("env:" + $l.Substring(0, $i)) -Value $l.Substring($i + 1) }
    }
    $ninjaDir = Join-Path $vs 'Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja'
    if (Test-Path $ninjaDir) { $env:PATH = "$ninjaDir;$env:PATH" }
    $env:FORMA_MSVC_READY = '1'
}
$env:FORMA_DEPS = Join-Path $script:FormaRoot '.deps'
$env:CMAKE_PREFIX_PATH = @(
    (Join-Path $env:FORMA_DEPS 'qt'),
    (Join-Path $env:FORMA_DEPS 'boost'),
    (Join-Path $env:FORMA_DEPS 'rdkit'),
    (Join-Path $env:FORMA_DEPS 'gemmi')
) -join ';'
# Vulkan headers for machines without the Vulkan SDK (tools\bootstrap_vulkan_headers.ps1)
$vkHeaders = Join-Path $env:FORMA_DEPS 'vulkan-headers'
if (Test-Path (Join-Path $vkHeaders 'include\vulkan\vulkan.h')) { $env:CMAKE_PREFIX_PATH += ";$vkHeaders" }
$qtbin = Join-Path $env:FORMA_DEPS 'qt\bin'
if ($env:PATH -notlike "*$qtbin*") { $env:PATH = "$qtbin;$env:PATH" }
