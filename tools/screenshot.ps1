# Render FORMA to a PNG in automation mode and print QML / runtime warnings.
# Usage: powershell -File tools\screenshot.ps1 -Out docs\screenshots\x.png [-Scene silicon] [-Size 1586x992] [-Scale 1.0] [-Extra "--layout","quad"] [-Build]
param(
    [string]$Out = 'docs\screenshots\shot.png',
    [string]$Scene = '',
    [string]$Size = '1586x992',
    [string]$Scale = '',
    [string]$Extra = "",
    [switch]$Build,
    [int]$TimeoutSec = 120
)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'env.ps1')
$root = Split-Path -Parent $PSScriptRoot
Push-Location $root
try {
    if ($Build) {
        cmd /c "cmake --build --preset release > build\build_app.log 2>&1"
        if ($LASTEXITCODE -ne 0) { Get-Content build\build_app.log | Select-String -Pattern 'error|FAILED' | Select-Object -First 30; throw 'Build failed' }
    }
    $dir = Split-Path -Parent $Out
    if ($dir) { New-Item -ItemType Directory -Force $dir | Out-Null }
    $args = @('--screenshot', $Out, '--size', $Size, '--no-recovery')
    if ($Scene) { $args += @('--scene', $Scene) }
    if ($Scale) { $args += @('--scale', $Scale) }
    if ($Extra) { $args += ($Extra -split " " | Where-Object { $_ }) }
    $p = Start-Process -FilePath 'build\release\FORMA.exe' -ArgumentList $args -RedirectStandardError 'build\run_err.log' -RedirectStandardOutput 'build\run_out.log' -PassThru -NoNewWindow
    $null = $p.Handle
    if (-not $p.WaitForExit($TimeoutSec * 1000)) { $p.Kill(); Write-Output 'TIMEOUT' }
    Write-Output ("exit=" + $p.ExitCode)
    Get-Content 'build\run_err.log' | Select-Object -First 80
} finally {
    Pop-Location
}
