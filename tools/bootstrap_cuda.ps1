# Assemble the parts of the CUDA toolkit that FORMA's build needs into .deps\cuda (build machines
# and CI only; the installed application never needs a CUDA toolkit).
#   powershell -ExecutionPolicy Bypass -File tools\bootstrap_cuda.ps1
# Downloads NVIDIA's redistributable archives for CUDA 13.5.1 (supports MSVC 19.20-19.59, i.e. up to
# Visual Studio 2026): nvcc, the CUDA C runtime headers (crt), NVVM, the CUDA runtime (cudart_static)
# and CCCL. Each archive is verified against the SHA-256 published in NVIDIA's redistrib_13.5.1.json.
# Afterwards point CUDA_PATH at .deps\cuda before configuring (FORMA's CMake looks for nvcc there).
param([string]$Dest = '')
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
$root = Split-Path -Parent $PSScriptRoot
if (-not $Dest) { $Dest = Join-Path $root '.deps\cuda' }
$dl = Join-Path $root '.deps\downloads'
New-Item -ItemType Directory -Force $dl | Out-Null

$base = 'https://developer.download.nvidia.com/compute/cuda/redist/'
$version = '13.5.1'
# relative path in the redistributable tree, SHA-256 (from redistrib_13.5.1.json)
$archives = @(
    @('cuda_nvcc/windows-x86_64/cuda_nvcc-windows-x86_64-13.5.79-archive.zip', 'e65a7099659847ab60ab585a476a9650de67b5a62db1c54a29e628f171073090'),
    @('cuda_crt/windows-x86_64/cuda_crt-windows-x86_64-13.5.79-archive.zip', 'e4e5bd6e8cdacc935e85c82c26fca462cbfdd13eb73b6b4928e96c3f1cadcde9'),
    @('libnvvm/windows-x86_64/libnvvm-windows-x86_64-13.5.79-archive.zip', 'b2181535fdbcb91887c3aa12db7d4decbc851b0d0d400b83994dc5dc036fc74b'),
    @('cuda_cudart/windows-x86_64/cuda_cudart-windows-x86_64-13.5.76-archive.zip', '63e35198e7eb0a07d109dd57806eeadc35df4234b18a0005e95243268a6309fa'),
    @('cccl/windows-x86_64/cccl-windows-x86_64-13.3.5.0.6-archive.zip', '33b31a28db58aff9bd0a60a53e8424086b65da0684dade8f3c81ff2ff6f6a563')
)

# Windows' bsdtar (reads zip); a GNU tar earlier on PATH (Git Bash) would read "C:" as a remote host
$tar = Join-Path $env:SystemRoot 'System32\tar.exe'
$work = Join-Path $root '.deps\build\cuda-extract'
if (Test-Path $work) { Remove-Item -Recurse -Force $work }
# start from an empty folder so that files of another CUDA version cannot remain; only a folder this
# script assembled (it holds the marker file) is cleared, anything else must be empty
$marker = 'forma-cuda-version.txt'
if (Test-Path $Dest) {
    if (Test-Path (Join-Path $Dest $marker)) { Remove-Item -Recurse -Force $Dest }
    elseif (Get-ChildItem -Force $Dest | Select-Object -First 1) { throw "$Dest is not empty and was not made by this script" }
}
New-Item -ItemType Directory -Force $work, $Dest | Out-Null
foreach ($a in $archives) {
    $name = Split-Path -Leaf $a[0]
    $file = Join-Path $dl $name
    if (-not (Test-Path $file)) {
        Write-Host "GET $base$($a[0])"
        Invoke-WebRequest -UseBasicParsing ($base + $a[0]) -OutFile "$file.part"
        Move-Item -Force "$file.part" $file
    }
    $h = (Get-FileHash $file -Algorithm SHA256).Hash.ToLower()
    if ($h -ne $a[1]) { Remove-Item $file; throw "SHA-256 mismatch for ${name}: $h != $($a[1])" }
    # each archive holds one top-level folder (<name without .zip>) laid out like the toolkit root
    & $tar -xf $file -C $work
    if ($LASTEXITCODE) { throw "could not extract $name" }
    $top = Join-Path $work ([IO.Path]::GetFileNameWithoutExtension($name))
    if (-not (Test-Path $top)) { throw "unexpected layout in $name" }
    Copy-Item -Recurse -Force (Join-Path $top '*') $Dest
    if ($name -like 'cuda_nvcc-*') {
        # the CUDA Toolkit EULA; packaging ships it because cudart_static is linked into FORMA.exe
        Copy-Item -Force (Join-Path $top 'LICENSE') (Join-Path $Dest 'EULA.txt')
    }
}
Remove-Item -Recurse -Force $work
if (-not (Test-Path (Join-Path $Dest 'bin\nvcc.exe'))) { throw 'nvcc.exe missing after extraction' }
if (-not (Test-Path (Join-Path $Dest 'lib\x64\cudart_static.lib'))) { throw 'cudart_static.lib missing after extraction' }
Set-Content -Encoding ascii -Path (Join-Path $Dest $marker) -Value $version
Write-Host "CUDA $version (build subset) ready in $Dest"
