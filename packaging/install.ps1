# FORMA per-user installer (run by FORMA-<version>-setup.exe, or directly).
# Installs into %LOCALAPPDATA%\Programs\FORMA without administrator rights, adds a Start Menu
# shortcut, the .forma file association and an entry in Settings > Apps for uninstalling.
# -InstallDir and -NoIntegration exist for testing: they install elsewhere and skip the
# shortcut, registry and file association.
param(
    [string]$InstallDir = (Join-Path $env:LOCALAPPDATA 'Programs\FORMA'),
    [switch]$NoIntegration,
    [switch]$Quiet
)
$ErrorActionPreference = 'Stop'
$here = Split-Path -Parent $MyInvocation.MyCommand.Path
$version = ''   # read from FORMA.exe's version resource once it is extracted

function Show-Message([string]$text, [string]$icon = 'Information') {
    if ($Quiet) { Write-Output $text; return }
    Add-Type -AssemblyName System.Windows.Forms
    [void][System.Windows.Forms.MessageBox]::Show($text, 'FORMA Setup', 'OK', $icon)
}

try {
    $payload = Join-Path $here 'payload.zip'
    if (-not (Test-Path $payload)) { throw "payload.zip not found next to the installer script." }
    if (Get-Process -Name FORMA -ErrorAction SilentlyContinue | Where-Object { $_.Path -and $_.Path.StartsWith($InstallDir, [StringComparison]::OrdinalIgnoreCase) }) {
        throw "FORMA is running from $InstallDir. Close it and run Setup again."
    }
    # Replace the previous program files (user settings and autosaves live elsewhere and are kept).
    if (Test-Path $InstallDir) { Remove-Item -Recurse -Force $InstallDir }
    New-Item -ItemType Directory -Force $InstallDir | Out-Null
    Expand-Archive -Path $payload -DestinationPath $InstallDir -Force
    $exe = Join-Path $InstallDir 'FORMA.exe'
    if (-not (Test-Path $exe)) { throw "Installation is incomplete: FORMA.exe is missing." }
    $version = (Get-Item $exe).VersionInfo.ProductVersion
    Copy-Item (Join-Path $here 'uninstall.ps1') $InstallDir -Force

    if (-not $NoIntegration) {
        # Start Menu shortcut
        $programs = [Environment]::GetFolderPath('Programs')
        $shell = New-Object -ComObject WScript.Shell
        $lnk = $shell.CreateShortcut((Join-Path $programs 'FORMA.lnk'))
        $lnk.TargetPath = $exe
        $lnk.WorkingDirectory = $InstallDir
        $lnk.IconLocation = "$exe,0"
        $lnk.Description = 'FORMA atomic structure CAD'
        $lnk.Save()

        # .forma file association (per user)
        $classes = 'HKCU:\Software\Classes'
        New-Item -Force "$classes\.forma" | Out-Null
        Set-ItemProperty "$classes\.forma" -Name '(default)' -Value 'FORMA.Project'
        New-Item -Force "$classes\FORMA.Project\DefaultIcon" | Out-Null
        Set-ItemProperty "$classes\FORMA.Project" -Name '(default)' -Value 'FORMA project'
        Set-ItemProperty "$classes\FORMA.Project\DefaultIcon" -Name '(default)' -Value "`"$exe`",0"
        New-Item -Force "$classes\FORMA.Project\shell\open\command" | Out-Null
        Set-ItemProperty "$classes\FORMA.Project\shell\open\command" -Name '(default)' -Value "`"$exe`" `"%1`""

        # Settings > Apps entry
        $key = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\FORMA'
        New-Item -Force $key | Out-Null
        $sizeKB = [int]((Get-ChildItem -Recurse -File $InstallDir | Measure-Object -Sum Length).Sum / 1KB)
        $uninstall = "powershell.exe -NoProfile -ExecutionPolicy Bypass -File `"$InstallDir\uninstall.ps1`""
        $props = @{ DisplayName = 'FORMA'; DisplayVersion = $version; Publisher = 'FORMA'; InstallLocation = $InstallDir;
                    DisplayIcon = "$exe,0"; UninstallString = $uninstall; QuietUninstallString = "$uninstall -Quiet" }
        foreach ($p in $props.GetEnumerator()) { Set-ItemProperty $key -Name $p.Key -Value $p.Value }
        Set-ItemProperty $key -Name NoModify -Value 1 -Type DWord
        Set-ItemProperty $key -Name NoRepair -Value 1 -Type DWord
        Set-ItemProperty $key -Name EstimatedSize -Value $sizeKB -Type DWord
    }
    $how = if ($NoIntegration) { 'Start FORMA.exe in that folder.' } else { 'Start it from the Start menu.' }
    Show-Message "FORMA $version is installed in`n$InstallDir`n`n$how"
    exit 0
} catch {
    Show-Message ("FORMA could not be installed.`n`n" + $_.Exception.Message) 'Error'
    exit 1
}
