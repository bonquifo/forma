# New-FormaZip: ZIP archive with '/' in entry names, as the ZIP format specifies.
# Windows PowerShell 5.1's Compress-Archive writes '\' instead (PowerShell 7 does not), which some
# unzip tools and Qt's ZIP reader handle badly. Dot-source this file: . tools\ziputil.ps1
function New-FormaZip([string]$Source, [string]$Destination, [string]$Prefix = '') {
    Add-Type -AssemblyName System.IO.Compression, System.IO.Compression.FileSystem
    $Source = (Resolve-Path $Source).Path.TrimEnd('\')
    if (Test-Path $Destination) { Remove-Item -Force $Destination }
    $stream = [IO.File]::Open($Destination, [IO.FileMode]::CreateNew)
    $archive = New-Object IO.Compression.ZipArchive($stream, [IO.Compression.ZipArchiveMode]::Create)
    try {
        Get-ChildItem -Recurse -File -Force $Source | Sort-Object FullName | ForEach-Object {
            $name = $Prefix + $_.FullName.Substring($Source.Length + 1).Replace('\', '/')
            [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($archive, $_.FullName, $name, [IO.Compression.CompressionLevel]::Optimal)
        }
    } finally {
        $archive.Dispose()
        $stream.Dispose()
    }
}
