# Builds the FORMA release packages under dist\:
#   dist\FORMA-<ver>-win64\                 staged application folder (portable: runs in place; its file list is forma-files.txt)
#   dist\FORMA-<ver>-win64-portable.zip     the same folder as a ZIP archive
#   dist\FORMA-<ver>-win64-setup.exe        per-user installer (IExpress self-extractor + install.ps1)
# Then checks that the staged copy starts and renders with no development tools on PATH, and that its
# update check reaches the releases page (TLS through Windows' Schannel).
# Nothing is signed or uploaded.
# Usage: powershell -File tools\package.ps1 [-Build] [-SkipInstaller] [-CheckBackends default,d3d11,d3d12,opengl,warp]
# -CheckBackends limits the launch check (CI runners have no GPU: no Vulkan driver, no hardware OpenGL).
param([switch]$Build, [switch]$SkipInstaller, [string[]]$CheckBackends = @('default', 'd3d11', 'd3d12', 'opengl', 'warp'))
$ErrorActionPreference = 'Stop'
# "-CheckBackends a,b" arrives as one string with powershell -File: accept both forms
$CheckBackends = @($CheckBackends | ForEach-Object { $_ -split ',' } | ForEach-Object { $_.Trim() } | Where-Object { $_ })
. (Join-Path $PSScriptRoot 'env.ps1')
. (Join-Path $PSScriptRoot 'ziputil.ps1')
$root = Split-Path -Parent $PSScriptRoot
# the version is defined once, in CMakeLists.txt (project(FORMA VERSION x.y.z))
$m = Select-String -Path (Join-Path $root 'CMakeLists.txt') -Pattern 'project\(FORMA VERSION ([0-9]+\.[0-9]+\.[0-9]+)' | Select-Object -First 1
if (-not $m) { throw 'project(FORMA VERSION x.y.z) not found in CMakeLists.txt' }
$version = $m.Matches[0].Groups[1].Value
$name = "FORMA-$version-win64"
$dist = Join-Path $root 'dist'
$stage = Join-Path $dist $name
Push-Location $root
try {
    if ($Build) {
        cmd /c "cmake --build --preset release > build\build_pkg.log 2>&1"
        if ($LASTEXITCODE -ne 0) { throw 'Build failed (see build\build_pkg.log)' }
    }
    $exe = Join-Path $root 'build\release\FORMA.exe'
    if (-not (Test-Path $exe)) { throw 'build\release\FORMA.exe not found; build first (-Build).' }

    # ------------------------------------------------------------ stage
    if (Test-Path $stage) { Remove-Item -Recurse -Force $stage }
    New-Item -ItemType Directory -Force $stage | Out-Null
    Copy-Item $exe $stage
    $wdq = Join-Path $root '.deps\qt\bin\windeployqt.exe'
    if (-not (Test-Path $wdq)) { throw 'windeployqt.exe not found under .deps\qt\bin' }
    # No QML debugger, network-information or touch plugins. TLS (for the update check) uses Windows' own
    # Schannel; the OpenSSL and certificate-only backends are removed below.
    & $wdq --release --qmldir (Join-Path $root 'src\app\qml') --no-translations --no-compiler-runtime `
        --no-system-dxc-compiler --no-opengl-sw --skip-plugin-types qmltooling,networkinformation,generic `
        --dir $stage (Join-Path $stage 'FORMA.exe') | Out-File -Encoding utf8 (Join-Path $root 'build\windeployqt.log')
    if ($LASTEXITCODE -ne 0) { throw 'windeployqt failed (see build\windeployqt.log)' }
    # FORMA pins the Basic Controls style (main.cpp), so the other styles are never loaded.
    foreach ($style in 'Material', 'Universal', 'Imagine', 'Fusion', 'FluentWinUI3') {
        $dir = Join-Path $stage "qml\QtQuick\Controls\$style"
        if (Test-Path $dir) { Remove-Item -Recurse -Force $dir }
        Get-ChildItem $stage -Filter "Qt6QuickControls2$style*.dll" | Remove-Item -Force
    }
    foreach ($leftover in 'qmltooling', 'networkinformation', 'generic') {
        $dir = Join-Path $stage $leftover
        if (Test-Path $dir) { Remove-Item -Recurse -Force $dir }
    }
    Get-ChildItem (Join-Path $stage 'tls') -File -ErrorAction SilentlyContinue | Where-Object { $_.Name -ne 'qschannelbackend.dll' } | Remove-Item -Force
    if (-not (Test-Path (Join-Path $stage 'tls\qschannelbackend.dll'))) { throw 'windeployqt did not deploy tls\qschannelbackend.dll (needed by the update check)' }

    # MSVC runtime DLLs next to the executable (app-local deployment, no admin redistributable needed)
    $crt = Get-ChildItem -Directory (Join-Path $env:VCToolsRedistDir 'x64') -Filter 'Microsoft.VC*.CRT' | Select-Object -First 1
    if (-not $crt) { throw 'MSVC runtime redistributable folder not found (VCToolsRedistDir).' }
    Copy-Item (Join-Path $crt.FullName '*.dll') $stage

    # documents and licenses
    $docs = Join-Path $stage 'docs'
    New-Item -ItemType Directory -Force $docs | Out-Null
    foreach ($d in 'USER_GUIDE.md', 'SHORTCUTS.md', 'PROJECT_SCHEMA.md', 'THIRD_PARTY_NOTICES.md', 'TEST_REPORT.md') {
        $p = Join-Path $root "docs\$d"
        if (Test-Path $p) { Copy-Item $p $docs }
    }
    $lic = Join-Path $stage 'licenses'
    New-Item -ItemType Directory -Force $lic | Out-Null
    $src = Join-Path $root '.deps\src'
    $licMap = @{
        'RDKit-BSD-3-Clause.txt'            = 'rdkit-Release_2026_09_3\license.txt'
        'RingDecomposerLib-BSD-3-Clause.txt' = 'rdkit-Release_2026_09_3\External\RingFamilies\RingDecomposerLib\LICENSE'
        'MPL-2.0-Gemmi-Eigen.txt'           = 'gemmi-0.7.5\LICENSE.txt'
        'Boost-BSL-1.0.txt'                 = 'boost-1.90.0\LICENSE_1_0.txt'
        'zlib.txt'                          = 'zlib-1.3.1\LICENSE'
    }
    foreach ($k in $licMap.Keys) { Copy-Item (Join-Path $src $licMap[$k]) (Join-Path $lic $k) }
    Copy-Item (Join-Path $root 'packaging\licenses\*') $lic -ErrorAction SilentlyContinue
    # CUDA Runtime (statically linked when the build found a CUDA toolkit): ship its EULA
    $cache = Get-Content (Join-Path $root 'build\release\CMakeCache.txt') -ErrorAction SilentlyContinue
    $nvcc = ($cache | Where-Object { $_ -match '^FORMA_NVCC:FILEPATH=' } | Select-Object -First 1) -replace '^FORMA_NVCC:FILEPATH=', ''
    if ($nvcc -and (Test-Path $nvcc)) {
        $eula = Join-Path (Split-Path -Parent (Split-Path -Parent $nvcc)) 'EULA.txt'
        if (-not (Test-Path $eula)) { throw "CUDA EULA not found next to $nvcc" }
        Copy-Item $eula (Join-Path $lic 'NVIDIA-CUDA-EULA.txt')
    }
    $readme = (Get-Content -Raw (Join-Path $root 'packaging\README.txt')).Replace('@FORMA_VERSION@', $version)
    [IO.File]::WriteAllText((Join-Path $stage 'README.txt'), $readme, (New-Object System.Text.UTF8Encoding $false))
    Copy-Item (Join-Path $root 'deps.lock.json') $stage
    Copy-Item (Join-Path $root 'LICENSE') (Join-Path $stage 'LICENSE.txt')

    # The package's file list. The self-updater uses it to tell package files from files that the
    # installer or the user added to the program folder (those are kept across updates).
    $manifest = @(Get-ChildItem -Recurse -File $stage | ForEach-Object { $_.FullName.Substring($stage.Length + 1).Replace('\', '/') }) + 'forma-files.txt' | Sort-Object -Unique
    [IO.File]::WriteAllText((Join-Path $stage 'forma-files.txt'), (($manifest -join "`n") + "`n"), (New-Object System.Text.UTF8Encoding $false))

    # ------------------------------------------------------------ clean-environment launch check
    # Starts the staged copy with only System32 on PATH and no Qt variables, once per graphics
    # backend (default Vulkan, the Direct3D and OpenGL fallbacks, and the WARP software rasterizer).
    Write-Output 'Checking that the staged build starts without development tools on PATH...'
    $cleanPath = "$env:SystemRoot\system32;$env:SystemRoot;$env:SystemRoot\System32\Wbem"
    $checks = @(
        @{ n = 'default';  a = '';                 e = @{} },
        @{ n = 'd3d11';    a = '--backend d3d11';  e = @{} },
        @{ n = 'd3d12';    a = '--backend d3d12';  e = @{} },
        @{ n = 'opengl';   a = '--backend opengl'; e = @{} },
        @{ n = 'warp';     a = '--backend warp';   e = @{} }
    ) | Where-Object { $CheckBackends -contains $_.n }
    if (-not $checks) { throw "no launch checks selected (-CheckBackends $($CheckBackends -join ','))" }
    Add-Type -AssemblyName System.Drawing
    function Get-ViewportLuma([string]$png) {   # mean and spread of the central viewport area's luminance (0-255)
        $bmp = [System.Drawing.Bitmap]::FromFile($png)
        try {
            $sum = 0.0; $sq = 0.0; $n = 0
            for ($x = 300; $x -lt 900; $x += 12) { for ($y = 150; $y -lt 680; $y += 12) {
                $p = $bmp.GetPixel($x, $y); $l = 0.299 * $p.R + 0.587 * $p.G + 0.114 * $p.B; $sum += $l; $sq += $l * $l; $n++ } }
            $mean = $sum / $n
            return @([math]::Round($mean, 1), [math]::Round([math]::Sqrt([math]::Max(0, $sq / $n - $mean * $mean)), 1))
        } finally { $bmp.Dispose() }
    }
    $launchLog = @()
    $refLuma = $null
    foreach ($c in $checks) {
        $shot = Join-Path $dist "clean-launch-$($c.n).png"
        if (Test-Path $shot) { Remove-Item $shot }
        $psi = New-Object System.Diagnostics.ProcessStartInfo
        $psi.FileName = Join-Path $stage 'FORMA.exe'
        $psi.Arguments = "--screenshot `"$shot`" --size 1280x800 --scale 1 --no-recovery $($c.a)"
        $psi.WorkingDirectory = $env:TEMP
        $psi.UseShellExecute = $false
        $psi.RedirectStandardError = $true
        foreach ($v in @('QT_PLUGIN_PATH', 'QML_IMPORT_PATH', 'QML2_IMPORT_PATH', 'QT_QPA_PLATFORM_PLUGIN_PATH', 'QT_OPENGL', 'CMAKE_PREFIX_PATH')) { [void]$psi.EnvironmentVariables.Remove($v) }
        $psi.EnvironmentVariables['PATH'] = $cleanPath
        foreach ($k in $c.e.Keys) { $psi.EnvironmentVariables[$k] = $c.e[$k] }
        $proc = [System.Diagnostics.Process]::Start($psi)
        $err = $proc.StandardError.ReadToEnd()
        $proc.WaitForExit(240000) | Out-Null
        if ($proc.ExitCode -ne 0 -or -not (Test-Path $shot)) { throw "Clean launch check '$($c.n)' failed (exit $($proc.ExitCode)): $err" }
        if ($err -match 'qrc:/\S+\.qml:\d+|module ".*" is not installed') { throw "Clean launch '$($c.n)' reported QML problems: $err" }
        if ($err -notmatch ': ok, settled after') { throw "Clean launch '$($c.n)': the scene did not settle: $err" }
        $luma, $spread = Get-ViewportLuma $shot
        if ($null -eq $refLuma) { $refLuma = $luma }
        # a rendered scene has dark background and bright atoms; an empty viewport is one flat colour
        $blank = $luma -lt 15 -or $spread -lt 4
        $verdict = if ($blank) { 'BLANK VIEWPORT' } elseif ($luma -lt 0.85 * $refLuma) { 'WARNING: darker than the default backend' } else { 'image ok' }
        if ($blank) { throw "Clean launch '$($c.n)' rendered a blank viewport (luma $luma, spread $spread)" }
        $line = "$($c.n): " + ((($err -split "`n") | Where-Object { $_ -match '^screenshot' }) -join '').Trim() + " | viewport luma $luma, spread $spread ($verdict)"
        Write-Output "  $line"
        $launchLog += $line
    }
    # update check from the clean environment: proves the TLS backend is deployed and the feed answers
    $upd = $null
    for ($i = 1; $i -le 3 -and -not $upd; $i++) {
        $psi = New-Object System.Diagnostics.ProcessStartInfo
        $psi.FileName = Join-Path $stage 'FORMA.exe'
        $psi.Arguments = '--check-update'
        $psi.WorkingDirectory = $env:TEMP
        $psi.UseShellExecute = $false
        $psi.RedirectStandardOutput = $true
        $psi.RedirectStandardError = $true
        foreach ($v in @('QT_PLUGIN_PATH', 'QML_IMPORT_PATH', 'QML2_IMPORT_PATH', 'QT_QPA_PLATFORM_PLUGIN_PATH', 'CMAKE_PREFIX_PATH', 'FORMA_UPDATE_FEED')) { [void]$psi.EnvironmentVariables.Remove($v) }
        $psi.EnvironmentVariables['PATH'] = $cleanPath
        $proc = [System.Diagnostics.Process]::Start($psi)
        $out = $proc.StandardOutput.ReadToEnd(); $null = $proc.StandardError.ReadToEnd()
        $proc.WaitForExit(60000) | Out-Null
        $json = $null
        try { $json = $out | ConvertFrom-Json } catch { }
        if ($json -and -not $json.releases) { $upd = [pscustomobject]@{ skipped = $true } }   # built with an empty FORMA_UPDATE_URL
        elseif ($proc.ExitCode -eq 0 -and $json -and $json.state -ne 'error') { $upd = $json }
        elseif ($i -lt 3) { Write-Output "  update check attempt $i failed: $($out.Trim())"; Start-Sleep -Seconds 5 }
        else { throw "Update check from the clean environment failed: $($out.Trim())" }
    }
    $line = if ($upd.skipped) { 'update check: none (this build has no update source)' } else { "update check: $($upd.state), newest release $($upd.latest) (this is $($upd.current))" }
    Write-Output "  $line"
    $launchLog += $line
    $launchLog | Set-Content -Encoding utf8 (Join-Path $dist 'clean-launch-check.txt')

    # ------------------------------------------------------------ portable zip
    $zip = Join-Path $dist "$name-portable.zip"
    if (Test-Path $zip) { Remove-Item $zip }
    New-FormaZip $stage $zip "$name/"
    Write-Output "Portable archive: $zip"

    # ------------------------------------------------------------ installer (IExpress)
    if (-not $SkipInstaller) {
        $work = Join-Path $root 'build\installer'
        if (Test-Path $work) { Remove-Item -Recurse -Force $work }
        New-Item -ItemType Directory -Force $work | Out-Null
        New-FormaZip $stage (Join-Path $work 'payload.zip')
        Copy-Item (Join-Path $root 'packaging\install.ps1') $work
        Copy-Item (Join-Path $root 'packaging\uninstall.ps1') $work
        Set-Content -Encoding ascii (Join-Path $work 'install.cmd') "@powershell.exe -NoProfile -ExecutionPolicy Bypass -File `"%~dp0install.ps1`" %*"
        $setup = Join-Path $dist "$name-setup.exe"
        if (Test-Path $setup) { Remove-Item $setup }
        $sed = @"
[Version]
Class=IEXPRESS
SEDVersion=3
[Options]
PackagePurpose=InstallApp
ShowInstallProgramWindow=1
HideExtractAnimation=0
UseLongFileName=1
InsideCompressed=0
CAB_FixedSize=0
CAB_ResvCodeSigning=0
RebootMode=N
InstallPrompt=%InstallPrompt%
DisplayLicense=%DisplayLicense%
FinishMessage=%FinishMessage%
TargetName=%TargetName%
FriendlyName=%FriendlyName%
AppLaunched=%AppLaunched%
PostInstallCmd=%PostInstallCmd%
AdminQuietInstCmd=%AdminQuietInstCmd%
UserQuietInstCmd=%UserQuietInstCmd%
SourceFiles=SourceFiles
[Strings]
InstallPrompt=Install FORMA $version for the current user? No administrator rights are needed.
DisplayLicense=
FinishMessage=
TargetName=$setup
FriendlyName=FORMA $version Setup
AppLaunched=cmd /c install.cmd
PostInstallCmd=<None>
AdminQuietInstCmd=cmd /c install.cmd -Quiet
UserQuietInstCmd=cmd /c install.cmd -Quiet
FILE0="install.cmd"
FILE1="install.ps1"
FILE2="uninstall.ps1"
FILE3="payload.zip"
[SourceFiles]
SourceFiles0=$work\
[SourceFiles0]
%FILE0%=
%FILE1%=
%FILE2%=
%FILE3%=
"@
        $sedPath = Join-Path $work 'forma.sed'
        Set-Content -Encoding ascii $sedPath $sed
        $p = Start-Process -FilePath "$env:SystemRoot\System32\iexpress.exe" -ArgumentList @('/N', '/Q', $sedPath) -PassThru -Wait
        if (-not (Test-Path $setup)) { throw "IExpress did not produce $setup (exit $($p.ExitCode))" }
        Write-Output "Installer: $setup"
    }

    # ------------------------------------------------------------ checksums
    $sums = Get-ChildItem $dist -File -Filter "$name-*" | Where-Object { $_.Extension -in '.zip', '.exe' } | ForEach-Object {
        '{0}  {1}' -f (Get-FileHash -Algorithm SHA256 $_.FullName).Hash.ToLower(), $_.Name }
    # LF line endings, so that `sha256sum -c SHA256SUMS.txt` also works (Linux, WSL, Git Bash)
    [IO.File]::WriteAllText((Join-Path $dist 'SHA256SUMS.txt'), (($sums -join "`n") + "`n"), [Text.Encoding]::ASCII)
    $sums
} finally {
    Pop-Location
}
