# Run FORMA's automated tests.  Usage:  powershell -File tools\test.ps1 [-Preset release] [-Gui]
# Reports: build\<preset>\test-reports\<test>.txt and .xml (JUnit).
param(
    [string]$Preset = 'release',
    [switch]$Gui      # also run the GUI smoke/screenshot tests (needs a GPU or the WARP/llvmpipe fallback)
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'env.ps1')
$root = Split-Path -Parent $PSScriptRoot
Push-Location $root
try {
    $args = @('--preset', $Preset)
    if (-not $Gui) { $args += @('-LE', 'gui') }
    ctest @args
    $rc = $LASTEXITCODE
    $reports = Join-Path $root "build\$Preset\test-reports"
    if (Test-Path $reports) {
        Get-ChildItem $reports -Filter *.txt | ForEach-Object {
            Select-String -Path $_.FullName -Pattern '^Totals:' | ForEach-Object { "{0,-16} {1}" -f $_.Filename.Replace('.txt', ''), $_.Line }
        }
    }
    exit $rc
} finally {
    Pop-Location
}
