# Assemble the parts of the CUDA toolkit that FORMA's build needs into .deps\cuda (build machines
# and CI only; the installed application never needs a CUDA toolkit).
#   powershell -ExecutionPolicy Bypass -File tools\bootstrap_cuda.ps1
# Downloads NVIDIA's redistributable archives for CUDA 13.1.1 (the toolkit FORMA is developed with):
# nvcc, the CUDA C runtime headers (crt), NVVM, the CUDA runtime (cudart_static) and CCCL.
# Each archive is verified against the SHA-256 published in NVIDIA's redistrib_13.1.1.json.
# Afterwards point CUDA_PATH at .deps\cuda before configuring (FORMA's CMake looks for nvcc there).
param([string]$Dest = '')
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
$root = Split-Path -Parent $PSScriptRoot
if (-not $Dest) { $Dest = Join-Path $root '.deps\cuda' }
$dl = Join-Path $root '.deps\downloads'
New-Item -ItemType Directory -Force $dl | Out-Null

$base = 'https://developer.download.nvidia.com/compute/cuda/redist/'
# relative path in the redistributable tree, SHA-256 (from redistrib_13.1.1.json)
$archives = @(
    @('cuda_nvcc/windows-x86_64/cuda_nvcc-windows-x86_64-13.1.115-archive.zip', 'cd3865bed3035f8773e4a6b6a83e78c57d704fdd136707e2d4813dda9b39e416'),
    @('cuda_crt/windows-x86_64/cuda_crt-windows-x86_64-13.1.115-archive.zip', '70ceb7b7c5ef29fab700000fd0b127b7ffd4c8a78eac413ed2c39eb94437580c'),
    @('libnvvm/windows-x86_64/libnvvm-windows-x86_64-13.1.115-archive.zip', '79467dd741bb2e13b63370446d0049e6a382b0955b001ab65f2fb37a6a0ff9b7'),
    @('cuda_cudart/windows-x86_64/cuda_cudart-windows-x86_64-13.1.80-archive.zip', 'e6f76dba2be1850a08168e90d868b12368aacb6c7d71871efb019f2d9648e877'),
    @('cuda_cccl/windows-x86_64/cuda_cccl-windows-x86_64-13.1.115-archive.zip', '23dd0b6cde26c5a3c9a86e9e29f4067449e32e0e6e220c2a9ffbaeee32277db3')
)

# Windows' bsdtar (reads zip); a GNU tar earlier on PATH (Git Bash) would read "C:" as a remote host
$tar = Join-Path $env:SystemRoot 'System32\tar.exe'
$work = Join-Path $root '.deps\build\cuda-extract'
if (Test-Path $work) { Remove-Item -Recurse -Force $work }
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
Write-Host 'CUDA toolkit (build subset) ready in' $Dest
