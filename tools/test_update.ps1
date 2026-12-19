# End-to-end check of FORMA's self-update on this computer. It opens FORMA's window, so it is
# run by hand (after tools\package.ps1), not in CI.
#
#  1. installs dist\FORMA-<version>-win64-setup.exe into a scratch folder (no Start menu entry,
#     file association or Settings > Apps entry) and adds a file that the user keeps there;
#  2. serves a fake newer release from 127.0.0.1: the same build repackaged as 9.9.9 with a
#     marker file, plus its SHA256SUMS.txt (tools\update_feed_server.py, speed-limited);
#  3. starts the installed FORMA with FORMA_UPDATE_FEED pointing at that server, waits for the
#     title bar's "New update available! 9.9.9" and clicks it through UI Automation;
#  4. checks that FORMA downloaded and verified the package, closed, replaced its program folder,
#     kept the user's file and the uninstall script, removed the previous folder and started again.
# Screenshots of each step are written to the work folder.
# -Rollback serves a 9.9.9 that cannot start (its QtQuick.Layouts module is missing; the installer
# part needs no QML) and checks instead that the previous version is restored and started again.
# Usage: powershell -File tools\test_update.ps1 [-Rollback] [-Work <folder>] [-RateKBps 3000] [-Python python]
param([switch]$Rollback, [string]$Work = (Join-Path $env:TEMP 'forma-update-test'), [int]$RateKBps = 3000, [string]$Python = 'python')
$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'ziputil.ps1')
$root = Split-Path -Parent $PSScriptRoot
$m = Select-String -Path (Join-Path $root 'CMakeLists.txt') -Pattern 'project\(FORMA VERSION ([0-9]+\.[0-9]+\.[0-9]+)' | Select-Object -First 1
$version = $m.Matches[0].Groups[1].Value
$stage = Join-Path $root "dist\FORMA-$version-win64"
$setup = Join-Path $root "dist\FORMA-$version-win64-setup.exe"
if (-not (Test-Path $setup) -or -not (Test-Path (Join-Path $stage 'forma-files.txt'))) { throw "Run tools\package.ps1 first (dist\FORMA-$version-win64 and its setup.exe are needed)." }
$fake = '9.9.9'

# the work folder is deleted and recreated: only ever one this script made
$tag = 'forma-update-test.txt'
if (Test-Path $Work) {
    if (-not (Test-Path (Join-Path $Work $tag))) { throw "$Work exists and was not made by this script; choose another -Work folder." }
    Remove-Item -Recurse -Force $Work
}
New-Item -ItemType Directory -Force $Work | Out-Null
Set-Content (Join-Path $Work $tag) 'Scratch folder of tools\test_update.ps1; safe to delete.'

Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes, System.Drawing
Add-Type -ReferencedAssemblies System.Drawing @'
using System; using System.Drawing; using System.Text; using System.Runtime.InteropServices;
public static class FormaWin {
    [DllImport("user32.dll")] static extern bool SetProcessDPIAware();
    delegate bool EnumProc(IntPtr h, IntPtr l);
    [DllImport("user32.dll")] static extern bool EnumWindows(EnumProc f, IntPtr l);
    [DllImport("user32.dll")] static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetClassName(IntPtr h, StringBuilder s, int n);
    [DllImport("user32.dll", CharSet = CharSet.Unicode)] static extern int GetWindowText(IntPtr h, StringBuilder s, int n);
    [DllImport("user32.dll")] static extern IntPtr GetDlgItem(IntPtr h, int id);
    [DllImport("user32.dll")] static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32.dll")] static extern bool PostMessage(IntPtr h, uint msg, IntPtr w, IntPtr l);
    // text of a Windows message box (its message is the static control 0xFFFF); null for other windows
    public static string MessageText(IntPtr h) {
        var c = new StringBuilder(64); GetClassName(h, c, 64);
        if (c.ToString() != "#32770") return null;
        IntPtr t = GetDlgItem(h, 0xFFFF); if (t == IntPtr.Zero) return null;
        var s = new StringBuilder(2048); GetWindowText(t, s, 2048);
        return s.Length > 0 ? s.ToString() : null;
    }
    public static IntPtr FindMessageBox(int pid) {
        IntPtr found = IntPtr.Zero;
        EnumWindows((h, l) => { uint p; GetWindowThreadProcessId(h, out p);
            if (p == pid && IsWindowVisible(h) && MessageText(h) != null) { found = h; return false; } return true; }, IntPtr.Zero);
        return found;
    }
    public static void Close(IntPtr h) { PostMessage(h, 0x0010, IntPtr.Zero, IntPtr.Zero); }   // WM_CLOSE answers a one-button box
    [DllImport("user32.dll")] static extern bool GetWindowRect(IntPtr h, out RECT r);
    [DllImport("user32.dll")] static extern bool PrintWindow(IntPtr h, IntPtr dc, uint flags);
    [StructLayout(LayoutKind.Sequential)] struct RECT { public int L, T, R, B; }
    static FormaWin() { SetProcessDPIAware(); }
    public static void Save(IntPtr h, string path) {
        RECT r; if (!GetWindowRect(h, out r) || r.R <= r.L || r.B <= r.T) return;
        using (var bmp = new Bitmap(r.R - r.L, r.B - r.T)) {
            using (var g = Graphics.FromImage(bmp)) { IntPtr dc = g.GetHdc(); PrintWindow(h, dc, 2); g.ReleaseHdc(dc); }
            bmp.Save(path, System.Drawing.Imaging.ImageFormat.Png);
        }
    }
}
'@
function Save-Window([System.Diagnostics.Process]$p, [string]$name) {
    $p.Refresh()
    if ($p.MainWindowHandle -ne [IntPtr]::Zero) { [FormaWin]::Save($p.MainWindowHandle, (Join-Path $Work $name)); Write-Output "  screenshot $name" }
}
function Wait-Until([scriptblock]$cond, [int]$seconds, [string]$what) {
    $deadline = (Get-Date).AddSeconds($seconds)
    while (-not (& $cond)) {
        if ((Get-Date) -gt $deadline) { throw "Timed out after $seconds s waiting for: $what" }
        Start-Sleep -Milliseconds 250
    }
}

