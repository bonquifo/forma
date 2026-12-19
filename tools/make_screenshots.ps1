# Regenerates the deliverable screenshot set in docs\screenshots and the side-by-side
# comparisons against the approved references in docs\screenshots\compare.
# Every image is a live capture of FORMA.exe (screenshot mode); nothing is composited
# into the UI. Usage: powershell -File tools\make_screenshots.ps1 [-Build]
param([switch]$Build)
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'env.ps1')
$root = Split-Path -Parent $PSScriptRoot
Push-Location $root
try {
    if ($Build) {
        cmd /c "cmake --build --preset release > build\build_app.log 2>&1"
        if ($LASTEXITCODE -ne 0) { throw 'Build failed (see build\build_app.log)' }
    }
    $out = Join-Path $root 'docs\screenshots'
    New-Item -ItemType Directory -Force $out | Out-Null
    $shots = @(
        @{ n = '01-silicon_1586x992_100pct';      a = '--scene silicon --size 1586x992 --scale 1' },
        @{ n = '02-conformer_1586x992_100pct';    a = '--scene conformer --size 1586x992 --scale 1' },
        @{ n = '03-orbital_1586x992_100pct';      a = '--scene orbital --size 1586x992 --scale 1' },
        @{ n = '04-salt_1586x992_100pct';         a = '--scene salt --size 1586x992 --scale 1' },
        @{ n = '05-ethanol_1586x992_100pct';      a = '--scene ethanol --size 1586x992 --scale 1' },
        @{ n = '06-hydrogen-3pz_1586x992_100pct'; a = '--scene orbital-3pz --size 1586x992 --scale 1' },
        @{ n = 'silicon_3840x2160_200pct';        a = '--scene silicon --size 1920x1080 --scale 2' },
        @{ n = 'silicon_1280x800_100pct';         a = '--scene silicon --size 1280x800 --scale 1' },
        @{ n = 'silicon_1586x992_150pct';         a = '--scene silicon --size 1586x992 --scale 1.5' },
        @{ n = 'conformer_1280x800_100pct';       a = '--scene conformer --size 1280x800 --scale 1' },
        @{ n = 'orbital_1280x800_100pct';         a = '--scene orbital --size 1280x800 --scale 1' },
        @{ n = 'silicon_quad_1586x992';           a = '--scene silicon --size 1586x992 --scale 1 --layout quad' },
        @{ n = 'orbital_pathtraced_1586x992';     a = '--scene orbital --size 1586x992 --scale 1 --path-traced' },
        @{ n = 'nucleus_1586x992';                a = '--scene nucleus --size 1586x992 --scale 1' },
        @{ n = 'crambin_1586x992';                a = '--scene crambin --size 1586x992 --scale 1' }
    )
    $log = @()
    foreach ($s in $shots) {
        $png = Join-Path $out ($s.n + '.png')
        $argv = @('--screenshot', $png, '--no-recovery') + ($s.a -split ' ')
        $p = Start-Process -FilePath 'build\release\FORMA.exe' -ArgumentList $argv -RedirectStandardError 'build\shot_err.log' -RedirectStandardOutput 'build\shot_out.log' -PassThru -NoNewWindow
        $null = $p.Handle   # cache the handle so ExitCode is available after WaitForExit
        if (-not $p.WaitForExit(180000)) { $p.Kill(); throw "timeout: $($s.n)" }
        $err = Get-Content 'build\shot_err.log' -Raw
        if ($p.ExitCode -ne 0) { throw "FORMA failed for $($s.n): $err" }
        if ($err -match 'qrc:/\S+\.qml:\d+') { throw "QML warning in $($s.n): $err" }
        $line = ($err -split "`n" | Where-Object { $_ -match '^screenshot ' } | Select-Object -Last 1).Trim()
        Write-Output $line
        $log += $line
    }
    $log | Set-Content -Encoding utf8 (Join-Path $out 'capture-log.txt')
    & "$root\.deps\venv\Scripts\python.exe" "$root\tools\make_comparisons.py" "$root"
    if ($LASTEXITCODE -ne 0) { throw 'comparison generation failed' }
} finally {
    Pop-Location
}
