# Put the Khronos Vulkan headers into .deps\vulkan-headers (build machines without the Vulkan SDK,
# such as CI; the installed application uses the Vulkan loader that comes with the GPU driver).
#   powershell -ExecutionPolicy Bypass -File tools\bootstrap_vulkan_headers.ps1
# Qt declares QVulkanInstance and the other QVulkan* classes only where <vulkan/vulkan.h> is found
# while FORMA itself is compiled; tools\env.ps1 adds this folder to CMAKE_PREFIX_PATH, where Qt's
# CMake package finds it. Version 1.4.350 matches the Vulkan SDK FORMA is developed with.
param([string]$Dest = '')
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
$root = Split-Path -Parent $PSScriptRoot
if (-not $Dest) { $Dest = Join-Path $root '.deps\vulkan-headers' }
$dl = Join-Path $root '.deps\downloads'
New-Item -ItemType Directory -Force $dl | Out-Null

$tag = 'vulkan-sdk-1.4.350.0'
$url = "https://github.com/KhronosGroup/Vulkan-Headers/archive/refs/tags/$tag.zip"
$sha256 = '43441595055ff0f740bd9d417013c1f5b2f5f1f7b0e5ca1d49e3deeb80777ada'

$file = Join-Path $dl "Vulkan-Headers-$tag.zip"
if (-not (Test-Path $file)) {
    Write-Host "GET $url"
    Invoke-WebRequest -UseBasicParsing $url -OutFile "$file.part"
    Move-Item -Force "$file.part" $file
}
$h = (Get-FileHash $file -Algorithm SHA256).Hash.ToLower()
if ($h -ne $sha256) { Remove-Item $file; throw "SHA-256 mismatch for Vulkan-Headers ${tag}: $h != $sha256" }

# Windows' bsdtar (reads zip); a GNU tar earlier on PATH (Git Bash) would read "C:" as a remote host
$tar = Join-Path $env:SystemRoot 'System32\tar.exe'
$work = Join-Path $root '.deps\build\vulkan-headers-extract'
if (Test-Path $work) { Remove-Item -Recurse -Force $work }
# only a folder this script assembled (it holds the marker file) is replaced, anything else must be empty
$marker = 'forma-vulkan-headers-version.txt'
if (Test-Path $Dest) {
    if (Test-Path (Join-Path $Dest $marker)) { Remove-Item -Recurse -Force $Dest }
    elseif (Get-ChildItem -Force $Dest | Select-Object -First 1) { throw "$Dest is not empty and was not made by this script" }
}
New-Item -ItemType Directory -Force $work, $Dest | Out-Null
& $tar -xf $file -C $work
if ($LASTEXITCODE) { throw "could not extract $file" }
$top = Join-Path $work "Vulkan-Headers-$tag"
if (-not (Test-Path (Join-Path $top 'include\vulkan\vulkan.h'))) { throw "unexpected layout in $file" }
Copy-Item -Recurse -Force (Join-Path $top 'include') $Dest
Copy-Item -Force (Join-Path $top 'LICENSE.md') $Dest
Copy-Item -Recurse -Force (Join-Path $top 'LICENSES') $Dest
Remove-Item -Recurse -Force $work
Set-Content -Encoding ascii -Path (Join-Path $Dest $marker) -Value $tag
Write-Host "Vulkan headers ($tag) ready in $Dest"