$server = $null; $forma = $null; $newForma = $null
$dataDir = Join-Path $env:LOCALAPPDATA 'FORMA\FORMA'
try {
    # ------------------------------------------------ fake release 9.9.9
    Write-Output "Preparing a fake FORMA $fake release from dist\FORMA-$version-win64..."
    $pkg = Join-Path $Work "pkg\FORMA-$fake-win64"
    New-Item -ItemType Directory -Force (Split-Path $pkg) | Out-Null
    Copy-Item -Recurse $stage $pkg
    Set-Content (Join-Path $pkg 'update-test-marker.txt') "installed by the $fake test update"
    if ($Rollback) { Remove-Item -Recurse -Force (Join-Path $pkg 'qml\QtQuick\Layouts') }
    [IO.File]::AppendAllText((Join-Path $pkg 'forma-files.txt'), "update-test-marker.txt`n")
    $rel = Join-Path $Work 'feed\forma\releases'
    $zipDir = Join-Path $rel "download\v$fake"
    New-Item -ItemType Directory -Force $zipDir, (Join-Path $rel 'latest\download') | Out-Null
    $zip = Join-Path $zipDir "FORMA-$fake-win64-portable.zip"
    New-FormaZip $pkg $zip "FORMA-$fake-win64/"
    $sums = '{0}  FORMA-{1}-win64-portable.zip' -f (Get-FileHash -Algorithm SHA256 $zip).Hash.ToLower(), $fake
    foreach ($d in $zipDir, (Join-Path $rel 'latest\download')) { [IO.File]::WriteAllText((Join-Path $d 'SHA256SUMS.txt'), "$sums`n", [Text.Encoding]::ASCII) }

    $psi = New-Object System.Diagnostics.ProcessStartInfo
    $psi.FileName = $Python
    $psi.Arguments = "-I `"$PSScriptRoot\update_feed_server.py`" --dir `"$(Join-Path $Work 'feed')`" --rate $($RateKBps * 1024)"
    $psi.UseShellExecute = $false
    $psi.RedirectStandardOutput = $true
    $psi.CreateNoWindow = $true
    $server = [System.Diagnostics.Process]::Start($psi)
    $port = ($server.StandardOutput.ReadLine() -replace '^listening on ', '').Trim()
    if ($port -notmatch '^\d+$') { throw "update_feed_server.py did not start: $port" }
    Write-Output "  serving http://127.0.0.1:$port/forma/releases ($RateKBps KB/s)"

    # ------------------------------------------------ install the current version
    Write-Output "Installing FORMA $version into $Work\FORMA..."
    $x = Join-Path $Work 'setup'
    Start-Process -FilePath $setup -ArgumentList @('/C', "/T:$x", '/Q') -Wait
    $inst = Join-Path $Work 'FORMA'
    & powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $x 'install.ps1') -InstallDir $inst -NoIntegration -Quiet | Out-Null
    if (-not (Test-Path (Join-Path $inst 'FORMA.exe'))) { throw 'install.ps1 did not install FORMA.exe' }
    Set-Content (Join-Path $inst 'my-notes.txt') 'a file the user keeps in the program folder'
    $logBefore = if (Test-Path (Join-Path $dataDir 'update.log')) { (Get-Item (Join-Path $dataDir 'update.log')).Length } else { 0 }

    # ------------------------------------------------ run it and click the notice
    Write-Output 'Starting FORMA and waiting for the update notice...'
    $env:FORMA_UPDATE_FEED = "http://127.0.0.1:$port/forma/releases"
    $forma = Start-Process -FilePath (Join-Path $inst 'FORMA.exe') -ArgumentList '--no-recovery' -WorkingDirectory $inst -PassThru
    $AE = [System.Windows.Automation.AutomationElement]
    $names = New-Object System.Windows.Automation.OrCondition(
        (New-Object System.Windows.Automation.PropertyCondition($AE::NameProperty, "New update available! $fake")),
        (New-Object System.Windows.Automation.PropertyCondition($AE::NameProperty, "Update to $fake")))
    $script:notice = $null
    Wait-Until {
        $forma.Refresh()
        if ($forma.HasExited) { throw "FORMA exited (code $($forma.ExitCode)) before showing the notice" }
        if ($forma.MainWindowHandle -eq [IntPtr]::Zero) { return $false }
        $script:notice = $AE::FromHandle($forma.MainWindowHandle).FindFirst([System.Windows.Automation.TreeScope]::Descendants, $names)
        return $null -ne $script:notice
    } 60 'the "New update available!" notice'
    Write-Output "  notice: $($script:notice.Current.Name)"
    Save-Window $forma '1-notice.png'
    $script:notice.GetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern).Invoke()
    Write-Output '  clicked'
    Start-Sleep -Seconds 3
    Save-Window $forma '2-downloading.png'

    # ------------------------------------------------ FORMA closes, the new version installs itself and starts
    Write-Output 'Waiting for FORMA to close for the update...'
    if (-not $forma.WaitForExit(180000)) { throw 'FORMA did not close for the update within 3 minutes' }
    Write-Output "  closed (exit code $($forma.ExitCode))"
    if ($Rollback) {
        # the installer reports the failed start in a message box, then restores and starts the old version
        # (its progress window is a dialog too, so the box is told apart by its message text)
        $script:box = [IntPtr]::Zero
        Wait-Until {
            foreach ($p in @(Get-Process FORMA -ErrorAction SilentlyContinue | Where-Object { $_.Path -like "*\updates\$fake\*" })) {
                $script:box = [FormaWin]::FindMessageBox($p.Id)
                if ($script:box -ne [IntPtr]::Zero) { return $true }
            }
            return $false
        } 150 "the installer's message about the failed start"
        Start-Sleep -Milliseconds 500
        $text = [FormaWin]::MessageText($script:box) -replace '\s+', ' '
        Write-Output "  message: $text"
        [FormaWin]::Save($script:box, (Join-Path $Work '3-rollback-message.png'))
        Write-Output '  screenshot 3-rollback-message.png'
        [FormaWin]::Close($script:box)
        $script:newForma = $null
        Wait-Until {
            $script:newForma = Get-Process FORMA -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq (Join-Path $inst 'FORMA.exe') -and $_.MainWindowHandle -ne [IntPtr]::Zero } | Select-Object -First 1
            return $null -ne $script:newForma
        } 60 'the restored FORMA to start'
        $newForma = $script:newForma
        Write-Output "  restored FORMA started (process $($newForma.Id))"
        Wait-Until { -not (Get-Process FORMA -ErrorAction SilentlyContinue | Where-Object { $_.Path -like "*\updates\$fake\*" }) } 60 'the installer to finish'
        Start-Sleep -Seconds 3
        Save-Window $newForma '4-restored.png'

        $fail = @()
        if ($text -notmatch "did not start on this computer, so FORMA $version was restored") { $fail += 'the message does not report the restore' }
        if (Test-Path (Join-Path $inst 'update-test-marker.txt')) { $fail += 'files of the failed version are still in the program folder' }
        if (-not (Test-Path (Join-Path $inst 'qml\QtQuick\Layouts'))) { $fail += 'the previous program files were not restored' }
        if (-not (Test-Path (Join-Path $inst 'my-notes.txt'))) { $fail += "the user's file was not kept" }
        if (-not (Test-Path (Join-Path $inst 'uninstall.ps1'))) { $fail += 'the uninstall script was not kept' }
        foreach ($s in '.new-update', '.old-update', '.failed-update') { if (Test-Path "$inst$s") { $fail += "$inst$s is left over" } }
        $log = Get-Content (Join-Path $dataDir 'update.log') -Raw -Encoding UTF8
        $log = $log.Substring([Math]::Min($log.Length, [int]$logBefore))
        if ($log -notmatch "FORMA $fake did not start \(exit code 0x[0-9a-f]+\); restoring $version" -or $log -notmatch "FORMA $version restored") { $fail += 'update.log does not report the restore' }
        Write-Output 'update.log:'
        $log.Trim() -split "`n" | Where-Object { $_.Trim() } | ForEach-Object { "  $($_.Trim())" }
        if ($fail) { throw ('Rollback test FAILED: ' + ($fail -join '; ')) }
        Write-Output "Rollback test passed: FORMA $fake did not start, so FORMA $version was restored and started again."
        return
    }
    $installerShot = $false
    $script:newForma = $null
    Wait-Until {
        if (-not $installerShot) {
            $h = Get-Process FORMA -ErrorAction SilentlyContinue | Where-Object { $_.Path -like "*\updates\$fake\*" -and $_.MainWindowHandle -ne [IntPtr]::Zero } | Select-Object -First 1
            if (-not $h) {   # the installer's progress window belongs to the installer process but is owned by Windows' shell code
                $h = Get-Process FORMA -ErrorAction SilentlyContinue | Where-Object { $_.Path -like "*\updates\$fake\*" } | Select-Object -First 1
            }
            if ($h -and $h.MainWindowHandle -ne [IntPtr]::Zero) { [FormaWin]::Save($h.MainWindowHandle, (Join-Path $Work '3-installing.png')); $script:installerShot = $true; Write-Output '  screenshot 3-installing.png' }
        }
        $script:newForma = Get-Process FORMA -ErrorAction SilentlyContinue | Where-Object { $_.Path -eq (Join-Path $inst 'FORMA.exe') } | Select-Object -First 1
        return $null -ne $script:newForma
    } 120 'the updated FORMA to start'
    $newForma = $script:newForma
    Write-Output "  updated FORMA started (process $($newForma.Id))"
    Wait-Until { -not (Test-Path "$inst.old-update") -and -not (Get-Process FORMA -ErrorAction SilentlyContinue | Where-Object { $_.Path -like "*\updates\$fake\*" }) } 120 'the installer to finish'
    Start-Sleep -Seconds 2
    Save-Window $newForma '4-updated.png'

    # ------------------------------------------------ checks
    $fail = @()
    if (-not (Test-Path (Join-Path $inst 'update-test-marker.txt'))) { $fail += 'the new files are not in the program folder' }
    if (-not (Test-Path (Join-Path $inst 'my-notes.txt'))) { $fail += "the user's file was not kept" }
    if (-not (Test-Path (Join-Path $inst 'uninstall.ps1'))) { $fail += 'the uninstall script was not kept' }
    foreach ($s in '.new-update', '.old-update', '.failed-update') { if (Test-Path "$inst$s") { $fail += "$inst$s is left over" } }
    $log = Get-Content (Join-Path $dataDir 'update.log') -Raw -Encoding UTF8
    $log = $log.Substring([Math]::Min($log.Length, [int]$logBefore))
    if ($log -notmatch "FORMA $fake started; previous version removed") { $fail += 'update.log does not report a confirmed start' }
    Write-Output 'update.log:'
    $log.Trim() -split "`n" | Where-Object { $_.Trim() } | ForEach-Object { "  $($_.Trim())" }
    if ($fail) { throw ('Update test FAILED: ' + ($fail -join '; ')) }
    Write-Output "Update test passed: FORMA $version replaced itself with the $fake package and started again."
} finally {
    Remove-Item Env:FORMA_UPDATE_FEED -ErrorAction SilentlyContinue
    if ($newForma -and -not $newForma.HasExited) { [void]$newForma.CloseMainWindow(); if (-not $newForma.WaitForExit(15000)) { $newForma.Kill() } }
    if ($forma -and -not $forma.HasExited) { $forma.Kill() }
    foreach ($p in @(Get-Process FORMA -ErrorAction SilentlyContinue | Where-Object { $_.Path -and $_.Path.StartsWith("$Work\", [StringComparison]::OrdinalIgnoreCase) })) {
        [void]$p.CloseMainWindow(); if (-not $p.WaitForExit(15000)) { $p.Kill() }
    }
    if ($server -and -not $server.HasExited) { $server.Kill() }
    $staged = Join-Path $dataDir "updates\$fake"
    # an installer of the fake version that is still waiting (for example on its message box)
    foreach ($p in @(Get-Process FORMA -ErrorAction SilentlyContinue | Where-Object { $_.Path -and $_.Path.StartsWith("$staged\", [StringComparison]::OrdinalIgnoreCase) })) { $p.Kill(); [void]$p.WaitForExit(5000) }
    if (Test-Path $staged) { Remove-Item -Recurse -Force $staged -ErrorAction SilentlyContinue }
}
