# Removes a per-user FORMA installation: program files, Start Menu shortcut, .forma file
# association and the Settings > Apps entry. User settings, recent files and autosaves in
# %LOCALAPPDATA%\FORMA are kept unless -RemoveUserData is given.
param([switch]$Quiet, [switch]$RemoveUserData)
$ErrorActionPreference = 'Stop'
$installDir = Split-Path -Parent $MyInvocation.MyCommand.Path

function Show-Message([string]$text, [string]$icon = 'Information') {
    if ($Quiet) { Write-Output $text; return }
    Add-Type -AssemblyName System.Windows.Forms
    [void][System.Windows.Forms.MessageBox]::Show($text, 'FORMA Uninstall', 'OK', $icon)
}

try {
    if (-not (Test-Path (Join-Path $installDir 'FORMA.exe'))) { throw "This does not look like a FORMA installation folder: $installDir" }
    if (Get-Process -Name FORMA -ErrorAction SilentlyContinue | Where-Object { $_.Path -and $_.Path.StartsWith($installDir, [StringComparison]::OrdinalIgnoreCase) }) {
        throw 'FORMA is running. Close it and try again.'
    }
    $lnk = Join-Path ([Environment]::GetFolderPath('Programs')) 'FORMA.lnk'
    if (Test-Path $lnk) { Remove-Item -Force $lnk }
    $assoc = (Get-ItemProperty 'HKCU:\Software\Classes\.forma' -ErrorAction SilentlyContinue).'(default)'
    if ($assoc -eq 'FORMA.Project') { Remove-Item -Recurse -Force 'HKCU:\Software\Classes\.forma' }
    if (Test-Path 'HKCU:\Software\Classes\FORMA.Project') { Remove-Item -Recurse -Force 'HKCU:\Software\Classes\FORMA.Project' }
    if (Test-Path 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\FORMA') {
        Remove-Item -Recurse -Force 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\FORMA'
    }
    if ($RemoveUserData) {
        $data = Join-Path $env:LOCALAPPDATA 'FORMA'
        if (Test-Path $data) { Remove-Item -Recurse -Force $data }
        if (Test-Path 'HKCU:\Software\FORMA') { Remove-Item -Recurse -Force 'HKCU:\Software\FORMA' }
    }
    Set-Location $env:TEMP
    Remove-Item -Recurse -Force $installDir
    Show-Message 'FORMA has been removed.'
    exit 0
} catch {
    Show-Message ("FORMA could not be removed completely.`n`n" + $_.Exception.Message) 'Error'
    exit 1
}
